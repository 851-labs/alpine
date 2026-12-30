"""Exercise parallel feature integration and intentional failures in a disposable SDK host."""

from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SAMPLE = ROOT / "examples" / "relay"


def expect(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def run(*command, status=0):
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    expect(result.returncode == status,
           f"expected exit {status} from {command}, got {result.returncode}\n{result.stdout}{result.stderr}")
    return result.stdout


def demo(tmp):
    sdk = tmp / "sdk"
    features = tmp / "team"
    out = tmp / "host"
    features.mkdir()
    shutil.copy(SAMPLE / "features/contract.json", features)
    run("cmake", "-G", "Ninja", "-S", ROOT, "-B", tmp / "engine")
    run("cmake", "--install", tmp / "engine", "--prefix", sdk)
    cli = sdk / "lib/cmake/Alpine/features.py"

    def tool(command, *args, status=0):
        return run(sys.executable, cli, command, "--root", features, "--target", "relay",
                   *args, status=status)

    def build():
        return run("cmake", "--build", out, "--parallel", "2")

    def verify(*args, status=0):
        return json.loads(tool("verify", out / "relay_trace", "--ticks", "1420",
                               "--json", *args, status=status))

    def archives():
        return {p.name: p.stat().st_mtime_ns for p in (out / "alpine-blood").glob("*/*.a")}

    def reject(fragment):
        message = json.loads(tool("check", "--json", status=2))["error"]
        expect(fragment in message, message)
        print("CAUGHT", message)

    def contribute(folder):
        # Each worker has one writable package and runs its tests in isolation.
        work = tmp / "agents" / folder
        package = work / folder
        shutil.copytree(SAMPLE / "features" / folder, package)
        run("bash", cli.parent / "blood.sh", package, work / "out", f"relay_{folder}_rt", "test")
        package.rename(features / folder)
        return folder

    print("1  Install the SDK and run independent Blood contributors with two workers")
    with ThreadPoolExecutor(max_workers=2) as pool:
        for folder in pool.map(contribute, ("surge", "vault", "center")):
            print(f"PASS  {folder} local tests")
    print(tool("check"), end="")
    run("cmake", "-G", "Ninja", "-S", SAMPLE, "-B", out, "-DCMAKE_BUILD_TYPE=Release",
        "-DRELAY_USE_SDK=ON", f"-DCMAKE_PREFIX_PATH={sdk}", f"-DRELAY_FEATURES={features}")
    build()
    run("ctest", "--test-dir", out, "--output-on-failure")
    base = verify()
    print(f"PASS  3 packages, 2 x {base['ticks']} ticks, bonus {base['final']['bonus']}, {base['sha256']}")
    before = archives()

    print("2  Add a fourth agent's feature without editing the build, host or existing packages")
    tool("new", "bounty", "--owner", "missions", "--event", "contact", "--sum", "bonus")
    build()
    after = archives()
    expect(before.items() <= after.items() and len(after) == len(before) + 1,
           "adding bounty should build only its own Blood archive")
    expect("expected.json" in verify(status=2)["error"], "missing baseline must fail")
    candidate = verify("--snapshot", "bounty")
    expect(candidate["bounty"][-1] == [1420, 18], "bounty must pay once for each catch")
    bounty = features / "bounty"
    (bounty / "expected.json").write_text(json.dumps(candidate))
    result = verify()
    expect(result["final"]["bonus"] == base["final"]["bonus"] + 18, "incorrect sum")
    print(f"PASS  automatic discovery, 1 new archive, 18 catches, bonus {result['final']['bonus']}")

    print("3  Force ownership, symbol, dependency and ABI conflicts")
    path = bounty / "feature.json"
    spec = json.loads(path.read_text())
    rule = spec["outputs"]["bounty"]

    def variant(key="bounty", **edits):
        path.write_text(json.dumps({"owner": "missions", "outputs": {key: {**rule, **edits}}}))

    variant("bank")
    reject("'bank' claimed by both")
    failed = subprocess.run(["cmake", "--build", out, "--parallel", "1"],
                            stderr=subprocess.STDOUT, stdout=subprocess.PIPE, text=True)
    expect(failed.returncode and "claimed by both" in failed.stdout and after == archives(),
           "CMake should reject the conflict before compilation")
    variant(export="relay_precision")
    reject("'relay_precision' claimed by both")
    variant(reads=["bounty", "ghost"])
    reject("'ghost' without a provider")
    variant(reads=["contact", "bounty"])
    failed = subprocess.run(["cmake", "--build", out, "--parallel", "1"],
                            stderr=subprocess.STDOUT, stdout=subprocess.PIPE, text=True)
    expect(failed.returncode and "expected extern int32_t relay_bounty" in failed.stdout,
           f"ABI mismatch escaped validation\n{failed.stdout}")
    print("CAUGHT", next(line for line in failed.stdout.splitlines() if "expected extern" in line))

    print("4  Remove bounty and introduce a second-payout bug that passes the local Blood test")
    shutil.rmtree(bounty)
    build()
    expect(verify() == base, "removing the feature must restore the exact initial report")
    source = features / "surge/rules.blood"
    good = source.read_text()
    bad = good.replace("jackpot + 25", "if jackpot == 25 { jackpot + 26 } else { jackpot + 25 }")
    expect(bad != good, "regression fixture no longer matches the example")
    source.write_text(bad)
    build()
    run("ctest", "--test-dir", out, "-R", "relay.rules.surge", "--no-tests=error", "--output-on-failure")
    failures = verify(status=1)["failures"]
    expect(len(failures) == 1 and failures[0]["tick"] == 940 and failures[0]["output"] == "jackpot"
           and failures[0]["expected"] == 50 and failures[0]["actual"] == 51, str(failures))
    print("CAUGHT", json.dumps(failures[0], sort_keys=True))
    source.write_text(good)
    build()
    expect(verify() == base, "fixed rules must recover the entire deterministic trace")
    expect("no work to do" in build(), "unchanged packages unexpectedly rebuilt")
    print("PASS  repaired replay matches the initial trace, incremental build is clean")


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(line_buffering=True)
    with tempfile.TemporaryDirectory(prefix="alpine-demo-", dir=os.environ.get("TMPDIR")) as scratch:
        demo(Path(scratch).resolve())
