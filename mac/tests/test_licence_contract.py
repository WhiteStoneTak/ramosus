"""Licence notices must ship with the app (A14, R03).

Chromium builds its real chrome://credits page only for official builds;
Ramosus's development-style build has to ask for it, or the app carries a
placeholder (as releases 1-3 did). Ramosus's own notices are copied into the
bundle by brand-app.sh.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class LicenceContract(unittest.TestCase):
    def test_build_generates_real_credits_page(self):
        build = (ROOT / "mac/build.sh").read_text()
        self.assertRegex(build, re.compile(r"^generate_about_credits=true$", re.M))

    def test_app_carries_ramosus_and_third_party_notices(self):
        brand = (ROOT / "mac/brand-app.sh").read_text()
        self.assertIn('"${_repo}/LICENSE"', brand)
        self.assertIn("Contents/Resources/Ramosus-LICENSE.txt", brand)
        self.assertIn('"${_repo}/THIRD_PARTY_NOTICES.md"', brand)
        self.assertIn("Contents/Resources/THIRD_PARTY_NOTICES.md", brand)

    def test_notices_cover_ui_code_and_sparkle(self):
        notices = (ROOT / "THIRD_PARTY_NOTICES.md").read_text()
        for name in ("Lucide", "Feather", "Sparkle", "chrome://credits"):
            self.assertIn(name, notices)
        self.assertTrue((ROOT / "mac/third_party/sparkle/LICENSE").is_file())


if __name__ == "__main__":
    unittest.main()
