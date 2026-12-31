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
MAX_ENTRIES = 4096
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
def gate(root, *, blocking=True):
    # Lock the directory itself. Never unlink a live mutex or use PID expiry.
    fd = os.open(root, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        flags = fcntl.LOCK_EX if blocking else fcntl.LOCK_EX | fcntl.LOCK_NB
        fcntl.flock(fd, flags)
        info = os.fstat(fd)
        if info.st_uid != os.geteuid() or info.st_mode & 0o077:
            raise ValueError("pool must be private to its owner (0700)")
        yield fd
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
    retained = {}
    if args.retained is not None:
        path = args.retained.absolute()
        if (path.resolve() != path or root.is_relative_to(path) or path.is_relative_to(root)):
            raise ValueError("retained scratch must be separate from the pool and unlinked")
        original = identity(path)
        inventory(path, original)
        retained = dict(retained=str(path), retained_id=original)
    root.mkdir(mode=0o700, exist_ok=True)
    with gate(root):
        if any(root.iterdir()):
            raise ValueError("initialize an empty pool only")
        digest = artifacts.put(root / "objects", source, executable=native)
        config = dict(limit=args.limit, reserve=args.reserve, min_free=args.min_free,
                      native=native, policy=digest, **retained)
        if config["policy"] != hashlib.sha256(module).hexdigest():
            raise ValueError("policy changed during initialization")
        with (root / "pool.json").open("x") as out:
            json.dump(config, out)


def mount_id(path):
    """Device IDs alone miss bind mounts on the same Linux filesystem."""
    if sys.platform != "linux":
        return None
    fd = path if isinstance(path, int) else os.open(path, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        for line in Path(f"/proc/self/fdinfo/{fd}").read_text().splitlines():
            if line.startswith("mnt_id:"):
                return int(line.split()[1])
        raise ValueError("cannot verify scratch mount")
    finally:
        if not isinstance(path, int):
            os.close(fd)


def identity(path):
    s = os.fstat(path) if isinstance(path, int) else path.lstat()
    if not stat.S_ISDIR(s.st_mode):
        raise ValueError("scratch directory was replaced")
    return [s.st_dev, s.st_ino, mount_id(path)]


def inventory(path, original, owner=None):
    """Bound each walk. Count logical bytes once per regular inode in this tree."""
    sizes = {}
    count = 0

    def visit(fd, depth):
        nonlocal count
        with os.scandir(fd) as entries:
            for entry in entries:
                count += 1
                if count > MAX_ENTRIES or depth >= 32:
                    raise ValueError("scratch traversal bound exceeded")
                info = entry.stat(follow_symlinks=False)
                if stat.S_ISREG(info.st_mode):
                    sizes[info.st_dev, info.st_ino] = info.st_size
                if stat.S_ISDIR(info.st_mode):
                    child = os.open(entry.name, os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=fd)
                    try:
                        if info.st_dev != original[0] or mount_id(child) != original[2]:
                            raise ValueError("nested mount in scratch")
                        visit(child, depth + 1)
                    finally:
                        os.close(child)

    with artifacts.directory(path) as fd:
        if identity(fd) != original:
            raise ValueError("scratch directory was replaced")
        if owner is not None:
            marker = os.stat(".crew-owner", dir_fd=fd, follow_symlinks=False)
            if not stat.S_ISREG(marker.st_mode) or marker.st_ino != owner:
                raise ValueError("scratch marker was replaced")
        visit(fd, 0)
    return sum(sizes.values()), count


def remove_scratch(path, original, original_owner):
    if path.is_mount() or not shutil.rmtree.avoids_symlink_attacks:
        raise ValueError("refusing to remove unverified scratch")
    inventory(path, original, original_owner)
    shutil.rmtree(path)


def measure(scratch, record):
    # A producer can rename or retire a temporary file during a walk.
    for attempt in range(3):
        try:
            return inventory(scratch, record["identity"], record["owner"])
        except FileNotFoundError:
            if attempt == 2:
                raise


def scan(root, config, success=None):
    """Under gate. Only the successful launcher's final scan can discard output."""
    active = 0
    used = ZERO.copy()
    meter = dict(reserved_bytes=0, active_bytes=0, retained_bytes=0, incomplete=[])
    if "retained" in config:
        try:
            size, _ = inventory(Path(config["retained"]), config["retained_id"])
            meter["retained_bytes"] += size
            used[5] += size
        except (OSError, ValueError) as exc:
            meter["incomplete"].append("retained")
            emit("unmeasured", reason=str(exc))
    for path in root.glob("lease-*"):
        if not re.fullmatch(r"lease-[0-9a-f]{32}", path.name):
            continue
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd) as lease, contextlib.ExitStack() as locks:
            if not stat.S_ISREG(os.fstat(fd).st_mode):
                raise ValueError("invalid lease")
            record = json.load(lease)
            need = record["need"]
            scratch = root / ("work-" + path.name[6:])
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                # A producer can still hold the write lock after its parent
                # closes the lease. Never wait on it under the pool gate.
                locks.enter_context(gate(scratch, blocking=False))
                live = False
            except BlockingIOError:
                live = True
                active += 1
                meter["reserved_bytes"] += need[5]
                for i, amount in enumerate(need):
                    used[i] += amount
            except (OSError, ValueError) as exc:
                meter["incomplete"].append(path.name)
                emit("retained", lease=path.name, reason=str(exc))
                continue
            try:
                size, entries = measure(scratch, record)
                if live:
                    meter["active_bytes"] += size
                    used[5] += max(0, size - need[5])
                elif (scratch == success and size <= need[5]) or (entries == 1 and size == 0):
                    remove_scratch(scratch, record["identity"], record["owner"])
                    path.unlink()
                else:
                    # Nonempty failed, orphaned or oversized work remains the owner's.
                    meter["retained_bytes"] += size
                    used[5] += size
                    emit("retained", lease=path.name, measured_bytes=size,
                         reason="worker output requires review")
            except (OSError, ValueError) as exc:
                meter["incomplete"].append(path.name)
                emit("unmeasured" if live else "retained", lease=path.name, reason=str(exc))
    if meter["incomplete"]:
        used[5] = max(used[5], config["limit"][5])
    return active, used, meter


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
        record = dict(need=need, identity=identity(scratch), owner=owner)
        json.dump(record, lease)
        lease.flush()
        draft.rename(root / ("lease-" + token))
        return scratch, lease, record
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


def module_for(root, config):
    # Only an explicit native initialization can run an executable.
    pinned = artifacts.read_path(root / "objects", config["policy"])
    return pinned if config.get("native", False) else pinned.read_bytes()


def write_scratch(name, data):
    """A cooperating producer can refuse a burst before creating its file."""
    if (not isinstance(data, bytes) or not name or Path(name).name != name
            or name in (".", "..", ".crew-owner")):
        raise ValueError("expected one filename and a bytes payload")
    scratch = Path(os.environ["ALPINE_SCRATCH"])
    root = scratch.parent
    if not re.fullmatch(r"work-[0-9a-f]{32}", scratch.name):
        raise ValueError("expected a Crew worker")
    # Serialize the complete measure / Blood decision / write across producers.
    # This lock is per scratch directory, never the pool admission lock.
    with gate(scratch) as fd:
        record = json.loads((root / ("lease-" + scratch.name[5:])).read_text())
        if identity(fd) != record["identity"]:
            raise ValueError("worker scratch was replaced")
        config = json.loads((root / "pool.json").read_text())
        module = module_for(root, config)
        size, count = measure(scratch, record)
        limit = record["need"][5]
        if count >= MAX_ENTRIES:
            raise BufferError("scratch entry limit reached")
        used, request = ZERO.copy(), ZERO.copy()
        used[5], request[5] = size, len(data)
        if size > MAX or policy(module, record["need"], ZERO, used, request):
            raise BufferError(f"scratch has {size} bytes, requested {len(data)}, limit {limit}")
        flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW
        with os.fdopen(os.open(name, flags, 0o600, dir_fd=fd), "wb") as out:
            out.write(data)
    return scratch / name


def acquire(root, config, args):
    module = module_for(root, config)
    deadline = time.monotonic() + args.wait
    previous = None
    cached = None
    reasons = None
    delay = .02
    while not cancelled:
        with gate(root / "objects"):
            with gate(root):
                _, used, meter = scan(root, config)
                snapshot = (limits(root, config), used, bool(meter["incomplete"]))
            if snapshot != cached:
                bounds, used, incomplete = cached = snapshot
                if incomplete or used[5] > MAX:
                    reasons = ["scratch"]
                else:
                    reasons = policy(module, bounds, config["reserve"], used, args.need)
            if not reasons:
                with gate(root):
                    # Retained and live bytes can change during policy evaluation.
                    _, current, meter = scan(root, config)
                    if (not meter["incomplete"] and current[5] <= used[5]
                            and limits(root, config)[5] >= bounds[5]):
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


def supervise(child, scratch, record):
    limit = record["need"][5]
    peak = 0
    failure = None
    while True:
        code = child.poll()
        try:
            size, _ = measure(scratch, record)
            peak = max(peak, size)
            if size > limit and not failure:
                failure = "overrun"
                emit(failure, limit_bytes=limit, measured_bytes=size, scratch=scratch.name)
        except (OSError, ValueError) as exc:
            size = None
            if not failure:
                failure = "unmeasured"
                emit(failure, reason=str(exc), scratch=scratch.name)
        if code is not None:
            result = 125 if failure else (128 - code if code < 0 else code)
            emit("finish", code=code, result=result, scratch_peak_bytes=peak,
                 scratch_final_bytes=size, scratch_limit_bytes=limit)
            return result
        if cancelled or failure:
            # Keep the leader unreaped until escalation so a helper ignoring
            # TERM cannot outlive it. Always sample again after shutdown.
            with contextlib.suppress(ProcessLookupError):
                os.killpg(child.pid, cancelled or signal.SIGTERM)
                time.sleep(.35)
                os.killpg(child.pid, signal.SIGKILL)
            child.wait()
        else:
            try:
                child.wait(timeout=.05)
            except subprocess.TimeoutExpired:
                pass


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
    scratch, lease, record = allocation
    success = None
    try:
        env = dict(os.environ, ALPINE_SCRATCH=str(scratch), TMPDIR=str(scratch),
                   ALPINE_SCRATCH_BYTES=str(args.need[5]),
                   TEMP=str(scratch), TMP=str(scratch), PWD=str(scratch))
        if args.read:
            env["ALPINE_ARTIFACT"] = str(artifacts.read_path(root / "objects", args.read))
        if cancelled:
            return 128 + cancelled
        # The worker keeps the lock even if this launcher is killed.
        child = subprocess.Popen(args.command, cwd=scratch, env=env,
                                 start_new_session=True, pass_fds=(lease.fileno(),))
        emit("start", pid=child.pid, need=args.need)
        result = supervise(child, scratch, record)
        if result == 0 and not cancelled:
            success = scratch
        return result
    finally:
        with gate(root):
            lease.close()
            scan(root, config, success)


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
    create.add_argument("--retained", type=Path, help="also charge this read-only scratch tree")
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
            active, used, meter = scan(root, config)
            print(json.dumps(dict(active=active, used=used, scratch=meter, **config)))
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
