"""Measure real Seedlight film checks in separate processes on one local pool."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / "tools/crew.py"
CHECK = ROOT / "tests/seedlight-shot.mjs"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", action="store_true", help="use the Blood executable for admission")
    parser.add_argument("policy", type=Path)
    parser.add_argument("seedlight", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="crew-demo-") as tmp:
        pool = Path(tmp).resolve() / "pool"
        prefix = [sys.executable, "-B", str(CLI), "--root", str(pool)]

        def call(*cmd):
            p = subprocess.run([*prefix, *cmd], capture_output=True, text=True, timeout=20)
            if p.returncode:
                raise RuntimeError(p.stderr)
            return p.stdout.strip()

        call("init", "--native-policy" if args.native else "--policy", str(args.policy), "--limit", "2250,400000000,0,0,0,262144",
             "--reserve", "250,80000000,0,0,0,131072")
        key = call("put", str(args.seedlight))
        obj = pool / "objects" / key
        size = obj.stat().st_size

        def check(cut):
            result = call("run", "--wait", "10", "--read", key,
                          "--need", "1000,160000000,0,0,0,65536",
                          "--", "node", str(CHECK), "--shared", str(cut))
            return json.loads(result)

        cuts = [84, 90, 108, 120]
        start = time.perf_counter()
        serial = list(map(check, cuts))
        mid = time.perf_counter()
        with ThreadPoolExecutor(max_workers=4) as workers:
            parallel = list(workers.map(check, cuts))
        end = time.perf_counter()
        if parallel != serial or len({r["digest"] for r in serial}) != len(cuts):
            raise RuntimeError("parallel checks differ or cuts have no effect")
        if any(int(r["inode"]) != obj.stat().st_ino for r in parallel + serial):
            raise RuntimeError("workers used separate files")
        if json.loads(call("status"))["active"]:
            raise RuntimeError("workers still active")
        print(json.dumps(dict(policy="native" if args.native else "wasm", cuts=cuts, frames_per_cut=240, limit=2,
                              serial_s=round(mid-start, 4), parallel_s=round(end-mid, 4),
                              matches=len(cuts), artifact_bytes=size,
                              avoided_input_copies_bytes=(len(cuts)-1)*size)))


if __name__ == "__main__":
    main()
