"""Exercise fair turns with live launchers and pipe-gated, idle workers."""

import fcntl
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import time
import unittest


CLI = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
PYTHON = (sys.executable, "-B")
TIMEOUT = 8
WORKER = """
import os, select, sys
os.write(1, b"!")
if not select.select([0], [], [], 40)[0] or os.read(0, 1) != b".":
    sys.exit(90)
"""


def cleanup(proc):
    if proc.poll() is None:
        proc.terminate()
    try:
        proc.communicate(timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.communicate(timeout=TIMEOUT)
        raise


@unittest.skipUnless(os.getenv("CREW_NATIVE") or os.getenv("CREW_POLICY"),
                     "requires CREW_NATIVE or CREW_POLICY")
class CrewTurns(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-turns-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.cli = [*PYTHON, CLI, "--root", self.base / "pool"]
        native = os.getenv("CREW_NATIVE")
        self.call("init", "--native-policy" if native else "--policy",
                  native or os.environ["CREW_POLICY"], "--fair-ms", "0",
                  "--limit", "2000,400,0,0,0,3000")

    def call(self, *args, code=0):
        result = subprocess.run([*self.cli, *args], cwd=self.base, timeout=TIMEOUT,
                                stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(result.returncode, code, result.stderr)
        return result

    def pool(self, active, waiting, ram=0):
        status = json.loads(self.call("status").stdout)
        self.assertEqual((status["active"], status["waiting"]), (active, waiting), status)
        self.assertEqual(status["used"][1], ram, status)
        return status["used"][0]

    def event(self, proc, *names):
        deadline = time.monotonic() + TIMEOUT
        line = bytearray()
        while not line.endswith(b"\n"):
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, names)
            self.assertTrue(select.select([proc.stderr], [], [], remaining)[0], names)
            byte = proc.stderr.read(1)
            self.assertTrue(byte, f"launcher exited before {names}")
            line.extend(byte)
        data = json.loads(line)
        self.assertIn(data["event"], names, data)
        return data

    def queue(self, cores=1, ram=0, wait=20):
        need = f"{1000 * cores},{ram},0,0,0,100"
        proc = subprocess.Popen([*self.cli, "run", "--need", need, "--wait", str(wait),
                                 "--", *PYTHON, "-c", WORKER], cwd=self.base,
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, bufsize=0)
        self.addCleanup(cleanup, proc)
        ticket = self.event(proc, "queued")["ticket"]
        self.assertIsInstance(ticket, str)
        self.assertTrue(ticket)
        return proc

    def ready(self, proc):
        event = self.event(proc, "blocked", "start")
        if event["event"] == "blocked":
            event = self.event(proc, "start")
        self.assertGreaterEqual(event["wait_ms"], 0)
        self.assertTrue(select.select([proc.stdout], [], [], TIMEOUT)[0], "worker not ready")
        self.assertEqual(proc.stdout.read(1), b"!")
        return proc

    def release(self, proc):
        proc.stdin.write(b".")
        self.assertEqual(proc.wait(timeout=TIMEOUT), 0)

    def contended_exit(self, cancel):
        holder = self.ready(self.queue(2))
        started = time.monotonic()
        waiter = self.queue(wait=20 if cancel else 2)
        self.event(waiter, "blocked")
        fd = os.open(self.base / "pool", os.O_DIRECTORY | os.O_NOFOLLOW)
        try:
            deadline = time.monotonic() + 2
            while True:
                try:
                    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    self.assertLess(time.monotonic(), deadline, "cannot take pool gate")
                    time.sleep(.01)
            self.assertIsNone(waiter.poll())
            if cancel:
                # Allow the waiter to retry admission while we hold the gate.
                with self.assertRaises(subprocess.TimeoutExpired):
                    waiter.wait(timeout=.3)
                waiter.terminate()
                self.assertEqual(waiter.wait(timeout=2), 143)
            else:
                self.assertEqual(waiter.wait(timeout=4), 75)
                self.assertGreaterEqual(time.monotonic() - started, 2)
        finally:
            os.close(fd)
        out, log = waiter.communicate(timeout=TIMEOUT)
        self.assertEqual(out, b"")
        self.assertNotIn("start", [json.loads(line)["event"] for line in log.splitlines()])
        self.assertEqual(self.pool(1, 0), 2000)
        self.release(holder)
        self.assertEqual(self.pool(0, 0), 0)

    def test_timeout_while_pool_gate_held(self):
        self.contended_exit(cancel=False)

    def test_cancel_while_pool_gate_held(self):
        self.contended_exit(cancel=True)

    def protected_gap(self):
        left = self.ready(self.queue())
        right = self.ready(self.queue())
        wide = self.queue(2)
        refill = self.queue()
        self.assertEqual(self.pool(2, 2), 2000)
        self.release(left)
        # Force a fresh admission decision with one core available. A status
        # snapshot alone could pass before the queued refill polls again.
        probe = self.call("run", "--need", "1000,0,0,0,0,100", "--wait", "0",
                          "--", *PYTHON, "-c", "print('unexpected')", code=75)
        self.assertEqual(probe.stdout, b"")
        events = [json.loads(line)["event"] for line in probe.stderr.splitlines()]
        self.assertIn("blocked", events)
        self.assertNotIn("start", events)
        self.assertEqual(self.pool(1, 2), 1000)
        return right, wide, refill

    def test_drain_before_refills(self):
        right, wide, refill = self.protected_gap()
        second = self.queue()
        self.release(right)
        self.ready(wide)
        self.assertEqual(self.pool(1, 2), 2000)
        self.release(wide)
        self.ready(refill)
        self.ready(second)
        self.assertEqual(self.pool(2, 0), 2000)
        self.release(refill)
        self.release(second)
        self.assertEqual(self.pool(0, 0), 0)

    def test_cancel_reopens_gap(self):
        right, wide, refill = self.protected_gap()
        wide.terminate()
        self.assertEqual(wide.wait(timeout=TIMEOUT), 143)
        self.assertEqual(wide.stdout.read(1), b"")
        self.ready(refill)
        self.assertEqual(self.pool(2, 0), 2000)
        self.release(refill)
        self.release(right)
        self.assertEqual(self.pool(0, 0), 0)

    def test_ram_blocked_waiter_allows_cpu_work(self):
        owner = self.ready(self.queue(ram=400))
        other = self.ready(self.queue())
        wide = self.queue(2, ram=1)
        refill = self.queue()
        self.assertEqual(self.pool(2, 2, ram=400), 2000)
        self.release(other)
        self.ready(refill)
        self.assertEqual(self.pool(2, 1, ram=400), 2000)
        self.release(refill)
        self.assertEqual(self.pool(1, 1, ram=400), 1000)
        self.release(owner)
        self.ready(wide)
        self.assertEqual(self.pool(1, 0, ram=1), 2000)
        self.release(wide)
        self.assertEqual(self.pool(0, 0), 0)


if __name__ == "__main__":
    unittest.main()
