#!/usr/bin/env python3
"""Cooperative POSIX worker pool. Blood decides admission, the host owns locks."""
import argparse
import contextlib
import fcntl
import functools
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
    # A reader can disconnect after launch. Keep supervising its worker.
    with contextlib.suppress(BrokenPipeError):
        print(json.dumps(dict(event=event, **data)), file=sys.stderr, flush=True)


def vector(text):
    values = [int(x) for x in text.split(",")]
    if len(values) != 6 or not all(0 <= x <= MAX for x in values):
        raise ValueError("expected six nonnegative signed 64-bit quantities")
    return values


# One command per launcher. Instrument only admission and child lifetime,
# never worker scratch locks or the final cleanup scan.
metrics = None


def timed(field, calls=None):
    def decorate(fn):
        @functools.wraps(fn)
        def measure(*args, **kwargs):
            if metrics is None:
                return fn(*args, **kwargs)
            start = time.perf_counter_ns()
            try:
                return fn(*args, **kwargs)
            finally:
                metrics[field] += time.perf_counter_ns() - start
                if calls:
                    metrics[calls] += 1
        return measure
    return decorate


@timed("policy_ns", "policy_calls")
def invoke(module, args):
    if callable(module):
        return module(args)
    if isinstance(module, Path):
        result = subprocess.run([str(module), *args], stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, timeout=10, check=True)
    else:
        # Linux Node hrtime and Python monotonic use CLOCK_MONOTONIC.
        clock = metrics is not None and sys.platform == "linux"
        if clock:
            args = ["--clock", *args]
            before = time.monotonic_ns()
        result = subprocess.run(["node", str(BRIDGE), *args], input=module,
                                stdout=subprocess.PIPE, timeout=10, check=True)
        if clock:
            answer, ready = map(int, result.stdout.split())
            if not before <= ready <= time.monotonic_ns():
                raise ValueError("inconsistent policy startup clock")
            metrics["bridge_starts"] += 1
            metrics["bridge_start_ns"] += ready - before
            return answer
    return int(result.stdout)


def policy(module, *rows):
    mask = invoke(module, [str(n) for row in rows for n in row])
    if not 0 <= mask < 64:
        raise ValueError("invalid crew_blocked result")
    return [name for i, name in enumerate(FIELDS) if mask & (1 << i)]


def check_private(fd):
    info = os.fstat(fd)
    if info.st_uid != os.geteuid() or info.st_mode & 0o077:
        raise ValueError("pool must be private to its owner (0700)")


@contextlib.contextmanager
def gate(root, *, blocking=True, deadline=None, track=None):
    # Lock the directory itself. Never unlink a live mutex or use PID expiry.
    fd = os.open(root, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        if track and metrics is not None:
            before = time.perf_counter_ns()
            acquired = None
        flags = fcntl.LOCK_EX if blocking else fcntl.LOCK_EX | fcntl.LOCK_NB
        if deadline is None:
            fcntl.flock(fd, flags)
        else:
            while True:
                if cancelled or (deadline and time.monotonic_ns() >= deadline):
                    yield None
                    return
                try:
                    fcntl.flock(fd, flags | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    if not deadline:
                        yield None
                        return
                    time.sleep(.01)
        if track and metrics is not None:
            acquired = time.perf_counter_ns()
        check_private(fd)
        yield fd
    finally:
        os.close(fd)
        if track and metrics is not None:
            end = time.perf_counter_ns()
            metrics[track + "_wait_ns"] += (acquired or end) - before
            if acquired is not None:
                metrics[track + "_hold_ns"] += end - acquired


def init(root, args):
    if args.reuse_waits and args.fair_ms is None:
        raise ValueError("--reuse-waits requires --fair-ms")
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
    if args.fair_ms is not None:
        if not 0 <= args.fair_ms <= MAX:
            raise ValueError("invalid promotion delay")
        if invoke(source if native else module, ["--choose-ranges", *(["0"] * 20)]) != 0:
            raise ValueError("policy must support crew_choose")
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
        if args.fair_ms is not None:
            config["fair_ms"] = args.fair_ms
            if args.reuse_waits:
                config["reuse_waits"] = True
            (root / "queue").mkdir(mode=0o700)
            config["queue_id"] = identity(root / "queue")
        # Immutable for the lifetime of this pool, including during admission.
        draft = root / "pool.draft"
        with draft.open("x") as out:
            json.dump(config, out)
        draft.rename(root / "pool.json")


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


def overlaps(left, right):
    return left.is_relative_to(right) or right.is_relative_to(left)


def output_for(root, path):
    if path is None:
        return None
    path = path.absolute()
    if path.resolve(strict=True) != path or overlaps(root, path):
        raise ValueError("use an existing unlinked output directory outside the pool")
    with artifacts.directory(path) as fd:
        return dict(path=str(path), identity=identity(fd))


def valid_output(output):
    if output is None:
        return True
    try:
        with artifacts.directory(Path(output["path"])) as fd:
            return identity(fd) == output["identity"]
    except (OSError, ValueError):
        return False


def conflicts(left, right):
    return left and right and (left["identity"][:2] == right["identity"][:2] or
                               overlaps(Path(left["path"]), Path(right["path"])))


class Snapshot:
    def __init__(self):
        self.running = []
        self.waiting = {}
        self.handoffs = {}
        self.used = ZERO.copy()
        self.meter = dict(reserved_bytes=0, active_bytes=0, retained_bytes=0, incomplete=[])

    def charge(self, record):
        self.running.append(record)
        self.meter["reserved_bytes"] += record["need"][5]
        for i, amount in enumerate(record["need"]):
            self.used[i] += amount

    def occupied(self, output):
        return any(conflicts(output, r.get("output")) for r in self.running)

    def uncertain(self):
        return bool(self.meter["incomplete"]) or self.used[5] > MAX


def tickets(root, state):
    """Under the pool gate. A grant is the same locked inode as the request."""
    now = time.monotonic_ns()
    for path in (root / "queue").iterdir():
        match = re.fullmatch(r"([0-9a-f]{32})\.(wait|[0-9]+)", path.name)
        if not match:
            continue
        token, stamp = match.groups()
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd) as ticket:
            info = os.fstat(fd)
            if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
                raise ValueError("invalid queue ticket")
            row = json.load(ticket)
            if row["ticket"] != token:
                raise ValueError("mismatched queue ticket")
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                if row["deadline"] and now >= row["deadline"]:
                    path.unlink()
                    continue
                if stamp == "wait":
                    state.waiting[token] = row
                else:
                    row["started_ms"] = int(stamp)
                    state.handoffs[token] = row
                    state.charge(row)
            else:
                # The launcher died. Only the queue metadata belongs to us.
                path.unlink()


@timed("scan_ns", "scans")
def scan(root, config, success=None):
    """Under gate. Only the successful launcher's final scan can discard output."""
    state = Snapshot()
    used, meter = state.used, state.meter
    if "fair_ms" in config:
        if identity(root / "queue") != config["queue_id"]:
            raise ValueError("queue directory changed")
        tickets(root, state)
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
                state.charge(record)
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
    return state


def claim(root, need, output):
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
        record = dict(need=need, identity=identity(scratch), owner=owner,
                      output=output, started_ms=time.monotonic_ns() // 1_000_000)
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


class WaitResult:
    """At most one negative answer, local to this launcher and pinned policy."""
    previous = None
    last_ms = 0

    @staticmethod
    def key(header, rows, state, ordered):
        # crew_choose_ranges reads the clock only at since + grace. Include
        # foreground rows too: their eligibility for CPU drain also changes.
        now, grace = header[:2]
        ages = tuple(now >= row[1] + grace for row in rows if row[0] == 0)
        live = tuple((r.get("ticket"), r.get("owner")) for r in state.running)
        waiting = tuple(r["ticket"] for r in ordered)
        return header[1:], rows, ages, live, waiting


def choose(module, config, bounds, state, reuse):
    """Encode one crew_choose snapshot. Blood owns priority, drain and fit."""
    fixed = state.used.copy()
    rows = []
    # Sorting components (rather than strings) gives each declared
    # directory and its descendants one contiguous, inclusive interval.
    paths = sorted({Path(r["output"]["path"]).parts
                    for r in [*state.running, *state.waiting.values()] if r["output"]})
    spans = {None: (0, 0)}
    for i, path in enumerate(paths):
        end = i + 1
        while end < len(paths) and paths[end][:len(path)] == path:
            end += 1
        spans[path] = (i + 1, end)

    def span(output):
        return spans[Path(output["path"]).parts if output else None]

    for record in state.running:
        for i, value in enumerate(record["need"]):
            fixed[i] -= value
        start, end = span(record["output"])
        rows.append([1, record["started_ms"], 0, start, *record["need"], end])
    ordered = sorted(state.waiting.values(), key=lambda r: (r["since"], r["ticket"]))
    for row in ordered:
        output = row["output"]
        start, end = span(output)
        # The same physical directory can also have a different spelling.
        blocked = not valid_output(output) or state.occupied(output)
        rows.append([4 if blocked else 0, row["since"] // 1_000_000, row["background"],
                     start, *row["need"], end])
    header = [time.monotonic_ns() // 1_000_000, config["fair_ms"], *bounds,
              *config["reserve"], *fixed]
    if reuse is not None:
        key = reuse.key(header, rows, state, ordered)
        forward = header[0] >= reuse.last_ms
        reuse.last_ms = header[0]
        if forward and key == reuse.previous:
            if metrics is not None:
                metrics["wait_reuses"] += 1
            return None
        reuse.previous = None
    index = invoke(module, ["--choose-ranges", *(str(x) for row in [header, *rows] for x in row)])
    if index == 0:
        if reuse is not None:
            reuse.previous = key
        return None
    if not 1 <= index <= len(rows) or rows[index - 1][0] != 0:
        raise ValueError("invalid crew_choose result")
    return ordered[index - 1 - len(state.running)]


def dispatch(root, config, module, state, owner, reuse):
    # The queue and all claims share one gate. A contender may grant another
    # launcher's ticket, but never learns or executes the other command.
    if state.uncertain() or not state.waiting:
        if reuse is not None:
            reuse.previous = None
        return
    bounds = limits(root, config)
    row = choose(module, config, bounds, state, reuse)
    if row is None:
        return
    token = row["ticket"]
    current = scan(root, config)
    if (token not in current.waiting or current.uncertain()
            or current.used[5] > state.used[5] or limits(root, config)[5] < bounds[5]
            or current.occupied(row["output"]) or not valid_output(row["output"])):
        return
    if token == owner:
        return True
    pending = root / "queue" / (token + ".wait")
    pending.rename(pending.with_suffix(f".{time.monotonic_ns() // 1_000_000}"))


def pickup(root, config, module, state, token):
    # The grant is charged already. Another worker can finish an output
    # during policy startup. Give Blood one fresh decision if that changed
    # the charge or free space, then fail closed on continued churn.
    for _ in range(2):
        bounds = limits(root, config)
        if cancelled or state.uncertain() or policy(module, bounds, config["reserve"],
                                                    state.used, ZERO):
            return False
        fresh = scan(root, config)
        if (token not in fresh.handoffs or fresh.uncertain()
                or not valid_output(fresh.handoffs[token]["output"])):
            return False
        if fresh.used[5] <= state.used[5] and limits(root, config)[5] >= bounds[5]:
            return True
        state = fresh
    return False


def fair_acquire(root, config, args, module):
    token = secrets.token_hex(16)
    pending = root / "queue" / (token + ".wait")
    deadline = args.deadline
    reuse = WaitResult() if config.get("reuse_waits") else None
    first = True
    # A locked inode follows the owner from submission through handoff.
    # The gate covers both the choice and publication of the reservation.
    with contextlib.ExitStack() as stack:
        while True:
            with gate(root, deadline=deadline, track="lock") as lock:
                if lock is None:
                    reason = "pool"
                    break
                state = scan(root, config)
                if first:
                    if len(state.running) + len(state.waiting) >= 256:
                        reason = "queue-full"
                        break
                    row = dict(ticket=token, since=time.monotonic_ns(), deadline=deadline,
                               need=args.need, output=args.output, background=int(args.background))
                    ticket = stack.enter_context(pending.with_suffix(".draft").open("x"))
                    fcntl.flock(ticket, fcntl.LOCK_EX)
                    json.dump(row, ticket)
                    ticket.flush()
                    Path(ticket.name).rename(pending)
                    state.waiting[token] = row
                grant = state.handoffs.get(token)
                if not grant and token not in state.waiting:
                    return
                current = pending.with_suffix(f".{grant['started_ms']}") if grant else pending
                if cancelled or (deadline and time.monotonic_ns() >= deadline):
                    current.unlink()
                    return
                if not valid_output(args.output):
                    current.unlink()
                    raise ValueError("output directory changed while queued")
                try:
                    if grant:
                        ready = pickup(root, config, module, state, token)
                    else:
                        ready = dispatch(root, config, module, state, token, reuse)
                except Exception:
                    # Release only our own ticket, still under the gate.
                    current.unlink(missing_ok=True)
                    raise
                if ready or grant or not deadline:
                    current.unlink(missing_ok=True)
                    if cancelled or (deadline and time.monotonic_ns() >= deadline):
                        return
                    if ready:
                        allocation = claim(root, args.need, args.output)
            if first:
                emit("queued", ticket=token)
            if ready:
                return allocation
            if first or grant:
                emit("blocked", reasons=["capacity-changed" if grant else "queue"])
                first = False
            if grant or not deadline:
                return
            time.sleep(min(.08, max(0, (deadline - time.monotonic_ns()) / 1e9)))
    if not cancelled:
        emit("blocked", reasons=[reason])


def warm_acquire(root, config, args, module):
    from crew_session import Session, Stopped

    def stopped():
        return cancelled or (args.deadline and time.monotonic_ns() >= args.deadline)

    # No pool, ticket or worker lock exists at fork. The policy process
    # cannot keep a claim alive, even if the launcher dies.
    before = time.perf_counter_ns()
    session = Session(BRIDGE, stopped)
    allocation = None
    try:
        session.load(module)
        if metrics is not None:
            metrics["bridge_starts"] = 1
            metrics["bridge_start_ns"] = time.perf_counter_ns() - before
        allocation = fair_acquire(root, config, args, session)
    except Stopped:
        return None
    finally:
        end = time.perf_counter_ns()
        clean = False
        try:
            clean = session.close()
        finally:
            if metrics is not None:
                metrics["bridge_stop_ns"] = time.perf_counter_ns() - end
            if allocation and not clean:
                # The lease is ours but no worker inherited it yet.
                with gate(root):
                    allocation[1].close()
                    scan(root, config)
    if allocation and not clean:
        raise ValueError("Wasm policy did not close cleanly")
    return allocation


@timed("admission_ns")
def acquire(root, config, args):
    module = module_for(root, config)
    if args.warm_wasm:
        if config.get("native") or "fair_ms" not in config or config.get("reuse_waits"):
            raise ValueError("--warm-wasm needs a fair Wasm pool without --reuse-waits")
        return warm_acquire(root, config, args, module)
    if "fair_ms" in config:
        return fair_acquire(root, config, args, module)
    if args.background:
        raise ValueError("--background requires a pool initialized with --fair-ms")
    deadline = time.monotonic() + args.wait
    previous = None
    cached = None
    reasons = None
    delay = .02
    while not cancelled:
        with gate(root / "objects", track="serial"):
            with gate(root, track="lock"):
                state = scan(root, config)
                snapshot = (limits(root, config), state.used, state.uncertain(),
                            state.occupied(args.output))
            if snapshot != cached:
                bounds, used, incomplete, occupied = cached = snapshot
                if occupied:
                    reasons = ["output"]
                elif incomplete:
                    reasons = ["scratch"]
                else:
                    reasons = policy(module, bounds, config["reserve"], used, args.need)
            if not reasons:
                with gate(root, track="lock"):
                    # Retained and live bytes can change during policy evaluation.
                    current = scan(root, config)
                    if not valid_output(args.output):
                        raise ValueError("output directory changed while queued")
                    if (not current.uncertain() and current.used[5] <= used[5]
                            and limits(root, config)[5] >= bounds[5]):
                        return claim(root, args.need, args.output)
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
    if not args.command or not math.isfinite(args.wait) or not 0 <= args.wait <= MAX / 1e9:
        raise ValueError("run needs a command and a nonnegative wait that fits signed nanoseconds")
    for signum in (signal.SIGINT, signal.SIGTERM):
        signal.signal(signum, cancel)
    args.output = output_for(root, args.output)
    submitted = time.monotonic_ns()
    args.deadline = submitted + int(args.wait * 1e9) if args.wait else 0
    global metrics
    if args.timing:
        metrics = dict(lock_wait_ns=0, lock_hold_ns=0, serial_wait_ns=0, serial_hold_ns=0,
                       scan_ns=0, scans=0, policy_ns=0, policy_calls=0, wait_reuses=0,
                       bridge_starts=0, bridge_start_ns=0, bridge_stop_ns=0,
                       admission_ns=0, worker_ns=0)
    try:
        allocation = acquire(root, config, args)
    finally:
        args.measurements, metrics = metrics, None
    if not allocation:
        return 128 + cancelled if cancelled else 75
    scratch, lease, record = allocation
    success = None
    try:
        env = dict(os.environ, ALPINE_SCRATCH=str(scratch), TMPDIR=str(scratch),
                   ALPINE_SCRATCH_BYTES=str(args.need[5]),
                   TEMP=str(scratch), TMP=str(scratch), PWD=str(scratch))
        env.pop("ALPINE_OUTPUT", None)
        if args.output:
            env["ALPINE_OUTPUT"] = args.output["path"]
        if args.read:
            env["ALPINE_ARTIFACT"] = str(artifacts.read_path(root / "objects", args.read))
        if cancelled:
            return 128 + cancelled
        # The lease and artifact lookup can outlast an admission deadline.
        if "fair_ms" in config and args.deadline and time.monotonic_ns() >= args.deadline:
            emit("blocked", reasons=["deadline"])
            return 75
        # The worker keeps the lock even if this launcher is killed.
        if args.timing:
            launch = time.perf_counter_ns()
        child = subprocess.Popen(args.command, cwd=scratch, env=env,
                                 start_new_session=True, pass_fds=(lease.fileno(),))
        emit("start", pid=child.pid, need=args.need,
             wait_ms=(time.monotonic_ns() - submitted) // 1_000_000)
        result = supervise(child, scratch, record)
        if args.timing:
            args.measurements["worker_ns"] = time.perf_counter_ns() - launch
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
    create.add_argument("--fair-ms", type=int, help="enable fair claims after this grace in ms")
    create.add_argument("--reuse-waits", action="store_true",
                        help="reuse an unchanged fair wait until the next promotion")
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
    worker.add_argument("--warm-wasm", action="store_true",
                        help="load the fair Wasm policy once for this admission")
    worker.add_argument("--timing", action="store_true", help="report admission and worker wall times")
    worker.add_argument("--background", action="store_true", help="lower priority until promotion")
    worker.add_argument("--output", type=Path, help="exclusive existing output directory")
    worker.add_argument("--read", metavar="DIGEST")
    worker.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    root = args.root.absolute()
    if root.resolve() != root:
        raise ValueError("use a real local directory without linked parents")
    if args.action == "init":
        return init(root, args)
    with artifacts.directory(root) as fd:
        check_private(fd)
        config = json.loads((root / "pool.json").read_text())
    if args.action == "status":
        with gate(root):
            state = scan(root, config)
            print(json.dumps(dict(active=len(state.running), used=state.used, scratch=state.meter,
                                  waiting=len(state.waiting), handoffs=len(state.handoffs), **config)))
            return
    if args.action == "put":
        print(artifacts.put(root / "objects", args.source))
    elif args.action == "edit":
        print(artifacts.edit(root / "objects", args.digest, args.dest))
    else:
        try:
            return execute(root, config, args)
        finally:
            if getattr(args, "measurements", None) is not None:
                emit("timing", **args.measurements)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        emit("error", reason=str(error))
        sys.exit(64)
