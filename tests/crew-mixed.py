"""Compare two local Crew pools. Run with python3 -B tests/crew-mixed.py /absolute/admit.

The outer reservation supplies two CPUs. Crew slots model admission, not CPU use.
A producer sends shard numbers over stdin at fixed offsets, even to queued jobs.
Workers never sleep to simulate computation. Only the producer controls arrivals.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import time

CLI = Path(__file__).resolve().parents[1] / "tools/crew.py"
PYTHON = [sys.executable, "-B"]
CHUNK = 128 * 1024
# One initial reader, one two-slot request, then a stream of single-slot readers.
SHARDS = {"initial": [0], "wide": [1, 2], "first": [3], "second": [4], "third": [5]}
# Milliseconds from observing the wide request blocked (classic) or queued (fair).
SCHEDULE = [
    (0, "release", "wide"),
    (0, "submit", "first"),
    (600, "submit", "second"),
    (850, "release", "first"),
    (1200, "submit", "third"),
    (1550, "release", "second"),
    (1800, "release", "initial"),
    (2500, "release", "third"),
]

WORKER = """
import time
print(time.monotonic_ns(), flush=True)
import hashlib, os, select, sys, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

out = Path(os.environ["ALPINE_OUTPUT"])
if not out.is_absolute() or out != Path(sys.argv[1]):
    raise RuntimeError("wrong output directory")
if not select.select([0], [], [], 10)[0]:
    raise TimeoutError("missing shard selection")
ids = list(map(int, sys.stdin.readline().split()))
if len(ids) != int(sys.argv[2]):
    raise ValueError("wrong shard count")
size = int(sys.argv[3])
barrier = threading.Barrier(2, timeout=3)

def digest(index):
    with open(os.environ["ALPINE_ARTIFACT"], "rb") as source:
        source.seek(index * size)
        data = source.read(size)
    if len(data) != size:
        raise ValueError("short input")
    if len(ids) == 2:
        barrier.wait()
    # hashlib releases the GIL for these buffers.
    return hashlib.sha256(data).digest()

if len(ids) == 2:
    with ThreadPoolExecutor(max_workers=2) as threads:
        result = b"".join(threads.map(digest, ids))
else:
    result = digest(ids[0])
with (out / "digest").open("xb") as dest:
    dest.write(result)
"""


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def compare(base, source, expected, policy, fair, limit):
    base.mkdir(mode=0o700)
    kept = base / "results"
    kept.mkdir(mode=0o700)
    for name in SHARDS:
        (kept / name).mkdir(mode=0o700)
    prefix = [*PYTHON, CLI, "--root", base / "pool"]

    def call(*args):
        result = subprocess.run([*prefix, *args], cwd=base, stdin=subprocess.DEVNULL,
                                capture_output=True, text=True, timeout=8)
        require(result.returncode == 0, result.stderr)
        return result.stdout.strip()

    mode = ["--fair-ms", "0"] if fair else []
    call("init", *policy, "--limit", ",".join(map(str, limit)), "--retained", kept, *mode)
    key = call("put", source)
    jobs, submitted, started, released = {}, {}, {}, {}
    begin = time.monotonic_ns()
    deadline = begin + 14_000_000_000

    def remaining():
        seconds = (deadline - time.monotonic_ns()) / 1e9
        require(seconds > 0, "mixed workload deadline exceeded")
        return seconds

    def submit(name):
        slots = len(SHARDS[name])
        flags = ["--background"] if fair and name == "wide" else []
        args = [*prefix, "run", "--wait", "9", "--read", key, "--output", kept / name,
                "--need", f"{slots * 1000},{slots * 64000000},0,0,0,16384", *flags,
                "--", *PYTHON, "-c", WORKER, kept / name, str(slots), str(CHUNK)]
        submitted[name] = time.monotonic_ns()
        jobs[name] = subprocess.Popen(args, cwd=base, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def line(stream, name):
        require(select.select([stream], [], [], min(5, remaining()))[0], f"{name} did not signal")
        data = stream.readline()
        require(data, f"{name} exited before signaling")
        return data

    try:
        submit("initial")
        begin = submitted["initial"]
        started["initial"] = int(line(jobs["initial"].stdout, "initial"))
        submit("wide")
        event = json.loads(line(jobs["wide"].stderr, "wide"))
        require(event["event"] == ("queued" if fair else "blocked"), event)
        origin = time.monotonic_ns()
        for offset, action, name in SCHEDULE:
            delay = (origin + offset * 1_000_000 - time.monotonic_ns()) / 1e9
            if delay > 0:
                time.sleep(min(delay, remaining()))
            if action == "submit":
                submit(name)
            else:
                pipe = jobs[name].stdin
                pipe.write((" ".join(map(str, SHARDS[name])) + "\n").encode())
                pipe.close()
                released[name] = time.monotonic_ns()

        for name, job in jobs.items():
            code = job.wait(timeout=remaining())
            require(code == 0, f"{name} exit {code}: {job.stderr.read().decode()}")
            if name not in started:
                started[name] = int(job.stdout.readline())
        end = time.monotonic_ns()
    finally:
        for job in jobs.values():
            if job.poll() is None:
                job.terminate()
        for job in jobs.values():
            job.wait(timeout=4)
            for stream in (job.stdin, job.stdout, job.stderr):
                stream.close()

    status = json.loads(call("status"))
    total = sum(map(len, expected.values()))
    require(status["active"] == status["waiting"] == 0, "pool did not drain")
    require(status["scratch"]["retained_bytes"] == status["used"][5] == total,
            "unexpected final scratch charge")
    for name, digest in expected.items():
        require((kept / name / "digest").read_bytes() == digest, f"{name} output mismatch")
        require(submitted[name] <= started[name] <= end, f"{name} invalid worker timestamp")

    if fair and limit[1] >= 192_000_000:
        require(all(started["wide"] < started[j] for j in ("first", "second", "third")),
                "a later arrival stole the protected CPU opening")

    def offsets(stamps, baseline):
        return {name: round((stamps[name] - baseline[name]) / 1e6, 3) for name in jobs}

    zero = dict.fromkeys(jobs, begin)
    return dict(mode="fair-ms-0" if fair else "classic", completed_tasks=len(jobs),
                matches=len(expected), elapsed_ms=round((end - begin) / 1e6, 3),
                submit_ms=offsets(submitted, zero), release_ms=offsets(released, zero),
                submit_to_worker_start_ms=offsets(started, submitted),
                final_charged_retained_bytes=status["used"][5])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", nargs="?", default=os.getenv("CREW_NATIVE"))
    parser.add_argument("--ram-blocker", action="store_true",
                        help="leave less than 128 MB free during the initial job")
    args = parser.parse_args()
    native = args.native
    limit = [2000, 160_000_000 if args.ram_blocker else 256_000_000, 0, 0, 0, 65536]
    path = Path(native or os.environ["CREW_POLICY"])
    require(path.is_absolute(), "expected absolute policy path")
    policy = ["--native-policy" if native else "--policy", path]
    tmp = Path(os.environ.get("TMPDIR", tempfile.gettempdir()))
    require(tmp.is_absolute() and tmp.resolve() == tmp, "expected absolute real TMPDIR")
    with tempfile.TemporaryDirectory(dir=tmp, prefix="crew-mixed-") as directory:
        root = Path(directory).resolve()
        require(root.parent == tmp, "expected a private directory inside TMPDIR")
        source = root / "tiles"
        # Six distinct, reproducible binary tiles. Each is processed once per pool.
        with source.open("xb") as out:
            for index in range(6):
                out.write(bytes((index * 31 + i) % 256 for i in range(256)) * (CHUNK // 256))
        data = source.read_bytes()
        expected = {name: b"".join(hashlib.sha256(data[i*CHUNK:(i+1)*CHUNK]).digest()
                                   for i in ids) for name, ids in SHARDS.items()}
        runs = [compare(root / mode, source, expected, policy, mode == "fair", limit)
                for mode in ("classic", "fair")]
        print(json.dumps(dict(policy="native" if native else "wasm", limit=limit,
                              schedule_origin="wide blocked (classic) or queued (fair)",
                              controlled_ms=SCHEDULE, slots={k: len(v) for k, v in SHARDS.items()},
                              timing="Monotonic wall ms from first submit through launcher exits. "
                                     "Wait includes process startup to first worker timestamp. "
                                     "Controlled stdin releases model input readiness. "
                                     "Slots are requests, not measured CPU use.",
                              runs=runs)))


if __name__ == "__main__":
    main()
