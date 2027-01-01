"""Rotate classic, fair and wait-reuse Crew traces. The outer job owns CPU limits."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import select
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
PY = [sys.executable, "-B"]
SHOT = ROOT / "tests/seedlight-shot.mjs"
LIMIT = [2000, 400_000_000, 0, 0, 0, 65536]
# Output subtree, independent work items (one per requested slot), scratch bytes.
JOBS = {
    "owner": ("tree/edit", [80], 8192),
    "nested": ("tree/edit/detail", [88], 8192),
    "wide": ("batch", [96, 108], 40960),
    "sibling": ("tree/other", [112], 40960),
    "late": ("late", [120], 8192),
}
MODES = ("classic", "fair", "reuse")
FIELDS = ("lock_wait_ns", "lock_hold_ns", "scan_ns", "policy_ns", "policy_calls",
          "scans", "wait_reuses", "admission_ns", "worker_ns")
CLOCK = time.monotonic_ns
PRESSURE = 32768

# One worker per launcher. Only the owner needs an external input gate.
WORKER = """
import time
start = time.monotonic_ns()
print(start, flush=True)
import hashlib, json, os, select, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

role, dest, script, *values = sys.argv[1:]
source = Path(os.environ["ALPINE_ARTIFACT"])
output = Path(os.environ["ALPINE_OUTPUT"])
if output != Path(dest) or not output.is_absolute():
    raise RuntimeError("unexpected output directory")
if role == "owner":
    if not select.select([0], [], [], 12)[0] or os.read(0, 1) != b"G":
        raise RuntimeError("missing producer release")

def check(cut):
    if script == "-":
        return hashlib.sha256(bytes([cut]) + source.read_bytes()).hexdigest()
    run = subprocess.run(["node", script, "--shared", str(cut)], check=True,
                         capture_output=True, text=True, timeout=6)
    result = json.loads(run.stdout)
    if result["cut"] != cut or int(result["inode"]) != source.stat().st_ino:
        raise RuntimeError("unexpected shot input")
    return result["digest"]

cuts = list(map(int, values))
begin = time.monotonic_ns()
if len(cuts) == 2:
    with ThreadPoolExecutor(max_workers=2) as threads:
        hashes = list(threads.map(check, cuts))
else:
    hashes = [check(cuts[0])]
with (output / "result").open("xb") as dest:
    dest.write(b"".join(bytes.fromhex(h) for h in hashes))
finish = time.monotonic_ns()
print(json.dumps(dict(begin=begin, finish=finish, inode=source.stat().st_ino)))
"""


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def timing(stderr, role, mode, compare_startup):
    events = [json.loads(line) for line in stderr.splitlines() if line.strip()]
    rows = [e for e in events if e.get("event") == "timing"]
    require(len(rows) == 1 and rows[0] == events[-1], f"{role}: missing unique final timing")
    row = rows[0]
    fields = FIELDS + tuple(k for k in ("serial_wait_ns", "serial_hold_ns") if k in row)
    if compare_startup:
        fields += ("bridge_starts", "bridge_start_ns", "bridge_stop_ns")
    for field in fields:
        require(type(row.get(field)) is int and row[field] >= 0, f"{role}: invalid {field}")
    if compare_startup:
        require(row["wait_reuses"] == 0, f"{mode}/{role}: reused a wait decision")
        expected = 1 if mode == "warm" else row["policy_calls"]
        require(row["bridge_starts"] == expected,
                f"{mode}/{role}: expected {expected} bridge starts, got {row['bridge_starts']}")
    hold = row["lock_hold_ns"]
    require(row["admission_ns"] >= row["lock_wait_ns"] + hold,
            f"{mode}/{role}: lock time exceeds admission")
    require(hold >= row["scan_ns"], f"{mode}/{role}: scan time exceeds lock hold")
    if mode != "classic":
        require(hold >= row["policy_ns"] + row["scan_ns"],
                f"{mode}/{role}: policy and scans exceed lock hold")
    return {k: row[k] for k in fields}


def trace(base, mode, policy, source, film, reference, compare_startup):
    pool = base / "pool"
    kept = base / "charged"
    for folder, _, _ in JOBS.values():
        (kept / folder).mkdir(parents=True)
    # A producer moves its own temporary input out of the charged tree once.
    pressure = kept / "pending"
    pressure.write_bytes(bytes(PRESSURE))
    prefix = [*PY, ROOT / "tools/crew.py", "--root", pool]

    def call(*args):
        p = subprocess.run([*prefix, *args], cwd=base, capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, timeout=10)
        require(p.returncode == 0, p.stderr)
        return p.stdout.strip()

    fair = mode != "classic"
    options = ["--fair-ms", "0"] if fair else []
    if mode == "reuse":
        options.append("--reuse-waits")
    call("init", *policy, "--limit", ",".join(map(str, LIMIT)), "--retained", kept,
         *options)
    key = call("put", source)
    artifact = pool / "objects" / key
    inode = artifact.stat().st_ino
    require(json.loads(call("status"))["scratch"]["retained_bytes"] == PRESSURE,
            "initial retained charge")
    jobs, submitted, rows, finished = {}, {}, {}, {}
    deadline = CLOCK() + 18_000_000_000

    def left():
        seconds = (deadline - CLOCK()) / 1e9
        require(seconds > 0, "trace safety deadline")
        return seconds

    def submit(role):
        folder, cuts, scratch = JOBS[role]
        slots = len(cuts)
        args = [*prefix, "run", "--timing", "--wait", "10", "--read", key,
                "--output", kept / folder, "--need", f"{slots*1000},{slots*180000000},0,0,0,{scratch}"]
        if mode == "warm":
            args.append("--warm-wasm")
        if fair and role == "wide":
            args.append("--background")
        args.extend(["--", *PY, "-c", WORKER, role, kept / folder,
                     SHOT if film else "-", *map(str, cuts)])
        submitted[role] = CLOCK()
        jobs[role] = subprocess.Popen(args, cwd=base, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def at(ms):
        delay = (origin + ms * 1_000_000 - CLOCK()) / 1e9
        if delay > 0:
            time.sleep(min(delay, left()))

    try:
        submit("owner")
        owner = jobs["owner"]
        require(select.select([owner.stdout], [], [], min(5, left()))[0], "owner did not start")
        first = owner.stdout.readline()
        require(first, "owner exited before readiness")
        origin = CLOCK()
        submit("nested")
        at(150)
        submit("wide")
        at(400)
        submit("sibling")
        at(950)
        freeing = CLOCK()
        pressure.rename(base / "released")
        freed = CLOCK()
        at(1100)
        submit("late")
        at(1600)
        owner.stdin.write(b"G")
        owner.stdin.flush()
        released = CLOCK()
        for role, p in jobs.items():
            out, err = p.communicate(timeout=left())
            require(p.returncode == 0, f"{role} exit {p.returncode}: {err.decode()}")
            row = timing(err, role, mode, compare_startup)
            lines = ((first if role == "owner" else b"") + out).splitlines()
            start, data = int(lines[0]), json.loads(lines[1])
            require(data["inode"] == inode, f"{role}: changed input")
            require(submitted[role] <= start <= data["begin"] <= data["finish"], role)
            finished[role] = data["finish"]
            rows[role] = dict(row, submit_ns=submitted[role]-submitted["owner"],
                              wait_ns=start-submitted[role], work_ns=data["finish"]-data["begin"])
        end = CLOCK()
    finally:
        for p in jobs.values():
            if p.poll() is None:
                p.terminate()
        for p in jobs.values():
            if p.poll() is None:
                p.communicate(timeout=5)

    sibling_start = submitted["sibling"] + rows["sibling"]["wait_ns"]
    require(sibling_start >= freeing,
            "sibling started without scratch capacity")
    require(submitted["nested"] + rows["nested"]["wait_ns"] >= finished["owner"],
            "overlapping nested writers")
    require(submitted["wide"] + rows["wide"]["wait_ns"] >= finished["owner"],
            "wide job overlapped owner")
    status = json.loads(call("status"))
    require(status["active"] == status["waiting"] == status["handoffs"] == 0, "pool not drained")
    results = {}
    for role, (folder, cuts, _) in JOBS.items():
        payload = (kept / folder / "result").read_bytes()
        require(len(payload) == 32 * len(cuts), f"{role}: wrong result size")
        for i, cut in enumerate(cuts):
            results[cut] = payload[32*i:32*(i+1)].hex()
    require(len(set(results.values())) == len(results), "duplicate work results")
    if not reference:
        reference.update(results)
    require(results == reference, f"{mode}: digest mismatch")
    charged = status["scratch"]["retained_bytes"]
    require(charged == status["used"][5] == 32 * len(results), "final retained charge")
    sums = {k: sum(row[k] for row in rows.values()) for k in rows["owner"] if k != "submit_ns"}
    return dict(mode=mode, completed=len(rows), matches=len(results), retained_bytes=charged,
                wall_ns=end-submitted["owner"], free_ns=freed-origin, release_ns=released-origin,
                sibling_before_owner_finish=sibling_start < finished["owner"], roles=rows, sums=sums)


def summary(runs):
    def stats(values):
        return [statistics.median(values), max(values)]

    def columns(records):
        return {k: stats([r[k] for r in records]) for k in records[0]}

    return dict(wall_ns=stats([r["wall_ns"] for r in runs]),
                sibling_before_owner_finish=sum(r["sibling_before_owner_finish"] for r in runs),
                sums=columns([r["sums"] for r in runs]),
                roles={role: columns([r["roles"][role] for r in runs]) for role in JOBS})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--native", type=Path)
    group.add_argument("--wasm", type=Path)
    parser.add_argument("--seedlight", type=Path)
    parser.add_argument("--rounds", type=int)
    parser.add_argument("--compare-startup", action="store_true",
                        help="alternate fair and warm Wasm admission for four rounds")
    args = parser.parse_args()
    order_modes = MODES
    if args.compare_startup:
        if not args.wasm or args.rounds not in (None, 4):
            parser.error("--compare-startup requires --wasm and four rounds")
        order_modes = ("fair", "warm")
        args.rounds = 4
    elif args.rounds is None:
        args.rounds = 3
    require(1 <= args.rounds <= 5, "expected 1 to 5 rounds")
    policy = ("--native-policy", args.native) if args.native else ("--policy", args.wasm)
    require(policy[1].is_absolute(), "expected absolute policy path")
    tmp = Path(os.environ.get("TMPDIR", tempfile.gettempdir()))
    require(tmp.is_absolute() and tmp.resolve() == tmp, "expected real TMPDIR")
    reference, runs = {}, []
    with tempfile.TemporaryDirectory(dir=tmp, prefix="crew-contention-") as name:
        root = Path(name).resolve()
        require(root.parent == tmp, "expected isolated scratch")
        if args.seedlight:
            source = args.seedlight.resolve(strict=True)
        else:
            source = root / "tiles"
            data = bytes(range(256)) * 512
            source.write_bytes(data)
            reference = {cut: hashlib.sha256(bytes([cut]) + data).hexdigest()
                         for _, cuts, _ in JOBS.values() for cut in cuts}
        for i in range(args.rounds):
            offset = i % len(order_modes)
            order = order_modes[offset:] + order_modes[:offset]
            for mode in order:
                with tempfile.TemporaryDirectory(dir=root) as base:
                    result = trace(Path(base), mode, policy, source, bool(args.seedlight),
                                   reference, args.compare_startup)
                    runs.append(dict(round=i+1, **result))
    modes = {m: summary([r for r in runs if r["mode"] == m]) for m in order_modes}
    # Digest raw 32-byte results in ascending cut order, once across all traces.
    aggregate = hashlib.sha256(b"".join(bytes.fromhex(reference[k]) for k in sorted(reference)))
    for r in runs:
        if args.compare_startup:
            r["late"] = r["roles"]["late"]
        del r["roles"]
    bridge_note = (" Fair policy_ns includes startup. Warm policy_ns measures request/reply. "
                   "Bridge startup and teardown are outside the warm lock."
                   if args.compare_startup else "")
    print(json.dumps(dict(policy="native" if args.native else "wasm", rounds=args.rounds,
                          aggregate_sha256=aggregate.hexdigest(),
                          workload="shot" if args.seedlight else "hash", limit=LIMIT,
                          schedule_ms=dict(nested=0, wide=150, sibling=400, free=950,
                                           late=1100, release=1600),
                          columns=["median", "observed_max"], runs=runs, summary=modes,
                          notes="ns monotonic. Wall from owner submit to launcher exits. "
                          "Role wait from submit to worker entry. Work after input, including output. "
                          "Sums across launchers overlap. Free and release offsets from owner ready. "
                          "Digest reference is first checked shot trace or independent tile hashes." + bridge_note),
                     separators=(",", ":")))


if __name__ == "__main__":
    main()
