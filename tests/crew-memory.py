"""Linux-only sampling of a private Crew pool with real Seedlight jobs."""
import argparse
import ctypes
import json
import os
from pathlib import Path
import select
import signal
from statistics import median
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
PY = (sys.executable, "-B")
LIMIT = "2000,360000000,0,0,0,32768"
JOB = "1000,180000000,0,0,0,8192"
HOLD = """
import os, select
os.write(1, b"H")
if not select.select([0], [], [], 20)[0] or os.read(0, 1) != b"G":
    raise SystemExit(91)
"""
INTERVAL = .02
CLOCK = time.monotonic


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def memory(pid, parent):
    # Pin the proc directory. A short-lived child can exit mid-sweep.
    directory = os.open(f"/proc/{pid}", os.O_RDONLY | os.O_DIRECTORY)
    try:
        def fields(name):
            with os.fdopen(os.open(name, os.O_RDONLY, dir_fd=directory)) as f:
                return dict(line.split(":", 1) for line in f if ":" in line)

        if int(fields("status").get("PPid", "-1")) != parent:
            raise ProcessLookupError
        data = fields("smaps_rollup")
        keys = ("Pss", "Private_Clean", "Private_Dirty", "Rss")
        if not all(data.get(k, "").strip() for k in keys):
            # An exiting process can lose its address space during the read.
            if fields("status").get("State", "X").strip()[0] in "XZ":
                raise ProcessLookupError
            raise RuntimeError("incomplete live smaps_rollup")
        pss, clean, dirty, rss = (int(data[k].split()[0]) for k in keys)
        return pss, clean + dirty, rss
    finally:
        os.close(directory)


def children(pid):
    # Only Crew launchers spawn processes in this fixture, on their main
    # thread. The plain Node checks, policy bridges and gate reader are leaves.
    return [int(s) for s in Path(f"/proc/{pid}/task/{pid}/children").read_text().split()]


def sweep(jobs):
    rows, gone = [], 0
    # Enumerate first so a retiring one-shot bridge and its replacement
    # cannot both contribute memory to the same sweep.
    targets = [(p.pid, pid) for p in jobs if p.poll() is None
               for pid in (p.pid, *children(p.pid))]
    for root, pid in targets:
        try:
            rows.append((root, pid, memory(pid, os.getpid() if pid == root else root)))
        except (FileNotFoundError, ProcessLookupError):
            gone += 1
    return rows, gone


def total(rows):
    return tuple(sum(m[i] for _, _, m in rows) for i in range(3))


def middle(series):
    return [median(column) for column in zip(*series)]


def peaks(series):
    return [max(column) for column in zip(*series)]


def report(samples, gate_pid, workers):
    # Attribute the worker PIDs after reading Crew's start events, even
    # when a sample arrived before the corresponding pipe notification.
    pool, group, extra, active, bridges = [], [], [], [], []
    for rows, _, _ in samples:
        queued = [r for r in rows if r[0] != gate_pid]
        pool.append(total(rows))
        group.append(total(queued))
        extra.append(total([r for r in rows if r[1] not in workers]))
        bridges.append(sum(a != b and b not in workers for a, b, _ in queued))
        if any(pid in workers for _, pid, _ in queued):
            active.append(group[-1])
    return dict(samples=len(samples), gone=sum(n for _, n, _ in samples),
                max_sweep_ms=round(max(t for _, _, t in samples) * 1000, 2),
                pool_median=middle(pool), pool_peak=peaks(pool),
                jobs_median=middle(group), jobs_peak=peaks(group),
                outside_peak=peaks(extra), working_peak=peaks(active) if active else None,
                bridges=[median(bridges), max(bridges)])


def trace(prefix, key, artifact, mode, tasks, abort=False):
    jobs, logs, phases = [], {}, {}
    end = CLOCK() + 16

    def start(command, need, wait, warm):
        p = subprocess.Popen([*prefix, "run", "--read", key, "--timing",
                              "--need", need, "--wait", str(wait),
                              *(["--warm-wasm"] if warm else []), "--", *command],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, bufsize=0)
        jobs.append(p)
        logs[p] = bytearray()
        return p

    def sample(name, done, seconds=None):
        rows = phases[name] = []
        begin = CLOCK()
        while True:
            now = CLOCK()
            require(now < end, f"{name} timed out")
            if seconds is not None and now >= begin + seconds:
                break
            if done() and rows:
                break
            data, lost = sweep(jobs)
            rows.append((data, lost, CLOCK() - now))
            time.sleep(max(0, now + INTERVAL - CLOCK()))
        require(rows, f"no {name} samples")

    def queued():
        for p in jobs[1:]:
            require(p.poll() is None, f"early launcher exit {p.returncode} {logs[p]}")
            if select.select([p.stderr], [], [], 0)[0]:
                logs[p].extend(os.read(p.stderr.fileno(), 8192))
        return all(b'"event": "blocked"' in logs[p] for p in jobs[1:])

    gate = start([*PY, "-c", HOLD], LIMIT, 6, False)
    try:
        require(select.select([gate.stdout], [], [], 5)[0] and gate.stdout.read(1) == b"H",
                "gate did not start")
        sample("baseline", lambda: False, .14)
        for i, task in enumerate(tasks):
            command = (["node", ROOT / "tests/seedlight-shot.mjs", "--shared", str(task)]
                       if task else ["node", ROOT / "tests/seedlight-wasm.mjs", artifact])
            start(command, JOB, 2.6 if abort and i == 1 else 12, mode == "warm")
        sample("forming", queued)
        require(len(list((artifact.parents[1] / "queue").glob("*.wait"))) == len(tasks),
                "not all launchers queued")
        sample("blocked", lambda: False, 1)
        require(all(p.poll() is None for p in jobs), "lost a waiting launcher")
        if abort:
            jobs[1].terminate()
            sample("cancel", lambda: jobs[1].poll() is not None)
            sample("remaining", lambda: jobs[2].poll() is not None)
            require(gate.poll() is None and children(os.getpid()) == [gate.pid],
                    "unexpected child after cancellation or expiry")
        released = CLOCK()
        gate.stdin.write(b"G")
        sample("drain", lambda: all(p.poll() is not None for p in jobs))
        drain_ms = round(1000 * (CLOCK() - released), 1)
        workers, results, starts, calls = set(), [], 0, 0
        for i, p in enumerate(jobs):
            out, err = p.communicate(timeout=2)
            log = logs[p] + err
            expected = [0, 143, 75][i] if abort else 0
            require(p.returncode == expected, (p.returncode, expected, log))
            events = [json.loads(line) for line in log.splitlines()]
            worker = [e["pid"] for e in events if e["event"] == "start"]
            require(len(worker) == int(expected == 0), events)
            workers.update(worker)
            if i == 0:
                continue
            timing, = [e for e in events if e["event"] == "timing"]
            count = timing["policy_calls"]
            require(count > 0 and timing["wait_reuses"] == 0 and
                    timing["bridge_starts"] == (1 if mode == "warm" else count), timing)
            starts += timing["bridge_starts"]
            calls += count
            if abort:
                require(not out, "unexpected worker output")
            elif tasks[i-1]:
                cut = json.loads(out)
                require(cut["cut"] == tasks[i-1] and int(cut["inode"]) == artifact.stat().st_ino,
                        "film edit read the wrong input")
                results.append(cut["digest"])
            else:
                expected_text = f"Seedlight Wasm exports passed, {artifact.stat().st_size} bytes, zero imports"
                require(out.decode().strip() == expected_text, out)
                results.append("replay")
    finally:
        for p in jobs:
            if p.poll() is None:
                p.terminate()
        for p in jobs:
            try:
                p.wait(timeout=2)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=2)
            for stream in (p.stdin, p.stdout, p.stderr):
                stream.close()
        # This standalone probe adopts only its own test descendants.
        # An orphan or zombie fails the trial even on an error path.
        lost = children(os.getpid())
        for pid in lost:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
        require(not lost, f"unexpected children after drain {lost}")
    status = json.loads(subprocess.check_output([*prefix, "status"], timeout=4))
    require(not any(status[k] for k in ("active", "waiting", "handoffs")) and
            not any(status["used"]), status)
    stats = {k: report(v, gate.pid, workers) for k, v in phases.items()}
    full = stats["blocked"]
    require(full["samples"] >= 20 and full["working_peak"] is None, full)
    require(full["bridges"][1] <= (len(tasks) if mode == "warm" else 1), full)
    if mode == "warm":
        require(full["bridges"][0] == len(tasks), full)
    if not abort:
        require(stats["drain"]["working_peak"], "missed every worker")
    delta = [a - b for a, b in zip(full["pool_median"], stats["baseline"]["pool_median"])]
    return dict(mode=mode, tasks=tasks, abort=abort, phases=stats, added=delta,
                bridge_starts=starts, calls=calls, drain_ms=drain_ms, results=results,
                remaining_children=0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("policy", type=Path)
    parser.add_argument("seedlight", type=Path)
    args = parser.parse_args()
    require(sys.platform == "linux" and not children(os.getpid()), "run standalone on Linux")
    # PR_SET_CHILD_SUBREAPER applies only to this short-lived probe.
    require(ctypes.CDLL(None).prctl(36, 1, 0, 0, 0) == 0, "cannot track orphaned children")
    with tempfile.TemporaryDirectory(prefix="crew-memory-") as tmp:
        pool = Path(tmp).resolve() / "pool"
        prefix = [*PY, ROOT / "tools/crew.py", "--root", pool]
        subprocess.run([*prefix, "init", "--policy", args.policy.absolute(),
                        "--limit", LIMIT, "--fair-ms", "0"], timeout=8, check=True)
        key = subprocess.check_output([*prefix, "put", args.seedlight.absolute()],
                                      text=True, timeout=6).strip()
        artifact = pool / "objects" / key
        runs, references = [], {}
        for round_no, modes in enumerate((("fair", "warm"), ("warm", "fair")), 1):
            for tasks in ([0] if round_no == 1 else [108], [0, 108], [0, 108, 0, 84]):
                for mode in modes:
                    run = trace(prefix, key, artifact, mode, tasks)
                    for task, result in zip(tasks, run["results"], strict=True):
                        require(references.setdefault(task, result) == result, "different output")
                    runs.append(dict(round=round_no, **run))
        require(references[84] != references[108], "cut did not change")
        for mode in ("fair", "warm"):
            runs.append(trace(prefix, key, artifact, mode, [0, 108], abort=True))
        print(json.dumps(dict(columns_kib=["pss", "private", "summed_rss"], replay_task=0,
                              interval_ms=INTERVAL*1000, runs=runs), separators=(",", ":")))


if __name__ == "__main__":
    main()
