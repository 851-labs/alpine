"""Compare the native Crew CLI with the one-shot Wasm policy bridge."""
import os
import json
import shutil
import sys
import tempfile
from pathlib import Path
import subprocess
import unittest


BRIDGE = Path(__file__).resolve().parents[1] / "tools" / "crew-policy.mjs"
MAX_I64 = (1 << 63) - 1


@unittest.skipUnless(os.environ.get("CREW_NATIVE") and os.environ.get("CREW_POLICY"),
                     "set CREW_NATIVE and CREW_POLICY to the two built artifacts")
class CrewNativeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.native = str(Path(os.environ["CREW_NATIVE"]).absolute())
        cls.policy = Path(os.environ["CREW_POLICY"]).read_bytes()

    def compare(self, values, expected):
        args = list(map(str, values))
        wasm = subprocess.run(["node", str(BRIDGE), *args], input=self.policy,
                              capture_output=True, timeout=10)
        self.assertEqual(wasm.returncode, 0, wasm.stderr)
        self.assertEqual(wasm.stdout.strip(), str(expected).encode("ascii"))
        native = subprocess.run([self.native, *args], stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=10)
        if expected == -1:
            self.assertEqual(native.returncode, 64, native.stderr)
        else:
            self.assertEqual(native.returncode, 0, native.stderr)
            self.assertEqual(native.stdout.strip(), wasm.stdout.strip())

    def test_exact_fit_and_each_shortage(self):
        # Limits, reserves, usage, requests, each in resource order.
        fit = [10] * 6 + [2] * 6 + [5] * 6 + [3] * 6
        self.compare(fit, 0)
        for column in range(6):
            with self.subTest(column=column):
                values = fit.copy()
                values[18 + column] += 1
                self.compare(values, 1 << column)

    def test_simultaneous_shortages(self):
        # CPU reserve alone, GPU usage after reserve, and scratch request.
        self.compare([10] * 6 + [11, 2, 2, 2, 2, 2] +
                     [0, 5, 9, 5, 5, 5] + [0, 3, 0, 3, 3, 4], 37)
        self.compare([MAX_I64] * 24, 63)

    def test_integer_precision(self):
        # Rounding the request to binary64 would lose the RAM shortage.
        boundary = 1 << 53
        self.compare([boundary] * 6 + [0] * 12 +
                     [0, boundary + 1, 0, 0, 0, 0], 2)
        fit = [MAX_I64] * 6 + [MAX_I64 - 2] * 6 + [1] * 12
        self.compare(fit, 0)
        fit[-1] = 2
        self.compare(fit, 32)

    def test_invalid_vectors(self):
        for length in (23, 25):
            with self.subTest(length=length):
                self.compare([0] * length, -1)
        for index in (0, 7, 14, 23):
            with self.subTest(index=index):
                values = [1] * 24  # Invalid input overrides earlier shortages.
                values[index] = -1
                self.compare(values, -1)

    def test_native_pool_uses_pinned_file_without_node(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as tmp:
            private = Path(tmp).resolve()
            policy = private / "admit"
            shutil.copyfile(self.native, policy)
            policy.chmod(0o700)
            root = private / "pool"
            env = dict(os.environ, PATH=str(private))

            def call(*args):
                return subprocess.run([sys.executable, "-B", str(BRIDGE.with_name("crew.py")),
                                       "--root", str(root), *args], env=env,
                                      timeout=10, capture_output=True, check=True, text=True)

            call("init", "--native-policy", str(policy), "--limit", "10,10,1,10,10,10")
            config = json.loads(call("status").stdout)
            pinned = root / "objects" / config["policy"]
            self.assertTrue(config["native"])
            self.assertFalse(policy.samefile(pinned))
            self.assertEqual(pinned.stat().st_mode & 0o777, 0o500)
            policy.rename(private / "offline")
            result = call("run", "--need", "1,1,0,0,0,1", "--",
                          sys.executable, "-B", "-c", "print('admitted')")
            self.assertEqual(result.stdout.strip(), "admitted")

    def test_decimal_validation(self):
        # Refuse overflow before writing to a fixed-width Wasm word.
        for token in ("1x", str(MAX_I64 + 1), str(1 << 64)):
            with self.subTest(token=token):
                result = subprocess.run([self.native, *(["0"] * 23), token],
                                        stdin=subprocess.DEVNULL,
                                        capture_output=True, timeout=10)
                self.assertEqual(result.returncode, 64, result.stderr)
                wasm = subprocess.run(["node", str(BRIDGE), *(["0"] * 23), token],
                                      input=self.policy, capture_output=True, timeout=10)
                self.assertNotEqual(wasm.returncode, 0)
                self.assertEqual(wasm.stdout, b"")


if __name__ == "__main__":
    unittest.main()
