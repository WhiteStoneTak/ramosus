"""mac/tools/append-after-linux-patches.py records new patches in a tree's manifest."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "mac/tools"))
import patch_set  # noqa: E402


def diff(path, old, new):
    return (f"--- a/{path}\n+++ b/{path}\n@@ -1 +1 @@\n-{old}\n+{new}\n").encode()


class AppendAfterLinuxPatches(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        base = Path(self.dir.name)
        # A small copy of the repository: the tool reads patches next to itself.
        self.repo = base / "repo"
        (self.repo / "mac/tools").mkdir(parents=True)
        for name in ("append-after-linux-patches.py", "patch_set.py"):
            shutil.copy(REPO / "mac/tools" / name, self.repo / "mac/tools" / name)
        (self.repo / "mac/tools/rebrand.py").write_text("# rewriter\n")
        (self.repo / "linux/tools").mkdir(parents=True)
        (self.repo / "linux/tools/product_strings.py").write_text("# rewriter\n")
        (self.repo / "linux/tools/product_strings.json").write_text("{}\n")
        (self.repo / "linux/patches").mkdir(parents=True)
        (self.repo / "linux/patches/0001-a.patch").write_bytes(diff("a.txt", "a", "A"))
        self.after = self.repo / "mac/patches/after-linux"
        self.after.mkdir(parents=True)
        (self.after / "0001-b.patch").write_bytes(diff("b.txt", "b", "B"))
        # A tree with those two applied and recorded.
        self.root = base / "root"
        src = self.root / "build/src"
        src.mkdir(parents=True)
        (src / "a.txt").write_text("A\n")
        (src / "b.txt").write_text("B\n")
        (src / "c.txt").write_text("c\n")
        self.marker = self.root / "build/mori-patches.sha256"
        self.marker.write_text(patch_set.digest(patch_set.files(self.repo)) + "\n")

    def tearDown(self):
        self.dir.cleanup()

    def run_tool(self):
        return subprocess.run(
            [sys.executable, str(self.repo / "mac/tools/append-after-linux-patches.py"),
             str(self.root)],
            env={**os.environ, "RAMOSUS_LOCKED_ROOT": str(self.root.resolve())},
            capture_output=True, text=True)

    def test_new_patch_is_applied_and_the_manifest_matches_the_set(self):
        (self.after / "0002-c.patch").write_bytes(diff("c.txt", "c", "C"))
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.root / "build/src/c.txt").read_text(), "C\n")
        self.assertEqual(self.marker.read_text().strip(),
                         patch_set.digest(patch_set.files(self.repo)))
        self.assertTrue((self.root / "build/mori-patches.before-0002-c.sha256").exists())

    def test_patch_already_in_the_tree_is_recorded(self):
        (self.root / "build/src/c.txt").write_text("C\n")
        (self.after / "0002-c.patch").write_bytes(diff("c.txt", "c", "C"))
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("already in the tree", result.stdout)
        self.assertEqual(self.marker.read_text().strip(),
                         patch_set.digest(patch_set.files(self.repo)))


if __name__ == "__main__":
    unittest.main()
