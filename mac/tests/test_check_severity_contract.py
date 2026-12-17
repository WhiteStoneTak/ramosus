"""Non-fatal Chromium checks must not crash release builds, and must not go
unnoticed in tests.

Ramosus builds are not OFFICIAL_BUILD, where Chromium makes DUMP_WILL_BE_CHECK
and CHECK(..., NotFatalUntil::Mxxx) crash. Chromium 159 turned a Label DCHECK
into such a CHECK and a Ramosus dialog crashed the browser. Patch 0021 logs
them as official builds do; the e2e runner fails a test that logs one.
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class CheckSeverityContract(unittest.TestCase):
    def test_patch_logs_instead_of_crashing(self):
        patch = (ROOT / "mac/patches/after-linux/0021-ramosus-not-fatal-checks-as-official.patch").read_text()
        self.assertIn("+++ b/base/check.cc", patch)
        self.assertIn("+#if defined(OFFICIAL_BUILD) || !DCHECK_IS_ON()", patch)

    def test_e2e_fails_on_logged_check(self):
        run = (ROOT / "mac/tests/e2e/run.py").read_text()
        self.assertIn('"Check failed"', run)
        self.assertIn("check_failures(ctx)", run)

    def test_sheet_labels_have_no_subpixel_text(self):
        overlay = (ROOT / "linux/ramosus/ramosus_overlay.cc").read_text()
        self.assertIn("SetSubpixelRenderingEnabled(false)", overlay)
        self.assertIn("std::make_unique<SheetHost>()", overlay)


if __name__ == "__main__":
    unittest.main()
