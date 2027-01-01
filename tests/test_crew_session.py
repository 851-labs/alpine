"""Faults after the warm bridge handshake, using only the Crew CLI boundary."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest


CLI = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
PYTHON = (sys.executable, "-B")
LIMIT = "100,0,0,0,0,4096"
TIMEOUT = 8

# Mirror the CLI error boundary. Check our own direct children *before*
# Python exits, so a zombie or an orphan cannot pass as successful teardown.
SHIM = """
import os, subprocess, sys
from pathlib import Path
sys.path.insert(0, sys.argv.pop(1))
import crew
crew.BRIDGE = Path.cwd() / "fault.mjs"
try:
    sys.exit(crew.main())
except (ValueError, OSError, subprocess.SubprocessError) as error:
    crew.emit("error", reason=str(error))
    sys.exit(64)
finally:
    try:
        child = os.waitpid(-1, os.WNOHANG)
    except ChildProcessError:
        Path("reaped").touch(exist_ok=False)
    else:
        raise AssertionError(("live or unreaped child", child))
"""

# Consume complete messages even when the module spans multiple pipe reads.
# A wrong ID carries a plausible grant. Accepting it would start the worker.
BRIDGE = """
import { readFileSync, writeFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { dirname, join } from 'node:path'
const root = dirname(fileURLToPath(import.meta.url))
const mode = process.env.CREW_TEST_FAULT
if (process.argv[2] !== '--session') process.exit(81)
const watchdog = setTimeout(() => process.exit(82), 12000)
let pending = Buffer.alloc(0), ready = false, prior
process.stdin.on('data', chunk => {
    pending = Buffer.concat([pending, chunk])
    while (pending.length >= 12) {
        const end = 12 + pending.readUInt32LE(8)
        if (pending.length < end) return
        const reply = Buffer.from(pending.subarray(0, 12))
        const payload = pending.subarray(12, end)
        pending = pending.subarray(end)
        if (!ready) {
            if (!payload.equals(readFileSync(process.env.CREW_POLICY))) process.exit(83)
            reply.writeInt32LE(0, 8)
            process.stdout.write(reply)
            ready = true
            continue
        }
        if (!payload.length || payload.length % 8) process.exit(84)
        if (!prior) writeFileSync(join(root, 'requested'), String(process.pid), {flag:'wx'})
        if (mode === 'loss') process.exit(85)
        reply.writeInt32LE(1, 8)
        if (mode === 'stale') {
            if (prior) process.stdout.write(prior)
            else {
                prior = reply
                const wait = Buffer.from(reply)
                wait.writeInt32LE(0, 8)
                process.stdout.write(wait)
            }
        } else if (mode === 'trailing' || mode === 'exit') {
            process.stdout.write(reply)
            process.stdin.once('end', () => {
                clearTimeout(watchdog)
                if (mode === 'exit') process.exit(86)
                writeFileSync(1, Buffer.from([1]))
            })
        } else if (mode === 'wrong') {
            reply[0] ^= 1
            process.stdout.write(reply)
        } else if (mode === 'short') {
            process.stdout.end(reply.subarray(0, 11), () => process.exit(0))
        } else {
            // No reply, even on stdin EOF. The launcher must stop the child.
            process.stdin.pause()
        }
        return
    }
})
"""


@unittest.skipUnless(os.getenv("CREW_POLICY"), "requires CREW_POLICY Wasm")
class CrewSession(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="crew-session-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.policy = Path(os.environ["CREW_POLICY"]).absolute()
        self.root = ["--root", self.base / "pool"]
        self.call("init", "--policy", self.policy, "--limit", LIMIT, "--fair-ms", "0")
        (self.base / "fault.mjs").write_text(BRIDGE)

    def call(self, *args):
        result = subprocess.run([*PYTHON, CLI, *self.root, *args], cwd=self.base,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=TIMEOUT)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result

    def idle(self):
        status = json.loads(self.call("status").stdout)
        self.assertEqual([status[k] for k in ("active", "waiting", "handoffs")], [0]*3)
        self.assertEqual(status["used"], [0]*6)

    def exercise(self, mode, expected):
        marker = self.base / "unexpected"
        requested = self.base / "requested"
        wait = "1.5" if mode == "deadline" else "15"
        run = ["run", "--warm-wasm", "--timing", "--need", LIMIT, "--output", self.base / "out"]
        (self.base / "out").mkdir()
        cmd = [*PYTHON, "-c", SHIM, CLI.parent, *self.root, *run, "--wait", wait,
               "--", *PYTHON, "-c", "from pathlib import Path; import sys; Path(sys.argv[1]).touch()", marker]
        env = dict(os.environ, CREW_POLICY=str(self.policy), CREW_TEST_FAULT=mode)
        with subprocess.Popen(cmd, cwd=self.base, env=env, stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
            try:
                if mode == "term":
                    deadline = time.monotonic() + TIMEOUT
                    while not requested.exists() and proc.poll() is None:
                        if time.monotonic() >= deadline:
                            self.fail("bridge did not receive an admission request")
                        time.sleep(.02)
                    self.assertIsNone(proc.poll())
                    proc.terminate()
                out, err = proc.communicate(timeout=TIMEOUT)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=TIMEOUT)
        self.assertEqual(proc.returncode, expected, (mode, out, err))
        self.assertTrue(requested.exists(), err)
        self.assertTrue((self.base / "reaped").exists(), err)
        self.assertFalse(marker.exists())
        events = [json.loads(line)["event"] for line in err.splitlines()]
        # The failed decision can precede the first out-of-lock queued event.
        self.assertIn("timing", events)
        self.assertFalse(any((self.base / "pool" / "queue").iterdir()))
        self.assertNotIn("start", events)
        self.idle()

        # A fresh real launcher must claim the entire capacity and same output.
        result = self.call(*run, "--wait", "5", "--", *PYTHON, "-c", "print('successor')")
        self.assertEqual(result.stdout.strip(), b"successor")
        events = [json.loads(line) for line in result.stderr.splitlines()]
        timing, = [event for event in events if event["event"] == "timing"]
        self.assertEqual(timing["bridge_starts"], 1)
        for key in ("bridge_starts", "bridge_start_ns", "bridge_stop_ns", "policy_ns"):
            self.assertIs(type(timing[key]), int)
            self.assertGreaterEqual(timing[key], 0)
        self.idle()

    def test_each_call_reads_its_own_snapshot(self):
        sys.path.insert(0, str(CLI.parent))
        try:
            from crew_session import Session
        finally:
            sys.path.pop(0)
        bridge = Session(CLI.with_name("crew-policy.mjs"), lambda: False)
        self.addCleanup(bridge.close)
        bridge.load(self.policy.read_bytes())
        pid = bridge.child.pid

        # Reuse one instance across alternating frame lengths and both ABIs.
        # Row indices and 64-bit charges differ on every iteration.
        limit = [2000, 10, 0, 0, 0, 2**54 + 3]
        zero = [0] * 6
        for i in range(32):
            depth = (256, 2, 81, 7)[i % 4]
            held = [1, 0, 0, 1, 1000, 1, 0, 0, 0, 0, 3]
            conflict = [0, 1, 0, 2, 1000, 1, 0, 0, 0, 0, 2]
            peer = [0, 2, 0, 4, 1000, 1, 0, 0, 0, limit[-1], 4]
            fixed = [*zero[:5], (i // 4) % 2]
            words = [3, 0, *limit, *zero, *fixed, *held,
                     *(conflict * (depth - 2)), *peer]
            choice = bridge(["--choose-ranges", *map(str, words)])
            self.assertEqual(choice, 0 if fixed[-1] else depth)
            fit = [*limit, *zero, *fixed, *limit]
            self.assertEqual(bridge(list(map(str, fit))), 32 if fixed[-1] else 0)
        self.assertEqual(bridge.child.pid, pid)
        self.assertIsNone(bridge.child.poll())

    def test_child_loss(self):
        self.exercise("loss", 64)

    def test_wrong_request_id(self):
        self.exercise("wrong", 64)

    def test_stale_grant_on_retry(self):
        self.exercise("stale", 64)

    def test_trailing_data_after_grant(self):
        self.exercise("trailing", 64)

    def test_abnormal_exit_after_grant(self):
        self.exercise("exit", 64)

    def test_short_reply(self):
        self.exercise("short", 64)

    def test_stalled_deadline(self):
        self.exercise("deadline", 75)

    def test_stalled_cancellation(self):
        self.exercise("term", 143)


if __name__ == "__main__":
    unittest.main()
