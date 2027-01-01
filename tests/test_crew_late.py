"""Exercise late policy results with real fair launchers and private pipes."""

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
FULL = "1000,0,0,0,0,1024"
TIMEOUT = 8
HOLD = """
import os, select
os.write(1, b"H")
if not select.select([0], [], [], 20)[0] or os.read(0, 1) != b".":
    raise SystemExit(90)
"""

# The launcher owns both policy calls. Keep the real result on its stack
# until the parent changes a condition. Never change the policy or clock.
SHIM = """
import os, select, sys
sys.path.insert(0, sys.argv.pop(1))
phase = sys.argv.pop(1)
import crew

def barrier(tag):
    os.write(1, tag)
    if not select.select([0], [], [], 15)[0] or os.read(0, 1) != b".":
        raise SystemExit(91)

emit, invoke, cancel, claim = crew.emit, crew.invoke, crew.cancel, crew.claim
parked = paused = False

def on_event(event, **fields):
    global parked
    emit(event, **fields)
    if phase == "pickup" and event == "blocked" and not parked:
        parked = True
        barrier(b"B")

def on_policy(module, args):
    global paused
    result = invoke(module, args)
    chosen = args[0] == "--choose-ranges" and result > 0
    granted = len(args) == 24 and all(x.isdecimal() for x in args) and result == 0
    if not paused and (chosen if phase == "select" else parked and granted):
        paused = True
        barrier(b"P")
    return result

def on_cancel(signum, frame):
    cancel(signum, frame)
    os.write(1, b"C")

def on_claim(*args, **kwargs):
    if phase == "lease":
        allocation = claim(*args, **kwargs)
        barrier(b"L")
        return allocation
    os.write(1, b"!")
    return claim(*args, **kwargs)

if phase == "lease":
    acquire = crew.acquire

    def before_spawn(*args, **kwargs):
        allocation = acquire(*args, **kwargs)
        if allocation:
            barrier(b"A")
        return allocation

    crew.acquire = before_spawn

crew.emit, crew.invoke = on_event, on_policy
crew.cancel, crew.claim = on_cancel, on_claim
sys.exit(crew.main())
"""


WARM = (os.getenv("CREW_TEST_WARM") == "1" and bool(os.getenv("CREW_POLICY"))
        and not os.getenv("CREW_NATIVE"))
RUN = ("run", "--warm-wasm") if WARM else ("run",)


def check_orphan(root):
    """Run only in a dedicated subprocess so adoption cannot affect unittest."""
    import ctypes
    import signal
    import time

    def children(pid):
        path = Path(f"/proc/{pid}/task/{pid}/children")
        return list(map(int, path.read_text().split()))

    def reap(pid, seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if os.waitpid(pid, os.WNOHANG)[0] == pid:
                return True
            time.sleep(.02)
        return False

    check = unittest.TestCase()
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(36, 1, 0, 0, 0):  # PR_SET_CHILD_SUBREAPER
        raise OSError(ctypes.get_errno(), "cannot adopt test bridge")
    # Park outside the gate on the first blocked event, with a live ticket.
    args = [*PYTHON, "-c", SHIM, CLI.parent, "pickup", "--root", root, *RUN,
            "--need", FULL, "--wait", "15", "--", *PYTHON, "-c", "print('unexpected')"]
    proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, bufsize=0)
    try:
        check.assertTrue(select.select([proc.stdout], [], [], 5)[0], "no blocked event")
        check.assertEqual(proc.stdout.read(1), b"B")
        node, = children(proc.pid)
        bridge = Path(f"/proc/{node}")
        check.assertIn((bridge / "exe").resolve(strict=True).name, ("node", "nodejs"))
        ticket, = (root / "queue").glob("*.wait")
        protected = [root.stat(), ticket.stat()]
        for fd in (bridge / "fd").iterdir():
            try:
                info = fd.stat()
            except FileNotFoundError:
                continue  # A transient Node descriptor closed during inspection.
            check.assertFalse(any(os.path.samestat(info, s) for s in protected), str(fd))

        proc.kill()
        check.assertEqual(proc.wait(timeout=2), -signal.SIGKILL)
        check.assertTrue(reap(node, 3), "warm bridge survived launcher death")
        check.assertEqual(children(os.getpid()), [])
        out, err = proc.communicate(timeout=1)
        check.assertEqual(out, b"")
        events = [json.loads(line)["event"] for line in err.splitlines()]
        check.assertIn("queued", events)
        check.assertNotIn("start", events)
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait(timeout=2)
        # Only this private harness's unreaped children can appear here.
        for pid in children(os.getpid()):
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            check.assertTrue(reap(pid, 2), "test bridge cleanup timed out")
        proc.communicate(timeout=1)


def cleanup(proc):
    if proc.poll() is None:
        proc.kill()
    proc.communicate(timeout=TIMEOUT)


@unittest.skipUnless(sys.platform.startswith("linux") and
                     (os.getenv("CREW_NATIVE") or os.getenv("CREW_POLICY")),
                     "requires Linux and a Crew policy")
class CrewLate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-late-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.root = self.base / "pool"
        self.retained = self.base / "retained"
        self.retained.mkdir()
        native = os.getenv("CREW_NATIVE")
        reuse = () if WARM else ("--reuse-waits",)
        self.call("init", "--native-policy" if native else "--policy",
                  native or os.environ["CREW_POLICY"], "--limit", FULL,
                  "--fair-ms", "0", *reuse, "--retained", self.retained)

    def call(self, *args, code=0):
        result = subprocess.run([*PYTHON, CLI, "--root", self.root, *args],
                                cwd=self.base, stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=TIMEOUT)
        self.assertEqual(result.returncode, code, result.stderr)
        return result.stdout

    def launch(self, need=FULL, phase=None, wait=0, worker=False):
        entry = ["-c", SHIM, CLI.parent, phase] if phase else [CLI]
        script = "print('unexpected worker')" if phase and not worker else HOLD
        proc = subprocess.Popen([*PYTHON, *entry, "--root", self.root, *RUN,
                                 "--need", need, "--wait", str(wait), "--",
                                 *PYTHON, "-c", script], cwd=self.base, bufsize=0,
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        self.addCleanup(cleanup, proc)
        return proc

    def expect(self, proc, tag):
        self.assertTrue(select.select([proc.stdout], [], [], TIMEOUT)[0], tag)
        self.assertEqual(proc.stdout.read(1), tag)

    def finish(self, proc, code):
        proc.stdin.write(b".")
        out, err = proc.communicate(timeout=TIMEOUT)
        self.assertEqual(proc.returncode, code, err)
        self.assertEqual(out, b"", (out, err))  # Also catches a claim without a start.
        events = [json.loads(line)["event"] for line in err.splitlines()]
        self.assertEqual(events.count("start"), int(code == 0), err)

    def pool(self, active, waiting, grants, retained=0, charge=1024):
        state = json.loads(self.call("status"))
        self.assertEqual((state["active"], state["waiting"], state["handoffs"]),
                         (active, waiting, grants), state)
        self.assertEqual(state["scratch"]["retained_bytes"], retained)
        self.assertEqual(state["used"], [1000 * active, 0, 0, 0, 0,
                                         charge if active else retained])

    def probe(self):
        out = self.call(*RUN, "--need", FULL, "--", *PYTHON, "-c",
                        "print('duplicate')", code=75)
        self.assertEqual(out, b"")

    def exercise(self, phase, change):
        # The initial blocked notification parks the owner outside policy.
        # A newcomer then awards the opening to that older ticket.
        if phase == "pickup":
            holder = self.launch()
            self.expect(holder, b"H")
        wait = 3 if change == "expiry" else 12
        if phase == "select" and change == "growth":
            wait = 0  # One decision, no retries on the reduced capacity.
        fits = change == "fits"
        target = self.launch(need="1000,0,0,0,0,1023" if fits else FULL,
                             phase=phase, wait=wait, worker=fits)
        if phase == "pickup":
            self.expect(target, b"B")
            self.finish(holder, 0)
            self.probe()
            self.pool(1, 0, 1, charge=1023 if fits else 1024)
            target.stdin.write(b".")

        # No pool operation between P and release. Either locking strategy
        # must reject a successful answer that has become stale.
        self.expect(target, b"P")
        retained = 0
        if change == "cancel":
            target.terminate()
            self.expect(target, b"C")
        elif change == "expiry":
            # The real deadline began before P. The shim has to stay parked.
            with self.assertRaises(subprocess.TimeoutExpired):
                target.wait(timeout=wait + .05)
        else:
            retained = 1
            with (self.retained / "sample").open("xb") as stream:
                stream.write(b"x")
        if fits:
            target.stdin.write(b".")
            self.expect(target, b"!")
            self.expect(target, b"H")
            self.pool(1, 0, 0, retained)
            self.probe()
            self.finish(target, 0)
        else:
            self.finish(target, 143 if change == "cancel" else 75)

        # No intermediate status scan to release a stale ticket. The next
        # exact fit must start once and exclude a second claimant.
        successor = self.launch(need=f"1000,0,0,0,0,{1024 - retained}")
        self.expect(successor, b"H")
        self.pool(1, 0, 0, retained)
        self.probe()
        self.finish(successor, 0)
        self.pool(0, 0, 0, retained)
        if retained:
            self.assertEqual((self.retained / "sample").read_bytes(), b"x")

    @unittest.skipUnless(WARM, "requires CREW_TEST_WARM=1 and Wasm only")
    def test_warm_bridge_exits_when_waiter_dies(self):
        holder = self.launch()
        self.expect(holder, b"H")
        result = subprocess.run([*PYTHON, Path(__file__).resolve(), "--check-orphan", self.root],
                                cwd=self.base, stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=17)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.pool(1, 0, 0)
        self.finish(holder, 0)
        successor = self.launch()
        self.expect(successor, b"H")
        self.pool(1, 0, 0)
        self.finish(successor, 0)
        self.pool(0, 0, 0)

    def test_expire_after_claim_before_spawn(self):
        wait = 2
        target = self.launch(phase="lease", wait=wait)
        self.expect(target, b"L")
        # claim returns inside the gate. Let acquire unlock it while
        # retaining the lease, then hold its result away from execute.
        target.stdin.write(b".")
        self.expect(target, b"A")
        self.pool(1, 0, 0)
        self.probe()
        with self.assertRaises(subprocess.TimeoutExpired):
            target.wait(timeout=wait + .05)
        self.pool(1, 0, 0)
        self.assertFalse(select.select([target.stdout], [], [], 0)[0])
        self.finish(target, 75)
        successor = self.launch()
        self.expect(successor, b"H")
        self.pool(1, 0, 0)
        self.finish(successor, 0)
        self.pool(0, 0, 0)

    def test_cancel_selection(self):
        self.exercise("select", "cancel")

    def test_cancel_pickup(self):
        self.exercise("pickup", "cancel")

    def test_expire_selection(self):
        self.exercise("select", "expiry")

    def test_expire_pickup(self):
        self.exercise("pickup", "expiry")

    def test_growth_during_selection(self):
        self.exercise("select", "growth")

    def test_growth_still_fits_during_selection(self):
        # Positive wait allows a new choice after the stale snapshot.
        self.exercise("select", "fits")

    def test_growth_still_fits_during_pickup(self):
        self.exercise("pickup", "fits")

    def test_growth_during_pickup(self):
        self.exercise("pickup", "growth")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--check-orphan" and WARM:
        check_orphan(Path(sys.argv[2]))
    else:
        unittest.main()
