"""Exercise real Blood decisions with a controlled admission clock."""
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import crew
sys.path.pop(0)


@unittest.skipUnless(os.getenv("CREW_NATIVE") or os.getenv("CREW_POLICY"),
                     "requires a Crew policy")
class CrewWaits(unittest.TestCase):
    def setUp(self):
        native = os.getenv("CREW_NATIVE")
        self.module = Path(native) if native else Path(os.environ["CREW_POLICY"]).read_bytes()
        self.config = dict(fair_ms=10, reserve=crew.ZERO)
        self.limit = [1000, 0, 0, 0, 0, 1024]
        self.reuse = crew.WaitResult()
        self.state = crew.Snapshot()
        self.state.used[5] = 1
        self.state.waiting["a"] = dict(ticket="a", since=1_999_999, background=0,
                                       need=self.limit, output=None)

    def check(self, ms, calls, winner=None):
        with patch.object(crew.time, "monotonic_ns", return_value=ms * 1_000_000), \
                patch.object(crew, "invoke", wraps=crew.invoke) as invoked:
            row = crew.choose(self.module, self.config, self.limit, self.state, self.reuse)
            self.assertEqual(invoked.call_count, calls)
            self.assertEqual(row["ticket"] if row else None, winner)

    def test_wait_expires_on_each_promotion_even_in_foreground(self):
        self.state.waiting["b"] = dict(self.state.waiting["a"], ticket="b",
                                       background=1, since=3_000_000)
        self.check(5, 1)
        self.check(10, 0)
        self.check(11, 1)  # Blood sees submission at 1 ms, not 2.
        self.check(12, 0)
        self.check(13, 1)
        self.check(14, 0)
        self.check(13, 1)  # Defensive clock regression.

    def test_replacement_and_fixed_usage_change_invalidate_wait(self):
        self.check(20, 1)
        self.check(21, 0)
        old = self.state.waiting.pop("a")
        self.state.waiting["c"] = dict(old, ticket="c")
        self.check(22, 1)
        self.check(23, 0)
        self.state.used[5] = 0
        self.check(24, 1, "c")
        self.check(25, 1, "c")  # No reuse of a positive answer.

    def test_resource_and_output_changes(self):
        self.state.used[5] = 0
        self.state.waiting["a"]["need"] = [1000, 0, 0, 0, 0, 100]
        with patch.object(crew, "valid_output", return_value=False):
            self.check(20, 1)
            self.check(21, 0)
        self.check(22, 1, "a")
        self.limit[5] = 99
        self.check(23, 1)
        self.check(24, 0)
        self.limit[5] = 100
        self.check(25, 1, "a")

    def test_uncertain_scan_discards_previous_answer(self):
        self.check(20, 1)
        self.check(21, 0)
        self.state.meter["incomplete"].append("retained")
        self.assertIsNone(crew.dispatch(None, self.config, self.module,
                                        self.state, "a", self.reuse))
        self.state.meter["incomplete"].clear()
        self.check(22, 1)


if __name__ == "__main__":
    unittest.main()
