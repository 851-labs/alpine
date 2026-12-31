"""Exercise the crew CLI with an absolute CREW_POLICY and caller-local TMPDIR."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import textwrap
import unittest


CREW = Path(__file__).resolve().parents[1] / "tools" / "crew.py"
NEED = "1,1,0,0,0,4096"


class CrewStorage(unittest.TestCase):
    def setUp(self):
        self.native = os.environ.get("CREW_NATIVE")
        policy = Path(self.native or os.environ["CREW_POLICY"])
        self.assertTrue(policy.is_absolute(), "CREW_POLICY must be absolute")
        self.policy = policy
        tmp = tempfile.TemporaryDirectory(prefix="crew-storage-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.root = self.base / "pool"

    def crew(self, *args, code=0):
        result = subprocess.run(
            [sys.executable, "-B", CREW, "--root", self.root, *args],
            cwd=self.base, text=True, capture_output=True, timeout=30,
        )
        self.assertEqual(result.returncode, code, result.stderr)
        return result

    def init(self, floor=0, retained=None):
        self.crew("init", "--native-policy" if self.native else "--policy",
                  self.policy, "--limit", NEED, "--min-free", str(floor),
                  *(["--retained", retained] if retained else []))

    def worker(self, script, *args, options=(), code=0, need=NEED):
        return self.crew("run", "--need", need, *options, "--", sys.executable,
                         "-B", "-c", textwrap.dedent(script), *args, code=code)

    def events(self, result):
        return [json.loads(line) for line in result.stderr.splitlines()]

    def test_retained_input_is_remeasured_and_never_owned(self):
        retained = self.base / "kept"
        retained.mkdir()
        original = retained / "review"
        original.write_bytes(b"k" * 700)
        inode = original.stat()
        os.link(original, retained / "alias")
        other = self.base / "elsewhere"
        other.write_bytes(b"s" * 500)
        (retained / "reference").symlink_to(other)
        self.init(retained=retained)
        status = json.loads(self.crew("status").stdout)
        self.assertEqual(status["used"][5], 700)
        self.assertEqual(status["scratch"]["retained_bytes"], 700)
        remaining = "1,1,0,0,0,3396"
        self.worker("pass", need=remaining)
        (retained / "extra").write_bytes(b"x")
        blocked = self.worker("print('unexpected')", need=remaining, code=75)
        self.assertEqual(blocked.stdout, "")
        self.assertIn({"event": "blocked", "reasons": ["scratch"]}, self.events(blocked))
        self.assertEqual(json.loads(self.crew("status").stdout)["used"][5], 701)
        self.assertTrue(os.path.samestat(inode, original.stat()))
        self.assertEqual(original.read_bytes(), b"k" * 700)
        self.assertEqual(other.read_bytes(), b"s" * 500)
        # Losing sight of a retained tree must not buy the worker more capacity.
        moved = self.base / "moved"
        retained.rename(moved)
        self.worker("print('unexpected')", need="1,0,0,0,0,0", code=75)
        self.assertEqual(json.loads(self.crew("status").stdout)["scratch"]["incomplete"],
                         ["retained"])
        self.assertEqual((moved / "review").read_bytes(), b"k" * 700)

    def test_failed_worker_keeps_actual_bytes_and_original_exit_code(self):
        self.init()
        result = self.worker("""
            from pathlib import Path
            Path("inspect").write_bytes(b"details")
            print(Path.cwd())
            raise SystemExit(17)
        """, code=17)
        path = Path(result.stdout.strip()) / "inspect"
        self.assertEqual(json.loads(self.crew("status").stdout)["used"], [0]*5 + [7])
        self.worker("pass", need="1,1,0,0,0,4089")
        self.assertEqual(path.read_bytes(), b"details")

    def test_exit_sample_catches_output_even_after_a_zero_exit(self):
        self.init()
        result = self.worker("""
            from pathlib import Path
            print(Path.cwd(), flush=True)
            Path("a").write_bytes(b"x"*500)
            Path("b").write_bytes(b"y"*309)
        """, need="1,1,0,0,0,600", code=125)
        finish, = [e for e in self.events(result) if e["event"] == "finish"]
        self.assertEqual(finish["result"], 125)
        self.assertEqual(finish["scratch_peak_bytes"], 809)
        self.assertEqual(finish["scratch_final_bytes"], 809)
        self.assertEqual(json.loads(self.crew("status").stdout)["used"][5], 809)
        self.assertEqual((Path(result.stdout.strip()) / "b").read_bytes(), b"y"*309)

    def test_same_job_writers_check_combined_burst_before_creation(self):
        self.init()
        result = self.worker("""
            import os, select, sys
            from pathlib import Path
            from multiprocessing import get_context
            sys.path.insert(0, sys.argv[1])
            from crew import write_scratch

            assert os.environ["ALPINE_SCRATCH_BYTES"] == "600"
            context = get_context("fork")
            pending, ready = os.pipe()
            wait, release = os.pipe()

            def produce(name):
                os.write(ready, b"+")
                assert select.select([wait], [], [], 5)[0] and os.read(wait, 1) == b"!"
                try:
                    write_scratch(name, b"p"*400)
                except BufferError:
                    assert not Path(name).exists()
                    sys.exit(42)

            producers = [context.Process(target=produce, args=(n,)) for n in ("a", "b")]
            for p in producers:
                p.start()
            for _ in producers:
                assert select.select([pending], [], [], 5)[0] and os.read(pending, 1) == b"+"
            os.write(release, b"!!")
            for p in producers:
                p.join(8)
            assert sorted(p.exitcode for p in producers) == [0, 42]
            winner, = [f for f in map(Path, ("a", "b")) if f.exists()]
            assert winner.read_bytes() == b"p"*400
            try:
                write_scratch(winner.name, b"x")
            except FileExistsError:
                assert winner.read_bytes() == b"p"*400
            else:
                raise AssertionError("overwrote existing file")
            for i in range(2):
                temp = write_scratch("brief", b"t"*200)
                try:
                    write_scratch("overflow", b"x")
                except BufferError:
                    assert not Path("overflow").exists()
                else:
                    raise AssertionError("exceeded scratch limit")
                temp.unlink()  # Only our just-created disposable burst.
            print(os.getcwd())
        """, CREW.parent, need="1,1,0,0,0,600")
        self.assertFalse(Path(result.stdout.strip()).exists())
        self.assertEqual(json.loads(self.crew("status").stdout)["used"], [0]*6)

    def test_impossible_floor_blocks_before_launch(self):
        self.init(shutil.disk_usage(self.base).total + 1)
        marker = self.base / "started"
        result = self.worker("""
            import pathlib, sys
            pathlib.Path(sys.argv[1]).touch()
        """, marker, code=75)
        self.assertIn({"event": "blocked", "reasons": ["scratch"]}, self.events(result))
        self.assertFalse(marker.exists())
        status = json.loads(self.crew("status").stdout)
        self.assertEqual((status["active"], status["used"]), (0, [0]*6))

    def test_read_shares_verified_object_and_edit_is_private(self):
        self.init()
        data = b"violet\x00petal"
        source = self.base / "source"
        source.write_bytes(data)
        key = self.crew("put", source).stdout.strip()
        self.assertEqual(key, hashlib.sha256(data).hexdigest())
        obj = self.root / "objects" / key
        info = obj.lstat()
        self.assertTrue(stat.S_ISREG(info.st_mode))
        self.assertFalse(info.st_mode & 0o222)
        self.assertFalse(obj.samefile(source))
        dest = self.base / "edit"
        self.crew("edit", key, dest)
        self.assertTrue(stat.S_ISREG(dest.lstat().st_mode))
        self.assertEqual(dest.stat().st_nlink, 1)
        self.assertFalse(dest.samefile(obj) or dest.samefile(source))
        self.assertEqual(dest.read_bytes(), data)
        dest.write_bytes(b"changed")
        result = self.worker("""
            import hashlib, json, os, stat
            from pathlib import Path
            p = Path(os.environ["ALPINE_ARTIFACT"])
            s = p.lstat()
            print(json.dumps([stat.S_ISREG(s.st_mode), s.st_dev, s.st_ino,
                              hashlib.sha256(p.read_bytes()).hexdigest()]))
        """, options=("--read", key))
        self.assertEqual(json.loads(result.stdout), [True, info.st_dev, info.st_ino, key])
        self.assertEqual(source.read_bytes(), data)
        self.assertEqual(obj.read_bytes(), data)

    def test_links_inside_scratch_leave_both_targets_intact(self):
        self.init()
        folder = self.base / "user"
        folder.mkdir()
        paths = [self.base / "note", folder / "note"]
        for p in paths:
            p.write_text("keep")
        before = [p.stat() for p in paths]
        result = self.worker("""
            from pathlib import Path
            import sys
            Path("one").symlink_to(sys.argv[1])
            Path("tree").symlink_to(sys.argv[2], target_is_directory=True)
            print(Path.cwd())
        """, paths[0], folder)
        scratch = Path(result.stdout.strip())
        self.assertEqual(scratch.parent, self.root)
        self.assertFalse(os.path.lexists(scratch))
        for p, old in zip(paths, before):
            self.assertTrue(os.path.samestat(old, p.lstat()))
            self.assertEqual(p.read_text(), "keep")

    def test_cleanup_depth_limit_preserves_the_whole_tree(self):
        self.init()
        result = self.worker("""
            from pathlib import Path
            root = Path.cwd()
            leaf = root.joinpath(*(["child"] * 34))
            leaf.mkdir(parents=True)
            (root / "keep").write_text("retained")
            print(root)
        """, code=125)
        self.assertIn("retained", [e["event"] for e in self.events(result)])
        self.assertEqual((Path(result.stdout.strip()) / "keep").read_text(), "retained")
        self.worker("raise SystemExit(42)", code=75)

    def test_missing_marker_retains_contents(self):
        self.init()
        result = self.worker("""
            from pathlib import Path
            Path(".crew-owner").rename("displaced")
            Path("work").write_text("keep")
            print(Path.cwd())
        """, code=125)
        self.assertIn("retained", [e["event"] for e in self.events(result)])
        self.assertEqual((Path(result.stdout.strip()) / "work").read_text(), "keep")

    def test_different_mount_on_same_device_fails_closed(self):
        # Inject only the mount identity. No privileges or actual mounts needed.
        from unittest.mock import patch
        sys.path.insert(0, str(CREW.parent))
        try:
            import crew
        finally:
            sys.path.pop(0)
        scratch = self.base / "test"
        child = scratch / "nested"
        child.mkdir(parents=True)
        marker = scratch / ".crew-owner"
        marker.touch()
        protected = child / "work"
        protected.write_text("untouched")

        def mount_id(path):
            info = os.fstat(path) if isinstance(path, int) else path.stat()
            return 2 if os.path.samestat(info, child.stat()) else 1

        with patch.object(crew, "mount_id", mount_id):
            with self.assertRaisesRegex(ValueError, "nested mount"):
                crew.remove_scratch(scratch, crew.identity(scratch), marker.stat().st_ino)
        self.assertEqual(protected.read_text(), "untouched")

    def test_replaced_scratch_is_retained_and_still_charged(self):
        self.init()
        moved = self.base / "original"
        result = self.worker("""
            from pathlib import Path
            import json, sys
            work = Path.cwd()
            work.rename(sys.argv[1])
            work.mkdir()
            (work / "note").write_text("keep")
            print(json.dumps([str(work), work.stat().st_ino]))
        """, moved, code=125)
        name, inode = json.loads(result.stdout)
        replacement = Path(name)
        self.assertEqual(replacement.parent, self.root)
        self.assertIn("retained", [e["event"] for e in self.events(result)])
        status = json.loads(self.crew("status").stdout)
        self.assertEqual(status["active"], 0)
        self.assertEqual(status["used"], [0, 0, 0, 0, 0, 4096])
        self.assertTrue(moved.is_dir())
        self.assertEqual(replacement.lstat().st_ino, inode)
        self.assertEqual((replacement / "note").read_text(), "keep")


if __name__ == "__main__":
    unittest.main()
