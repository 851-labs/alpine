"""Check live scratch accounting with two independent launchers in one pool."""

import fcntl
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import unittest


CLI = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
PYTHON = (sys.executable, "-B")
TIMEOUT = 12

# The first file fits exactly. Only the second file puts the worker over.
# EOF releases either worker on test failure. A timeout is never a clean exit.
WORKER = """
import json, os, select, sys
from pathlib import Path

def command():
    if not select.select([0], [], [], 60)[0]:
        sys.exit(90)
    return os.read(0, 1)

first = Path("first")
payload = sys.argv[1].encode("ascii") * 600
first.write_bytes(payload)
print(json.dumps(os.getcwd()), flush=True)
action = command()
if action in (b"G", b"A"):
    Path("second").write_bytes(b"+" * 209)
    if action == b"A":
        print("grown", flush=True)
    command()
    sys.exit(91)
if action != b"R" or first.read_bytes() != payload:
    sys.exit(92)
print("released", flush=True)
"""


def events(stderr):
    return [json.loads(line) for line in stderr.splitlines() if line.strip()]


def request(size, script, *args):
    return ["run", "--need", f"1,0,0,0,0,{size}", "--", *PYTHON, "-c", script, *args]


def close_worker(proc):
    try:
        proc.communicate(timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.communicate(timeout=TIMEOUT)
        raise


@unittest.skipUnless(os.environ.get("CREW_NATIVE") or os.environ.get("CREW_POLICY"),
                     "requires CREW_NATIVE or CREW_POLICY")
class CrewPressureTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-pressure-", dir=os.getenv("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.prefix = [*PYTHON, CLI, "--root", self.base / "pool"]
        native = os.getenv("CREW_NATIVE")
        policy = Path(native or os.environ["CREW_POLICY"]).absolute()
        self.call("init", "--native-policy" if native else "--policy", policy,
                  "--limit", "2000,400,2,600,1000,3000")

    def call(self, *args, code=0):
        result = subprocess.run([*self.prefix, *args], cwd=self.base, text=True,
                                stdin=subprocess.DEVNULL, capture_output=True,
                                timeout=TIMEOUT)
        self.assertEqual(result.returncode, code, (args, result.stdout, result.stderr))
        return result

    def start(self, label):
        proc = subprocess.Popen([*self.prefix, *request(600, WORKER, label)],
                                cwd=self.base, stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.addCleanup(close_worker, proc)
        return proc

    def ready(self, proc):
        self.assertTrue(select.select([proc.stdout], [], [], TIMEOUT)[0], "no readiness")
        line = proc.stdout.readline()
        self.assertTrue(line, "worker exited before readiness")
        return Path(json.loads(line))

    def check_pool(self, active, retained):
        status = json.loads(self.call("status").stdout)
        self.assertEqual(status["active"], active)
        self.assertEqual(status["used"][5], 600 * active + retained)
        scratch = status["scratch"]
        self.assertEqual(scratch["reserved_bytes"], 600 * active)
        self.assertEqual(scratch["active_bytes"], 600 * active)
        self.assertEqual(scratch["retained_bytes"], retained)

    def test_write_lock_prevents_cleanup_after_lease_closes(self):
        worker = self.start("W")
        directory = self.ready(worker)
        # Simulate a producer with only the directory lock, no lease fd.
        fd = os.open(directory, os.O_DIRECTORY)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            _, err = worker.communicate(b"R", timeout=TIMEOUT)
            self.assertEqual(worker.returncode, 0, err)
            self.check_pool(1, 0)
            self.assertEqual((directory / "first").read_bytes(), b"W" * 600)
        finally:
            os.close(fd)
        self.check_pool(0, 600)
        self.assertEqual((directory / "first").read_bytes(), b"W" * 600)

    def test_live_orphan_overage_is_charged_then_retained(self):
        launcher = self.start("L")
        directory = self.ready(launcher)
        launcher.kill()  # Our synthetic worker still owns the inherited lease.
        launcher.wait(timeout=TIMEOUT)
        launcher.stdin.write(b"A")
        launcher.stdin.flush()
        self.assertTrue(select.select([launcher.stdout], [], [], TIMEOUT)[0])
        self.assertEqual(launcher.stdout.readline(), b"grown\n")
        status = json.loads(self.call("status").stdout)
        self.assertEqual(status["active"], 1)
        self.assertEqual(status["scratch"]["reserved_bytes"], 600)
        self.assertEqual(status["scratch"]["active_bytes"], 809)
        self.assertEqual(status["used"][5], 809)
        self.assertEqual(self.call(*request(2192, "print('unexpected')"), code=75).stdout, "")
        # No launcher remains to send a signal. Release the worker via its pipe.
        launcher.communicate(b"R", timeout=TIMEOUT)
        self.check_pool(0, 809)
        self.assertEqual((directory / "second").read_bytes(), b"+" * 209)

    def test_only_overrunning_worker_stops(self):
        bad = self.start("B")
        good = self.start("H")
        bad_dir = self.ready(bad)
        good_dir = self.ready(good)
        self.assertNotEqual(bad_dir, good_dir)
        self.assertEqual((bad_dir / "first").read_bytes(), b"B" * 600)
        self.assertEqual((good_dir / "first").read_bytes(), b"H" * 600)
        self.check_pool(2, 0)

        # Keep stdin open until the launcher stops the worker. Closing it via
        # communicate here would allow the worker to exit on its own.
        bad.stdin.write(b"G")
        bad.stdin.flush()
        self.assertEqual(bad.wait(timeout=5), 125)
        self.assertTrue(select.select([bad.stdout], [], [], TIMEOUT)[0])
        self.assertEqual(bad.stdout.read(1), b"", "worker still holds stdout")
        log = events(bad.stderr.read())
        overruns = [(e["limit_bytes"], e["measured_bytes"]) for e in log
                    if e["event"] == "overrun"]
        self.assertEqual(overruns, [(600, 809)], log)

        def check_retained():
            self.assertEqual((bad_dir / "first").read_bytes(), b"B" * 600)
            self.assertEqual((bad_dir / "second").read_bytes(), b"+" * 209)

        self.check_pool(1, 809)
        check_retained()
        probe = 'print("started")'
        blocked = self.call(*request(1592, probe), code=75)
        self.assertEqual(blocked.stdout, "")
        log = events(blocked.stderr)
        self.assertEqual([e["reasons"] for e in log if e["event"] == "blocked"],
                         [["scratch"]], log)
        self.assertFalse(any(e["event"] == "start" for e in log))
        self.check_pool(1, 809)
        self.assertIsNone(good.poll())
        self.assertEqual((good_dir / "first").read_bytes(), b"H" * 600)
        out, err = good.communicate(b"R", timeout=TIMEOUT)
        self.assertEqual(good.returncode, 0, err)
        self.assertEqual(out.strip(), b"released")
        self.assertFalse(good_dir.exists())
        self.check_pool(0, 809)
        self.assertEqual(self.call(*request(2191, probe)).stdout.strip(), "started")
        self.check_pool(0, 809)
        check_retained()


if __name__ == "__main__":
    unittest.main()
