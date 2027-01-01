"""A contender may grant another launcher's ticket before its owner wakes."""

import json
import os
from pathlib import Path
import select
import signal
import subprocess
import sys
import tempfile
import time
import unittest


CLI = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
PYTHON = (sys.executable, "-B")
NEED = "1000,0,0,0,0,1024"
TIMEOUT = 5
BLOCKER = """
import os, select
os.write(1, b"!")
if not select.select([0], [], [], 20)[0] or os.read(0, 1) != b".":
    raise SystemExit(90)
"""


def rescue(proc):
    # Never resume a stopped waiter on a failed assertion. Closing stdin
    # also releases the pipe-gated worker if its launcher failed.
    if proc.poll() is None:
        proc.kill()
    proc.communicate(timeout=TIMEOUT)


@unittest.skipUnless(sys.platform.startswith("linux") and
                     (os.getenv("CREW_NATIVE") or os.getenv("CREW_POLICY")),
                     "requires Linux and a Crew policy")
class CrewHandoff(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-handoff-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.retained = self.base / "retained"
        self.retained.mkdir()
        self.cli = [*PYTHON, CLI, "--root", self.base / "pool"]
        native = os.getenv("CREW_NATIVE")
        policy = native or os.environ["CREW_POLICY"]
        self.assertTrue(Path(policy).is_absolute())
        self.call("init", "--native-policy" if native else "--policy", policy,
                  "--limit", NEED, "--fair-ms", "0", "--retained", self.retained)

    def call(self, *args, code=0):
        result = subprocess.run([*self.cli, *args], cwd=self.base, capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=TIMEOUT)
        self.assertEqual(result.returncode, code, result.stderr)
        return result.stdout

    def launch(self, script, expire=False):
        cli = self.cli
        if expire:
            # Advance only this launcher's clock after Blood rechecks the
            # offered charge, before the host scans the ticket again.
            shim = """
import sys
from pathlib import Path
sys.path.insert(0, str(Path(sys.argv.pop(1)).parent))
import crew
check = crew.policy
def late(*args):
    result = check(*args)
    clock = crew.time.monotonic_ns
    crew.time.monotonic_ns = lambda: clock() + 30_000_000_000
    return result
crew.policy = late
sys.exit(crew.main())
"""
            cli = [*PYTHON, "-c", shim, *self.cli[len(PYTHON):]]
        proc = subprocess.Popen([*cli, "run", "--need", NEED, "--wait", "15",
                                 "--", *PYTHON, "-c", script], cwd=self.base,
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, bufsize=0)
        self.addCleanup(rescue, proc)
        return proc

    def pool(self, active, waiting, handoffs):
        data = json.loads(self.call("status"))
        self.assertEqual((data["active"], data["waiting"], data["handoffs"]),
                         (active, waiting, handoffs), data)
        return data

    def stop_waiter(self, proc):
        # Read complete events with a deadline even if the pipe supplies
        # a partial line, or both events arrive in the same read.
        deadline = time.monotonic() + TIMEOUT
        buf = b""
        ticket = None
        while True:
            left = deadline - time.monotonic()
            self.assertTrue(left > 0 and select.select([proc.stderr], [], [], left)[0],
                            "no blocked event")
            chunk = os.read(proc.stderr.fileno(), 4096)
            self.assertTrue(chunk, "waiter exited before blocking")
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                event = json.loads(line)
                if event["event"] == "blocked":
                    # Crew emits this outside the gate, before the poll delay.
                    proc.send_signal(signal.SIGSTOP)
                    self.assertTrue(ticket)
                    return
                self.assertEqual(event["event"], "queued", event)
                ticket = event["ticket"]
                self.assertIsInstance(ticket, str)

    def stopped(self, proc):
        # Leave the stop notification available for a second check.
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            info = os.waitid(os.P_PID, proc.pid, os.WSTOPPED | os.WNOHANG | os.WNOWAIT)
            if info is not None:
                self.assertEqual((info.si_code, info.si_status), (os.CLD_STOPPED, signal.SIGSTOP))
                return
            self.assertIsNone(proc.poll(), "waiter exited")
            time.sleep(.01)
        self.fail("waiter did not stop")

    def handoff(self, expire=False):
        owner = self.launch(BLOCKER)
        self.assertTrue(select.select([owner.stdout], [], [], TIMEOUT)[0], "blocker not ready")
        self.assertEqual(owner.stdout.read(1), b"!")
        older = self.launch("print('older')", expire)
        self.stop_waiter(older)
        self.stopped(older)
        _, log = owner.communicate(input=b".", timeout=TIMEOUT)
        self.assertEqual(owner.returncode, 0, log)
        self.pool(0, 1, 0)

        # Contend for the same opening. Just one grant can survive and
        # nobody may execute either the stopped command or their own.
        contenders = []
        for _ in range(3):
            proc = subprocess.Popen([*self.cli, "run", "--need", NEED, "--",
                                     *PYTHON, "-c", "print('newcomer')"],
                                    cwd=self.base, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.addCleanup(rescue, proc)
            contenders.append(proc)
        for proc in contenders:
            output, log = proc.communicate(timeout=TIMEOUT)
            self.assertEqual(proc.returncode, 75, log)
            self.assertEqual(output, b"")
        self.pool(1, 0, 1)
        self.stopped(older)
        self.assertFalse(select.select([older.stdout], [], [], 0)[0], "early execution")
        return older

    def test_pickup_once(self):
        older = self.handoff()
        older.send_signal(signal.SIGCONT)
        output, log = older.communicate(timeout=TIMEOUT)
        self.assertEqual(older.returncode, 0, log)
        self.assertEqual(output, b"older\n")
        starts = [e for e in map(json.loads, log.splitlines()) if e["event"] == "start"]
        self.assertEqual(len(starts), 1, log)
        self.assertGreaterEqual(starts[0]["wait_ms"], 0)
        self.pool(0, 0, 0)

    def test_retained_growth_before_pickup(self):
        older = self.handoff()
        # The grant already reserves the full 1024 bytes. Change the tree
        # before pickup without letting another contender refresh the pool.
        marker = self.retained / "seed"
        with marker.open("xb") as dest:
            dest.write(b"x")
        older.send_signal(signal.SIGCONT)
        output, log = older.communicate(timeout=TIMEOUT)
        self.assertEqual(older.returncode, 75, log)
        self.assertEqual(output, b"")
        events = list(map(json.loads, log.splitlines()))
        self.assertFalse(any(e["event"] == "start" for e in events), log)
        self.assertTrue(any(e["event"] == "blocked" and "capacity-changed" in e["reasons"]
                            for e in events), log)
        status = self.pool(0, 0, 0)
        self.assertEqual(status["used"], [0, 0, 0, 0, 0, 1])
        self.assertEqual(status["scratch"]["retained_bytes"], 1)
        self.assertEqual(marker.read_bytes(), b"x")

    def test_deadline_during_pickup(self):
        older = self.handoff(expire=True)
        older.send_signal(signal.SIGCONT)
        output, log = older.communicate(timeout=TIMEOUT)
        self.assertEqual(older.returncode, 75, log)
        self.assertEqual(output, b"")
        self.pool(0, 0, 0)

    def test_abandoned_grant(self):
        older = self.handoff()
        older.kill()
        output, log = older.communicate(timeout=TIMEOUT)
        self.assertEqual(older.returncode, -signal.SIGKILL, log)
        self.assertEqual(output, b"")
        # No intervening status call gets to reclaim the grant for us.
        output = self.call("run", "--need", NEED, "--", *PYTHON, "-c", "print('next')")
        self.assertEqual(output, b"next\n")
        self.pool(0, 0, 0)


if __name__ == "__main__":
    unittest.main()
