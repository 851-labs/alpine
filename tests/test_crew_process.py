"""Black-box process tests. Set CREW_POLICY to the absolute policy WASM path."""

from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import threading
import time
import unittest


CLI = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
PYTHON = (sys.executable, "-B")
LIMIT = (2000, 400, 2, 600, 1000, 2000)
ZERO = (0,) * 6
NAMES = ("cpu", "ram", "gpu", "vram", "shared", "scratch")
TIMEOUT = 12

# The worker reports readiness itself. Its inherited stdin is the release gate.
# EOF also releases it if an assertion fails or the test process disappears.
WORKER = """
import json, os, sys
print(json.dumps([os.getpid(), os.getcwd(), os.environ['ALPINE_SCRATCH']]), flush=True)
command = sys.stdin.buffer.read(1)
if command == b'?':
    print('alive', flush=True)
    command = sys.stdin.buffer.read(1)
if command == b'!':
    os._exit(23)
if command == b'.':
    print('released', flush=True)
"""


def csv(values):
    return ",".join(map(str, values))


def events(stderr):
    return [json.loads(line) for line in stderr.splitlines() if line.strip()]


class Holder:
    """Read a readiness line and EOF independently of the launcher's lifetime."""

    def __init__(self, argv, options):
        self.proc = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, **options)
        self.lines = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        for line in self.proc.stdout:
            self.lines.put(line.rstrip("\r\n"))
        self.lines.put(None)

    def receive(self):
        try:
            return self.lines.get(timeout=TIMEOUT)
        except queue.Empty:
            raise AssertionError("worker did not send readiness, release or EOF") from None

    def send(self, command):
        self.proc.stdin.write(command)
        self.proc.stdin.flush()

    def close(self):
        # Never signal an orphan by a recorded PID. Closing our pipe unblocks it.
        try:
            self.proc.stdin.close()
        except BrokenPipeError:
            pass
        try:
            self.proc.wait(timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=TIMEOUT)
        self.reader.join(timeout=TIMEOUT)
        self.proc.stderr.close()
        if self.reader.is_alive():
            raise AssertionError("worker still holds stdout after cleanup")
        self.proc.stdout.close()


@unittest.skipUnless(os.environ.get("CREW_POLICY"), "requires CREW_POLICY")
class CrewProcessTests(unittest.TestCase):
    def setUp(self):
        self.native = os.environ.get("CREW_NATIVE")
        self.policy = Path(self.native or os.environ["CREW_POLICY"])
        self.assertTrue(self.policy.is_absolute() and self.policy.is_file(), self.policy)
        # Use the caller's job directory even when tempfile has cached another path.
        tmp = tempfile.TemporaryDirectory(prefix="crew-process-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.root = self.base / "root"
        env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
        for key in ("TMPDIR", "TMP", "TEMP"):
            env[key] = str(self.base)
        self.options = dict(cwd=self.base, env=env, text=True)
        self.prefix = [*PYTHON, str(CLI), "--root", str(self.root)]

    def call(self, *args, code=0):
        result = subprocess.run([*self.prefix, *args], stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=TIMEOUT, **self.options)
        self.assertEqual(result.returncode, code, (args, result.stdout, result.stderr))
        return result

    def init(self, reserve=None):
        args = ["init", "--native-policy" if self.native else "--policy",
                str(self.policy), "--limit", csv(LIMIT)]
        if reserve is not None:
            args.extend(["--reserve", csv(reserve)])
        self.call(*args)
        self.status(0, ZERO)

    def status(self, active, used):
        state = json.loads(self.call("status").stdout)
        self.assertEqual((state["active"], state["used"]), (active, list(used)), state)

    def run_args(self, need, program, wait=None):
        args = ["run", "--need", csv(need)]
        if wait is not None:
            args.extend(["--wait", str(wait)])
        return [*args, "--", *PYTHON, "-c", program]

    def blocked(self, need, reasons, wait=None):
        result = self.call(*self.run_args(need, "print('unexpected child')", wait), code=75)
        self.assertEqual(result.stdout, "")
        log = events(result.stderr)
        self.assertTrue(log, "expected a blocked event")
        for event in log:
            self.assertEqual(event["event"], "blocked", log)
            self.assertCountEqual(event["reasons"], reasons)

    def admitted(self, need=LIMIT, wait=None, code=0):
        program = f"print('admitted'); raise SystemExit({code})"
        result = self.call(*self.run_args(need, program, wait), code=code)
        self.assertEqual(result.stdout, "admitted\n")
        lifecycle = [e["event"] for e in events(result.stderr) if e["event"] != "blocked"]
        self.assertEqual(lifecycle, ["start", "finish"])
        self.status(0, ZERO)

    def hold(self, need=LIMIT):
        holder = Holder(self.prefix + self.run_args(need, WORKER), self.options)
        self.addCleanup(holder.close)
        ready = holder.receive()
        if ready is None:
            holder.proc.wait(timeout=TIMEOUT)
            self.fail("worker never started: " + holder.proc.stderr.read())
        pid, cwd, scratch = json.loads(ready)
        self.assertNotEqual(pid, holder.proc.pid)
        directory = Path(scratch)
        self.assertTrue(directory.is_absolute())
        self.assertEqual(directory.resolve(strict=True), Path(cwd))
        self.assertIn(self.root.resolve(strict=True), directory.resolve().parents)
        self.assertFalse(directory.is_symlink())
        if os.name == "posix":
            self.assertEqual(directory.stat().st_mode & 0o077, 0, directory)
        holder.directory = directory
        return holder

    def release(self, holder):
        holder.send(".")
        self.assertEqual(holder.receive(), "released")
        self.assertIsNone(holder.receive())
        code = holder.proc.wait(timeout=TIMEOUT)
        stderr = holder.proc.stderr.read()
        self.assertEqual(code, 0, stderr)
        return stderr

    def test_simultaneous_requests_grant_exactly_once(self):
        self.init()
        gate = threading.Barrier(2, timeout=TIMEOUT)
        argv = self.prefix + self.run_args(LIMIT, WORKER)

        def contend():
            gate.wait()
            return Holder(argv, self.options)

        with ThreadPoolExecutor(max_workers=2) as pool:
            launches = [pool.submit(contend) for _ in range(2)]
        for launch in launches:
            if launch.exception() is None:
                self.addCleanup(launch.result().close)

        # Each pipe yields either a worker readiness line or EOF. Keep both
        # release gates closed until the losing launcher has actually exited.
        contenders = [launch.result() for launch in launches]
        replies = [holder.receive() for holder in contenders]
        self.assertEqual(replies.count(None), 1, replies)
        lost = replies.index(None)
        loser, winner = contenders[lost], contenders[1-lost]
        self.assertEqual(loser.proc.wait(timeout=TIMEOUT), 75)
        rejected = events(loser.proc.stderr.read())
        self.assertTrue(rejected)
        for event in rejected:
            self.assertEqual(event["event"], "blocked", rejected)
            self.assertCountEqual(event["reasons"], NAMES)

        self.assertIsNone(winner.proc.poll())
        self.status(1, LIMIT)
        finished = events(self.release(winner))
        self.assertEqual([e["event"] for e in finished], ["start", "finish"])
        self.status(0, ZERO)

    def test_each_dimension_blocks_and_releases(self):
        self.init()
        holder = self.hold()
        self.status(1, LIMIT)
        for i, name in enumerate(NAMES):
            with self.subTest(resource=name):
                probe = list(ZERO)
                probe[i] = 1
                self.blocked(probe, [name])
        self.blocked(LIMIT, NAMES)
        self.status(1, LIMIT)
        self.release(holder)
        self.status(0, ZERO)
        self.admitted(code=17)  # Nonzero child status must also release all six.

    def test_reserved_headroom_and_exact_boundary(self):
        reserve = (100, 10, 1, 20, 30, 40)
        self.init(reserve)
        available = tuple(a-b for a, b in zip(LIMIT, reserve))
        self.blocked(tuple(x+1 for x in available), NAMES)
        self.status(0, ZERO)
        self.admitted(available)

    def test_joint_accounting_and_private_scratch(self):
        self.init()
        half = tuple(n//2 for n in LIMIT)
        first = self.hold(half)
        second = self.hold(half)
        self.assertFalse(first.directory.samefile(second.directory))
        self.status(2, LIMIT)
        self.blocked(half, NAMES)
        self.release(first)
        self.status(1, half)
        self.assertTrue(second.directory.is_dir())
        self.release(second)
        self.status(0, ZERO)

    def test_waiter_is_admitted_after_release(self):
        self.init()
        holder = self.hold()
        args = self.run_args(LIMIT, "print('next')", wait=6)
        with subprocess.Popen(self.prefix + args, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, **self.options) as waiter:
            with ThreadPoolExecutor(max_workers=1) as pool:
                line = pool.submit(waiter.stderr.readline).result(timeout=TIMEOUT)
            self.assertEqual(json.loads(line)["event"], "blocked")
            self.status(1, LIMIT)
            self.release(holder)
            out, err = waiter.communicate(timeout=TIMEOUT)
            self.assertEqual(waiter.returncode, 0, err)
            self.assertEqual(out, "next\n")
            self.assertEqual([e["event"] for e in events(err)], ["start", "finish"])
        self.status(0, ZERO)

    def test_wait_timeout_cannot_take_capacity(self):
        self.init()
        holder = self.hold()
        start = time.monotonic()
        self.blocked(LIMIT, NAMES, wait=1)
        self.assertGreaterEqual(time.monotonic()-start, 0.9)
        self.status(1, LIMIT)
        self.release(holder)
        self.admitted(wait=2)

    @unittest.skipUnless(os.name == "posix", "requires process signals")
    def test_dead_launcher_live_worker_then_stale_recovery(self):
        self.init()
        holder = self.hold()
        holder.proc.kill()
        self.assertLess(holder.proc.wait(timeout=TIMEOUT), 0)
        # Do not communicate() here. That would close the worker's input gate.
        holder.send("?")
        self.assertEqual(holder.receive(), "alive")
        self.status(1, LIMIT)
        self.blocked(LIMIT, NAMES)
        self.assertTrue(holder.directory.is_dir())
        holder.send("!")
        self.assertIsNone(holder.receive())
        # Admission itself must reclaim the abandoned lease without a status sweep.
        self.admitted(wait=3)

    @unittest.skipUnless(os.name == "posix", "requires process signals")
    def test_cancel_launcher_stops_worker_before_release(self):
        self.init()
        holder = self.hold()
        self.status(1, LIMIT)
        holder.proc.terminate()
        holder.proc.wait(timeout=TIMEOUT)
        # Keep stdin open. A detached, uncancelled worker would still own stdout.
        self.assertIsNone(holder.receive())
        self.status(0, ZERO)
        self.admitted()

    @unittest.skipUnless(os.name == "posix", "requires process groups")
    def test_cancel_escalates_after_group_leader_exits(self):
        self.init()
        # The grandchild inherits stdout but no lease fd. Keep stdin open so
        # only group escalation closes stdout early. Cleanup EOF or the safety
        # deadline emits a failure marker before the grandchild exits.
        grandchild = """
import select, signal, sys
signal.signal(signal.SIGTERM, signal.SIG_IGN)
print('ignoring TERM', flush=True)
select.select([sys.stdin], [], [], 8)
print('survived cancellation', flush=True)
"""
        leader = """
import signal, subprocess, sys
signal.signal(signal.SIGTERM, signal.SIG_DFL)
subprocess.run([sys.executable, '-B', '-c', sys.argv[1]], close_fds=True, check=True)
"""
        argv = self.prefix + self.run_args(LIMIT, leader) + [grandchild]
        holder = Holder(argv, self.options)
        self.addCleanup(holder.close)
        self.assertEqual(holder.receive(), "ignoring TERM")
        self.status(1, LIMIT)
        holder.proc.terminate()
        holder.proc.wait(timeout=TIMEOUT)
        holder.reader.join(timeout=2)
        self.assertFalse(holder.reader.is_alive(), "grandchild still holds stdout after cancellation")
        self.assertIsNone(holder.receive(), "grandchild reached its safety deadline")
        self.status(0, ZERO)
        self.admitted()

    def test_invalid_needs_never_start(self):
        self.init()
        for need in (ZERO, LIMIT[:-1], (*LIMIT, 1), (-1, *LIMIT[1:]), ("bad", *LIMIT[1:])):
            with self.subTest(need=need):
                result = self.call(*self.run_args(need, "print('unexpected child')"), code=64)
                self.assertEqual(result.stdout, "")
        self.status(0, ZERO)


if __name__ == "__main__":
    unittest.main()
