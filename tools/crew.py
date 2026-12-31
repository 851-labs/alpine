#!/usr/bin/env python3
"""Cooperative POSIX worker pool. Blood decides admission, the host owns locks."""
import argparse
import contextlib
import fcntl
import hashlib
import json
import math
import os
from pathlib import Path
import re
import secrets
import shutil
import signal
import stat
import subprocess
import sys
import time

import crew_artifacts as artifacts

FIELDS = ("cpu", "ram", "gpu", "vram", "shared", "scratch")
ZERO = [0] * len(FIELDS)
MAX = (1 << 63) - 1
BRIDGE = Path(__file__).with_name("crew-policy.mjs").absolute()


def emit(event, **data):
    print(json.dumps(dict(event=event, **data)), file=sys.stderr, flush=True)


def vector(text):
    values = [int(x) for x in text.split(",")]
    if len(values) != 6 or not all(0 <= x <= MAX for x in values):
        raise ValueError("expected six nonnegative signed 64-bit quantities")
    return values


def policy(module, *rows):
    args = [str(n) for row in rows for n in row]
    if isinstance(module, Path):
        result = subprocess.run([str(module), *args], stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, timeout=10, check=True)
    else:
        result = subprocess.run(["node", str(BRIDGE), *args], input=module,
                                stdout=subprocess.PIPE, timeout=10, check=True)
    mask = int(result.stdout)
    if not 0 <= mask < 64:
        raise ValueError("invalid crew_blocked result")
    return [name for i, name in enumerate(FIELDS) if mask & (1 << i)]


@contextlib.contextmanager
def gate(root):
    # Lock the directory itself. Never unlink a live mutex or use PID expiry.
    fd = os.open(root, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        info = os.fstat(fd)
        if info.st_uid != os.geteuid() or info.st_mode & 0o077:
            raise ValueError("pool must be private to its owner (0700)")
        yield
    finally:
        os.close(fd)


def init(root, args):
    if args.min_free < 0 or args.min_free > MAX:
        raise ValueError("invalid scratch free-space floor")
    native = args.native_policy is not None
    source = (args.native_policy or args.policy).absolute()
    if source.resolve() != source or not source.is_file():
        raise ValueError("expected a regular policy file without links")
    if native and not os.access(source, os.X_OK):
        raise ValueError("native policy must be executable")
    module = source.read_bytes()
    if policy(source if native else module, args.limit, args.reserve, ZERO, ZERO):
        raise ValueError("reserve exceeds limit")
    root.mkdir(mode=0o700, exist_ok=True)
    with gate(root):
        if any(root.iterdir()):
            raise ValueError("initialize an empty pool only")
        config = dict(limit=args.limit, reserve=args.reserve, min_free=args.min_free,
                      native=native, policy=artifacts.put(root / "objects", source,
                                                         executable=native))
        if config["policy"] != hashlib.sha256(module).hexdigest():
            raise ValueError("policy changed during initialization")
        with (root / "pool.json").open("x") as out:
            json.dump(config, out)


def mount_id(path):
    """Device IDs alone miss bind mounts on the same Linux filesystem."""
    if sys.platform != "linux":
        return None
    fd = os.open(path, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        for line in Path(f"/proc/self/fdinfo/{fd}").read_text().splitlines():
            if line.startswith("mnt_id:"):
                return int(line.split()[1])
        raise ValueError("cannot verify scratch mount")
    finally:
        os.close(fd)


def identity(path):
    s = path.lstat()
    if not stat.S_ISDIR(s.st_mode):
        raise ValueError("scratch directory was replaced")
    return [s.st_dev, s.st_ino, mount_id(path)]


def remove_scratch(path, original, original_owner):
    # Only new, private worker scratch qualifies. Bound traversal and never
    # descend through symlinks or into another filesystem.
    if not path.exists() and not path.is_symlink():
        return
    if identity(path) != original or path.is_mount() or not shutil.rmtree.avoids_symlink_attacks:
        raise ValueError("refusing to remove unverified scratch")
    if (path / ".crew-owner").lstat().st_ino != original_owner:
        raise ValueError("scratch marker was replaced")
    pending = [(path, 0)]
    count = 0
    while pending:
        folder, depth = pending.pop()
        with os.scandir(folder) as entries:
            for entry in entries:
                count += 1
                if count > 4096 or depth >= 32:
                    raise ValueError("scratch cleanup bound exceeded")
                if entry.is_dir(follow_symlinks=False):
                    if (entry.stat().st_dev != original[0] or os.path.ismount(entry.path)
                            or mount_id(entry.path) != original[2]):
                        raise ValueError("nested mount in scratch")
                    pending.append((entry.path, depth + 1))
    shutil.rmtree(path)


def scan(root):
    """Called under gate. The launcher and worker share one locked description."""
    active = 0
    used = ZERO.copy()
    for path in root.glob("lease-*"):
        if not re.fullmatch(r"lease-[0-9a-f]{32}", path.name):
            continue
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd) as lease:
            if not stat.S_ISREG(os.fstat(fd).st_mode):
                raise ValueError("invalid lease")
            record = json.load(lease)
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                active += 1
                for i, amount in enumerate(record["need"]):
                    used[i] += amount
            else:
                scratch = root / ("work-" + path.name[6:])
                try:
                    remove_scratch(scratch, record["identity"], record["owner"])
                except (OSError, ValueError) as exc:
                    emit("retained", lease=path.name, reason=str(exc))
                    used[5] += record["need"][5]
                    continue
                path.unlink()
    return active, used


def claim(root, need):
    # Publish the record only after taking its lock. An interrupted setup
    # cannot create a partially readable lease or an unaccounted worker.
    token = secrets.token_hex(16)
    scratch = root / ("work-" + token)
    scratch.mkdir(mode=0o700)
    draft = root / ("draft-" + token)
    lease = draft.open("x")
    try:
        fcntl.flock(lease, fcntl.LOCK_EX)
        # A second inode distinguishes an empty directory removed then
        # recreated under a recycled directory number.
        with (scratch / ".crew-owner").open("xb") as marker:
            owner = os.fstat(marker.fileno()).st_ino
        json.dump(dict(need=need, identity=identity(scratch), owner=owner), lease)
        lease.flush()
        draft.rename(root / ("lease-" + token))
        return scratch, lease
    except BaseException:
        lease.close()
        raise


def limits(root, config):
    # Count in-flight disk promises against current free space as well.
    # This can be conservative while files are already being written.
    bounds = config["limit"].copy()
    free = shutil.disk_usage(root).free
    available = max(0, free - config["min_free"])
    bounds[5] = min(bounds[5], available + config["reserve"][5])
    return bounds


def acquire(root, config, args):
    # Only an explicit native initialization can run an executable.
    pinned = artifacts.read_path(root / "objects", config["policy"])
    module = pinned if config.get("native", False) else pinned.read_bytes()
    deadline = time.monotonic() + args.wait
    previous = None
    cached = None
    reasons = None
    delay = .02
    while not cancelled:
        # Only one policy runtime per pool, even when many processes arrive
        # together. The lease gate remains available for exits and status.
        with gate(root / "objects"):
            with gate(root):
                _, used = scan(root)
                snapshot = (limits(root, config), used)
            if snapshot != cached:
                bounds, used = cached = snapshot
                reasons = policy(module, bounds, config["reserve"], used, args.need)
            if not reasons:
                with gate(root):
                    # No other contender could claim. A worker may have
                    # exited. Only a loss of disk headroom can invalidate
                    # the decision, so re-sample it before publication.
                    if limits(root, config)[5] >= snapshot[0][5]:
                        return claim(root, args.need)
                reasons = ["scratch"]
                cached = None
        if reasons != previous:
            emit("blocked", reasons=reasons)
            previous = reasons
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        time.sleep(min(remaining, delay))
        delay = min(.35, delay * 1.6)


cancelled = 0


def cancel(signum, _frame):
    global cancelled
    cancelled = signum


def execute(root, config, args):
    if args.command[:1] == ["--"]:
        args.command.pop(0)
    if not any(args.need):
        raise ValueError('at least one resource must be reserved')
    if not args.command or not math.isfinite(args.wait) or args.wait < 0:
        raise ValueError("run needs a command and a finite nonnegative wait")
    for signum in (signal.SIGINT, signal.SIGTERM):
        signal.signal(signum, cancel)
    allocation = acquire(root, config, args)
    if not allocation:
        return 128 + cancelled if cancelled else 75
    scratch, lease = allocation
    try:
        env = dict(os.environ, ALPINE_SCRATCH=str(scratch), TMPDIR=str(scratch),
                   TEMP=str(scratch), TMP=str(scratch), PWD=str(scratch))
        if args.read:
            env["ALPINE_ARTIFACT"] = str(artifacts.read_path(root / "objects", args.read))
        if cancelled:
            return 128 + cancelled
        # The worker keeps the lock even if this launcher is killed.
        child = subprocess.Popen(args.command, cwd=scratch, env=env,
                                 start_new_session=True, pass_fds=(lease.fileno(),))
        emit("start", pid=child.pid, need=args.need)
        while child.poll() is None:
            if cancelled:
                # Do not reap the group leader until escalation. A helper
                # ignoring TERM can outlive a parent that exits immediately.
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(child.pid, cancelled)
                    time.sleep(.35)
                    os.killpg(child.pid, signal.SIGKILL)
                break
            try:
                child.wait(timeout=.1)
            except subprocess.TimeoutExpired:
                pass
        code = child.wait()
        emit("finish", code=code)
        return 128 - code if code < 0 else code
    finally:
        lease.close()
        with gate(root):
            scan(root)


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise ValueError(message)


def main():
    parser = Parser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    subs = parser.add_subparsers(dest="action", required=True)
    create = subs.add_parser("init")
    runtime = create.add_mutually_exclusive_group(required=True)
    runtime.add_argument("--policy", type=Path, help="trusted Crew Wasm module")
    runtime.add_argument("--native-policy", type=Path, help="trusted Blood admit executable")
    create.add_argument("--limit", type=vector, required=True)
    create.add_argument("--reserve", type=vector, default=ZERO)
    create.add_argument("--min-free", type=int, default=0, help="scratch volume floor in bytes")
    subs.add_parser("status")
    put = subs.add_parser("put")
    put.add_argument("source", type=Path)
    edit = subs.add_parser("edit")
    edit.add_argument("digest")
    edit.add_argument("dest", type=Path)
    worker = subs.add_parser("run")
    worker.add_argument("--need", type=vector, required=True)
    worker.add_argument("--wait", type=float, default=0, metavar="SECONDS")
    worker.add_argument("--read", metavar="DIGEST")
    worker.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    root = args.root.absolute()
    if root.resolve() != root:
        raise ValueError("use a real local directory without linked parents")
    if args.action == "init":
        return init(root, args)
    with gate(root):
        config = json.loads((root / "pool.json").read_text())
        if args.action == "status":
            active, used = scan(root)
            print(json.dumps(dict(active=active, used=used, **config)))
            return
    if args.action == "put":
        print(artifacts.put(root / "objects", args.source))
    elif args.action == "edit":
        print(artifacts.edit(root / "objects", args.digest, args.dest))
    else:
        return execute(root, config, args)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        emit("error", reason=str(error))
        sys.exit(64)
