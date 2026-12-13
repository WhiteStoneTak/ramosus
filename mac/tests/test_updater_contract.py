"""Source-level contracts for the in-app updater (docs/ramosus/UPDATER.md).

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v
"""
import json
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC = REPO / "linux/ramosus"


def read(path):
    return (REPO / path).read_text()


class UpdaterTest(unittest.TestCase):
    def test_sparkle_is_loaded_not_linked(self):
        """The browser builds and runs without Sparkle: no Sparkle header,
        framework or GN dependency; the bundle is loaded at run time from
        the app's own Frameworks folder."""
        mm = read("linux/ramosus/ramosus_updater_mac.mm")
        self.assertNotRegex(mm, r"#\s*(import|include)\s*<Sparkle/")
        self.assertIn("privateFrameworksPath", mm)
        self.assertIn('NSClassFromString(@"SPUStandardUpdaterController")', mm)
        self.assertNotIn("Sparkle", read("linux/ramosus/BUILD.gn"))

    def test_off_without_feed_and_key(self):
        """Without the public key Sparkle would install unsigned updates
        served over HTTPS: both are required."""
        mm = read("linux/ramosus/ramosus_updater_mac.mm")
        configured = mm[mm.index("bool Configured()"):]
        configured = configured[:configured.index("\n}\n")]
        self.assertIn('@"SUFeedURL"', configured)
        self.assertIn('@"SUPublicEDKey"', configured)
        self.assertIn("&&", configured)
        start = mm[mm.index("void StartUpdater()"):]
        self.assertLess(start.index("Configured()"), start.index("ControllerClass()"))

    def test_no_feed_committed_by_default(self):
        """Builds have no updater until the release owner sets the feed and
        the public key (the private key never enters the repository)."""
        config = json.loads(read("mac/updates.json"))
        feed, key = config["feed_url"], config["public_ed_key"]
        # Both empty (no updater), or both set by mac/release/updater_setup.py:
        # an https appcast and a 32-byte Ed25519 public key. Never half.
        self.assertEqual(bool(feed), bool(key))
        if feed:
            import base64
            self.assertTrue(feed.startswith("https://"))
            self.assertEqual(len(base64.b64decode(key, validate=True)), 32)
        for path in REPO.joinpath("mac").rglob("*"):
            if path.is_file() and path.suffix in (".txt", ".pem", ".der", ".key"):
                self.assertNotIn("private", path.name.lower(), path)

    def test_feed_must_be_https(self):
        embed = read("mac/tools/embed_sparkle.py")
        self.assertIn('feed.startswith("https://")', embed)
        # Plain HTTP only for the loopback test server.
        for allowed in re.findall(r'feed\.startswith\("(http://[^"]+)"\)', embed):
            self.assertTrue(allowed.startswith(("http://127.0.0.1:", "http://localhost:")))

    def test_pinned_sparkle(self):
        vendor = json.loads(read("mac/vendor.json"))
        self.assertRegex(vendor["sparkle_version"], r"^\d+\.\d+\.\d+$")
        self.assertRegex(vendor["sparkle_sha256"], r"^[0-9a-f]{64}$")
        self.assertIn("shasum -a 256 -c", read("mac/fetch-sparkle.sh"))

    def test_release_signs_sparkle_inside_out(self):
        """Notarization needs Sparkle's helpers signed with the hardened
        runtime before the framework that contains them."""
        sign = read("mac/release/sign.sh")
        sparkle = sign.index("XPCServices")
        self.assertLess(sparkle, sign.index("# 3. Any other embedded frameworks"))
        self.assertIn('sign "$sp/Autoupdate"', sign)
        self.assertIn('sign "$sp/Updater.app"', sign)
        self.assertIn("--preserve-metadata=entitlements", sign)

    def test_relaunch_off_only_for_tests(self):
        mm = read("linux/ramosus/ramosus_updater_mac.mm")
        body = mm[mm.index("- (BOOL)updaterShouldRelaunchApplication:"):]
        body = body[:body.index("@end")]
        self.assertIn("HasSwitch(kNoRelaunchForTests)", body)
        self.assertIn('"ramosus-updater-test-no-relaunch"', mm)
        self.assertIn("--ramosus-updater-test-no-relaunch",
                      read("mac/tests/updater/check_updater.py"))

    def test_license_ships(self):
        self.assertIn("Sparkle-LICENSE.txt", read("mac/tools/embed_sparkle.py"))
        self.assertIn("## Sparkle", read("THIRD_PARTY_NOTICES.md"))
        self.assertIn("Andy Matuschak", read("mac/third_party/sparkle/LICENSE"))


if __name__ == "__main__":
    unittest.main()
