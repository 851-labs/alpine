"""Fast contract tests. No compiler, display or installed SDK required."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from feature_new import create
from feature_plan import Conflict, Plan
from features import compare


class Features(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root / "contract.json").write_text(json.dumps(
            dict(version=1, inputs=["hit"], sums=["score"])))

    def plan(self):
        return Plan(self.root, "demo")

    def add(self, name):
        create(self.plan(), name, "team", "hit", "score")

    def test_simultaneous_creation(self):
        with ThreadPoolExecutor(max_workers=2) as pool:
            list(pool.map(self.add, ["zulu", "alpha"]))
        plan = self.plan()
        self.assertEqual(list(plan.rules), ["alpha", "zulu"])
        with self.assertRaisesRegex(Conflict, "already claimed"):
            self.add("alpha")
        self.assertEqual(self.plan().header(), plan.header())

    def test_reject_broken_contracts(self):
        self.add("alpha")
        path = self.root / "alpha/feature.json"
        original = json.loads(path.read_text())
        rule = original["outputs"]["alpha"]
        for edit, error in [
            ({"sum": "missing"}, "unknown sum"),
            ({"initial": True}, "must be i32"),
            ({"initial": 2**31}, "must be i32"),
            ({"reads": ["alpha", "alpha"]}, "duplicate names"),
            ({"reads": ["score"]}, "without a provider"),
            ({"export": "a.b"}, "invalid identifier"),
            ({"typo": 1}, "unknown")
        ]:
            with self.subTest(edit=edit), self.assertRaisesRegex(Conflict, error):
                original["outputs"]["alpha"] = {**rule, **edit}
                path.write_text(json.dumps(original))
                self.plan()
        path.write_text('{"owner":"a","owner":"b"}')
        with self.assertRaisesRegex(Conflict, "duplicate key"):
            self.plan()

    def test_undeclared_export(self):
        self.add("alpha")
        header = self.root / "demo_alpha_rt.h"
        header.write_text("extern int32_t demo_alpha(int32_t alpha, int32_t hit);\n"
                          "extern int32_t surprise(void);\n/* Embedding runtime: */")
        with self.assertRaisesRegex(Conflict, "undeclared Blood exports.*surprise"):
            self.plan().check_abi("alpha", header)

    def test_first_nondeterministic_tick(self):
        a = [{"tick": i, "hit": i, "score": 0} for i in range(4)]
        b = [{**row, "hit": 0} for row in a]
        with self.assertRaisesRegex(Conflict, "nondeterminism at tick 1 hit"):
            compare(self.plan(), a, b)


if __name__ == "__main__":
    unittest.main()
