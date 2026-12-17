"""The nightly next-engine trial (mac/tools/next_engine_trial.py)."""
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "mac/tools"))
import next_engine_trial as trial  # noqa: E402


class NextEngineTrial(unittest.TestCase):
    def test_beta_version_from_chromiumdash(self):
        seen = []

        def fake(url):
            seen.append(url)
            return [{"version": "161.0.8219.4", "milestone": 161}]
        self.assertEqual(trial.channel_version("beta", fake), "161.0.8219.4")
        self.assertIn("channel=Beta&platform=Mac", seen[0])

    def test_sha256_from_google_hashes_file(self):
        text = ("md5  aa  chromium-1-lite.tar.xz\n"
                "sha256  bb  chromium-1-lite.tar.xz\n")
        self.assertEqual(trial.sha256_from_hashes(text, "chromium-1-lite.tar.xz"), "bb")
        with self.assertRaises(ValueError):
            trial.sha256_from_hashes(text, "other.tar.xz")

    def test_patch_that_does_not_apply_is_skipped_and_named(self):
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "src"
            src.mkdir()
            (src / "f.txt").write_text("one\ntwo\nthree\n")
            good = Path(d) / "good.patch"
            good.write_text("--- a/f.txt\n+++ b/f.txt\n@@ -1,3 +1,3 @@\n one\n-two\n+2\n three\n")
            bad = Path(d) / "bad.patch"
            bad.write_text("--- a/f.txt\n+++ b/f.txt\n@@ -1,3 +1,3 @@\n one\n-TWO\n+X\n three\n")
            missing = Path(d) / "missing.patch"
            missing.write_text("--- a/g.txt\n+++ b/g.txt\n@@ -1 +1 @@\n-x\n+y\n")
            r = trial.apply_patch(src, bad)
            self.assertFalse(r["ok"])
            self.assertEqual(r["files"], ["f.txt"])
            self.assertEqual((src / "f.txt").read_text(), "one\ntwo\nthree\n")  # untouched
            self.assertFalse(trial.apply_patch(src, missing)["ok"])
            self.assertTrue(trial.apply_patch(src, good)["ok"])
            self.assertEqual((src / "f.txt").read_text(), "one\n2\nthree\n")

    def test_order_matches_fetch_and_build(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            core = root / "ungoogled-chromium/patches"
            core.mkdir(parents=True)
            (core / "series").write_text("# c\ncore/a.patch\n\ncore/b.patch\n")
            steps = trial.plan(root)
            groups = [g for g, _ in steps]
            self.assertEqual(groups[:2], ["ungoogled", "ungoogled"])
            self.assertEqual(steps[0][1], core / "core/a.patch")
            first_wrapper = groups.index("wrapper")
            ds = groups.index("domain-substitution")
            first_ramosus = groups.index("ramosus")
            self.assertLess(first_wrapper, ds)
            self.assertLess(ds, first_ramosus)
            self.assertTrue(str(steps[first_wrapper][1]).startswith(str(root / "patches")))
            ramosus = [p.name for g, p in steps if g == "ramosus"]
            self.assertEqual(ramosus[0], sorted(p.name for p in (REPO / "linux/patches").glob("*.patch"))[0])
            self.assertNotIn("0023-ramosus-name-in-strings.patch", ramosus)

    def test_gn_args_are_build_sh_args(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "ungoogled-chromium").mkdir()
            (root / "ungoogled-chromium/flags.gn").write_text(
                "is_official_build=true\nenable_widevine=false\n")
            (root / "flags.macos.gn").write_text("symbol_level=1\nuse_sysroot=false\n")
            args = trial.dev_gn_args(root)
            self.assertIn("enable_widevine=false", args)
            self.assertIn("use_sysroot=false", args)
            self.assertNotIn("is_official_build=true", args)
            self.assertNotIn("symbol_level=1", args)
            self.assertIn("is_official_build=false", args)
            self.assertIn("generate_about_credits=true", args)

    def test_report_separates_ours_from_upstream(self):
        md = trial.summarize({
            "version": "161.0.8219.4", "channel": "beta", "started": "s", "finished": "f",
            "patches": [{"group": "ungoogled", "patch": "u.patch", "ok": False, "files": ["x"]},
                        {"group": "ramosus", "patch": "r.patch", "ok": False, "files": ["y.cc"]},
                        {"group": "ramosus", "patch": "s.patch", "ok": True}],
            "strings": {"missing": ["chrome/app/a.grd IDS_X"]},
            "build_skipped": "pass --build"})
        self.assertIn("**ramosus**: 1 of 2 apply", md)
        self.assertIn("`r.patch` fails in y.cc", md)
        self.assertIn("1 listed messages not found", md)
        self.assertIn("not run (pass --build)", md)


if __name__ == "__main__":
    unittest.main()
