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

    def init(self, floor=0):
        self.crew("init", "--native-policy" if self.native else "--policy",
                  self.policy, "--limit", NEED, "--min-free", str(floor))

    def worker(self, script, *args, options=(), code=0):
        return self.crew("run", "--need", NEED, *options, "--", sys.executable,
                         "-B", "-c", textwrap.dedent(script), *args, code=code)

    def events(self, result):
        return [json.loads(line) for line in result.stderr.splitlines()]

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
        """)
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
        """)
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
        with patch.object(crew, "mount_id", lambda p: 2 if Path(p) == child else 1):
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
        """, moved)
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
