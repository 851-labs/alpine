"""Black-box output leases. Workers hold their turn until released by pipe."""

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
TIMEOUT = 10
WORKER = """
import os, select, sys
from pathlib import Path

out = Path(os.environ["ALPINE_OUTPUT"])
if not out.is_absolute() or out != Path(sys.argv[1]):
    sys.exit(90)
with (out / sys.argv[2]).open("x") as f:
    f.write("started")
print("ready", flush=True)
if not select.select([0], [], [], 30)[0] or os.read(0, 1) != b"R":
    sys.exit(91)
print("released", flush=True)
"""


@unittest.skipUnless(os.getenv("CREW_NATIVE") or os.getenv("CREW_POLICY"),
                     "requires CREW_NATIVE or CREW_POLICY")
class CrewWriters(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-writers-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.cli = [*PYTHON, CLI, "--root", self.base / "pool"]
        self.parent = self.base / "prints"
        self.out = self.parent / "blue"
        self.child = self.out / "proof"
        self.sibling = self.parent / "bluebell"
        self.child.mkdir(parents=True)
        self.sibling.mkdir()

    def call(self, *args, code=0):
        result = subprocess.run([*self.cli, *args], cwd=self.base, capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=TIMEOUT)
        self.assertEqual(result.returncode, code, result.stderr)
        return result.stdout

    def init(self, fair=True):
        native = os.getenv("CREW_NATIVE")
        policy = Path(native or os.environ["CREW_POLICY"]).absolute()
        self.call("init", "--native-policy" if native else "--policy", policy,
                  "--limit", "2000,0,0,0,0,8192", *(["--fair-ms", "0"] if fair else []))

    def counts(self, active, waiting):
        status = json.loads(self.call("status"))
        self.assertEqual((status["active"], status["waiting"]), (active, waiting), status)

    @staticmethod
    def command(folder, label, wait, cpu=100):
        return ["run", "--need", f"{cpu},0,0,0,0,512", "--output", folder,
                "--wait", str(wait), "--", *PYTHON, "-c", WORKER, folder, label]

    def blocked(self, folder, label):
        self.call(*self.command(folder, label, 0), code=75)
        self.assertFalse((folder / label).exists())

    @staticmethod
    def close(proc):
        if proc.stdout.closed:
            return
        try:
            proc.communicate(timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.communicate(timeout=TIMEOUT)
            raise

    def start(self, folder, label, queued=False, *, cpu=100):
        proc = subprocess.Popen([*self.cli, *self.command(folder, label, 15, cpu)],
                                cwd=self.base, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, bufsize=0)
        self.addCleanup(self.close, proc)
        if queued:
            deadline = time.monotonic() + TIMEOUT
            while True:
                remaining = max(0, deadline - time.monotonic())
                self.assertTrue(select.select([proc.stderr], [], [], remaining)[0], label)
                line = proc.stderr.readline()
                self.assertTrue(line, label)
                event = json.loads(line)
                self.assertNotEqual(event["event"], "start", label)
                if event["event"] == "queued":
                    self.assertIsInstance(event["ticket"], str)
                    self.assertTrue(event["ticket"])
                    break
        else:
            self.ready(proc)
        return proc

    def ready(self, proc, rival=None):
        streams = [proc.stdout] if rival is None else [proc.stdout, rival.stdout]
        readable = select.select(streams, [], [], TIMEOUT)[0]
        self.assertEqual(readable, [proc.stdout], "wrong writer admitted or timed out")
        self.assertEqual(proc.stdout.readline(), b"ready\n")

    def release(self, proc, code=0):
        out, err = proc.communicate(b"R", timeout=TIMEOUT)
        self.assertEqual(proc.returncode, code, err)
        self.assertEqual(out, b"released\n", err)

    def test_classic_overlap_in_both_directions(self):
        self.init(fair=False)
        owner = self.start(self.out, "owner")
        for folder in (self.out, self.parent, self.child):
            self.blocked(folder, "collision")
        self.release(self.start(self.sibling, "peer"))
        self.assertEqual((self.sibling / "peer").read_text(), "started")
        self.release(owner)

    def test_oldest_eligible_writer_wins_after_sibling_backfill(self):
        self.init()
        owner = self.start(self.out, "owner")
        older = self.start(self.out, "older", queued=True)
        younger = self.start(self.child, "younger", queued=True)
        self.release(self.start(self.sibling, "peer"))
        self.assertEqual((self.sibling / "peer").read_text(), "started")
        self.counts(1, 2)
        self.release(owner)
        self.ready(older, younger)
        self.counts(1, 1)
        self.assertFalse((self.child / "younger").exists())
        self.release(older)
        self.ready(younger)
        self.release(younger)
        self.counts(0, 0)

    def test_cpu_drain_protects_parent_but_allows_sibling(self):
        self.init()
        anchor = self.base / "anchor"
        anchor.mkdir()
        live = self.start(anchor, "live", cpu=1100)
        older = self.start(self.out, "older", queued=True, cpu=1500)
        # Both fit the spare 500. Only the sibling leaves the older output free.
        child = self.start(self.child, "child", queued=True, cpu=100)
        peer = self.start(self.sibling, "peer", cpu=100)
        self.counts(2, 2)
        self.assertFalse((self.child / "child").exists())
        self.release(live)
        self.ready(older, child)
        self.counts(2, 1)
        self.release(older)
        self.ready(child)
        self.release(child)
        self.release(peer)
        self.counts(0, 0)

    def test_worker_keeps_output_after_launcher_dies(self):
        self.init()
        owner = self.start(self.out, "owner")
        owner.kill()
        self.assertEqual(owner.wait(timeout=TIMEOUT), -signal.SIGKILL)
        self.counts(1, 0)
        self.blocked(self.parent, "blocked")
        # The worker still owns the other ends of the launcher's pipes.
        self.release(owner, -signal.SIGKILL)
        self.release(self.start(self.parent, "successor"))
        self.counts(0, 0)

    def test_abandoned_ticket_does_not_hold_place(self):
        self.init()
        owner = self.start(self.out, "owner")
        abandoned = self.start(self.out, "abandoned", queued=True)
        self.counts(1, 1)
        abandoned.kill()
        self.assertEqual(abandoned.wait(timeout=TIMEOUT), -signal.SIGKILL)
        self.counts(1, 0)
        successor = self.start(self.out, "successor", queued=True)
        self.release(owner)
        self.ready(successor)
        self.release(successor)
        self.assertFalse((self.out / "abandoned").exists())
        self.counts(0, 0)


if __name__ == "__main__":
    unittest.main()
