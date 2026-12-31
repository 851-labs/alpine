"""Independent, tiny local-store checks. Run from the repository root."""

import hashlib
import os
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

sys.path.insert(0, str(Path(__file__).absolute().parents[1]))
from tools.crew_artifacts import edit, put, read_path


class Artifacts(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="artifact-", dir=os.environ.get("TMPDIR"))
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.store = self.root / "store"
        self.src = self.root / "source"
        self.src.write_bytes(b"coral\0fan\n")
        self.digest = hashlib.sha256(self.src.read_bytes()).hexdigest()

    def test_snapshot_and_private_edit(self):
        key = put(self.store, self.src)
        self.assertEqual(key, self.digest)
        obj = read_path(self.store, key)
        self.assertFalse(obj.samefile(self.src))
        self.assertEqual(obj.stat().st_mode & 0o222, 0)
        dest = self.root / "work"
        self.assertEqual(edit(self.store, key, dest), dest)
        self.assertEqual(dest.read_bytes(), self.src.read_bytes())
        self.assertFalse(dest.samefile(obj))
        self.assertEqual(dest.stat().st_nlink, 1)
        self.assertEqual(dest.stat().st_mode & 0o777, 0o600)
        dest.write_bytes(b"private")
        self.assertRaises(FileExistsError, edit, self.store, key, dest)
        self.assertEqual(dest.read_bytes(), b"private")
        self.assertEqual(read_path(self.store, key).read_bytes(), self.src.read_bytes())

    def test_concurrent_publish(self):
        gate = Barrier(2, timeout=3)

        def publish(_):
            gate.wait()
            return put(self.store, self.src)

        with ThreadPoolExecutor(2) as pool:
            self.assertEqual(list(pool.map(publish, range(2))), [self.digest]*2)
        self.assertEqual(list(self.store.iterdir()), [read_path(self.store, self.digest)])

    def test_corrupt_winner_is_never_replaced_or_copied(self):
        self.store.mkdir()
        bad = self.store / self.digest
        bad.write_bytes(b"wrong")
        bad.chmod(0o444)
        dest = self.root / "work"
        self.assertRaises(ValueError, put, self.store, self.src)
        self.assertRaises(ValueError, read_path, self.store, self.digest)
        self.assertRaises(ValueError, edit, self.store, self.digest, dest)
        self.assertFalse(dest.exists())
        self.assertEqual(bad.read_bytes(), b"wrong")

    def test_links_and_names(self):
        link = self.root / "alias"
        link.symlink_to(self.src)
        self.assertRaises(OSError, put, self.store, link)
        key = put(self.store, self.src)
        self.assertRaises(FileExistsError, edit, self.store, key, link)
        parent = self.root / "other"
        parent.symlink_to(self.root)
        self.assertRaises(OSError, edit, self.store, key, parent / "work")
        self.assertRaises(OSError, put, parent / "store", self.src)
        self.assertRaises(OSError, put, self.store, parent / "source")
        self.assertFalse((self.root / "work").exists())
        for bad in ("../source", "a"*63, key.upper(), "z"*64):
            self.assertRaises(ValueError, read_path, self.store, bad)
            self.assertRaises(ValueError, edit, self.store, bad, self.root / "work")
        alias = self.store / ("b"*64)
        alias.symlink_to(self.src)
        self.assertRaises(OSError, read_path, self.store, alias.name)
        self.assertTrue(link.is_symlink())

    def test_empty_and_nonregular(self):
        empty = self.root / "empty"
        empty.touch()
        key = put(self.store, empty)
        self.assertEqual(read_path(self.store, key).read_bytes(), b"")
        fifo = self.root / "pipe"
        os.mkfifo(fifo)
        self.assertRaises(ValueError, put, self.store, fifo)


if __name__ == "__main__":
    unittest.main()
