"""Patch append must not bless unrelated changes to an applied checkout."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "mac/tools/append-welcome-patch.py"
PATCH = REPO / "mac/patches/after-linux/0004-ramosus-welcome-before-browser.patch"
FILES = (sorted((REPO / "linux/patches").glob("*.patch")) +
         sorted((REPO / "mac/patches/after-linux").glob("*.patch")) +
         [REPO / "mac/tools/rebrand.py",
          REPO / "linux/tools/product_strings.py",
          REPO / "linux/tools/product_strings.json"])


def digest(files):
    return hashlib.sha256(b"".join(p.read_bytes() for p in files)).hexdigest()


class AppendWelcomePatchTest(unittest.TestCase):
    def run_append(self, root, locked=True):
        env = dict(os.environ)
        env.pop("RAMOSUS_LOCKED_ROOT", None)
        if locked:
            env["RAMOSUS_LOCKED_ROOT"] = str(root.resolve())
        return subprocess.run(["python3", str(SCRIPT), str(root)], env=env,
                              capture_output=True, text=True)

    def fixture(self, root, value):
        marker = root / "build/mori-patches.sha256"
        marker.parent.mkdir()
        marker.write_text(value + "\n")
        return marker

    def test_requires_checkout_lock(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            marker = self.fixture(root, "unrelated")
            result = self.run_append(root, locked=False)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("with-build-lock", result.stderr)
            self.assertEqual(marker.read_text(), "unrelated\n")

    def test_rejects_unrelated_manifest_without_changes(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            marker = self.fixture(root, "unrelated")
            result = self.run_append(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Prior patch manifest differs", result.stderr)
            self.assertEqual(marker.read_text(), "unrelated\n")
            self.assertEqual(list(marker.parent.iterdir()), [marker])

    def test_current_manifest_is_idempotent(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            marker = self.fixture(root, digest(FILES))
            before = marker.read_bytes()
            result = self.run_append(root)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("already recorded", result.stdout)
            self.assertEqual(marker.read_bytes(), before)

    def test_context_failure_does_not_update_manifest(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            marker = self.fixture(root, digest([p for p in FILES if p != PATCH]))
            source = root / "build/src/chrome/browser/ui/views/frame/browser_view.cc"
            source.parent.mkdir(parents=True)
            source.write_text("// Deliberately incompatible source\n")
            before = marker.read_bytes()
            result = self.run_append(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(marker.read_bytes(), before)
            self.assertEqual(source.read_text(), "// Deliberately incompatible source\n")
            self.assertFalse(marker.with_name("mori-patches.before-welcome.sha256").exists())


if __name__ == "__main__":
    unittest.main()
