"""mac/release/ship_release.py: the one-command release. Pure helpers, and
stages with their commands captured instead of run: nothing is built, tested,
sent to Apple or uploaded here."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "mac/release"))
import publish_update as pu  # noqa: E402
import ship_release as sr  # noqa: E402

FEED = "https://updates.example.test/ramosus/appcast.xml"
APPCAST = b"""<?xml version="1.0" encoding="utf-8"?>
<rss xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle" version="2.0">
<channel><title>Ramosus</title>
<item><sparkle:version>8103.78.2</sparkle:version>
<enclosure url="https://updates.example.test/ramosus/Ramosus-157.0.8103.78-r2.zip"
 sparkle:edSignature="sig2" length="10" type="application/octet-stream"/></item>
<item><sparkle:version>8103.78.1</sparkle:version>
<enclosure url="https://updates.example.test/ramosus/Ramosus-157.0.8103.78-r1.zip"
 sparkle:edSignature="sig1" length="10" type="application/octet-stream"/></item>
</channel></rss>"""


class HelpersTest(unittest.TestCase):
    def test_developer_identity(self):
        out = ('  1) ABC "Apple Development: A (X)"\n'
               '  2) DEF "Developer ID Application: Someone (TEAM123)"\n'
               '     2 valid identities found\n')
        self.assertEqual(sr.developer_identity(out),
                         "Developer ID Application: Someone (TEAM123)")
        for bad in ("", out + '  3) GHI "Developer ID Application: Other (T2)"\n'):
            with self.assertRaises(sr.ShipError):
                sr.developer_identity(bad)

    def test_release_number(self):
        self.assertEqual(sr.release_number('{"release": 3}'), 3)
        for bad in ('{"release": 0}', '{"release": "2"}', '{"release": true}'):
            with self.assertRaises(sr.ShipError):
                sr.release_number(bad)
        sr.release_number((ROOT / "mac/version.json").read_text())

    def test_keys_and_urls_follow_the_feed(self):
        self.assertEqual(sr.object_key(FEED, "a.zip"), "ramosus/a.zip")
        self.assertEqual(sr.object_key("https://u.test/appcast.xml", "a.zip"), "a.zip")
        self.assertEqual(sr.file_url(FEED, "a.zip"),
                         "https://updates.example.test/ramosus/a.zip")

    def test_versions(self):
        items = pu.appcast_items_from_bytes(APPCAST)
        self.assertEqual(sr.newest_version(items), "8103.78.2")
        self.assertEqual(sr.release_of("8103.78.2"), 2)
        self.assertIsNone(sr.release_of("8103.78"))
        self.assertIsNone(sr.newest_version([]))

    def test_uploads_skip_published_files_and_appcast_goes_last(self):
        with tempfile.TemporaryDirectory() as d:
            paths = []
            for name, size in (("r1.zip", 5), ("r2.zip", 7), ("x.delta", 3), ("appcast.xml", 2)):
                p = Path(d, name)
                p.write_bytes(b"x" * size)
                paths.append(p)
            todo = sr.plan_uploads(paths, {"r1.zip": 5, "r2.zip": 6, "x.delta": None})
            self.assertEqual([p.name for p in todo], ["r2.zip", "x.delta", "appcast.xml"])
            todo = sr.plan_uploads(paths, {"r1.zip": 5, "r2.zip": 7, "x.delta": 3})
            self.assertEqual([p.name for p in todo], ["appcast.xml"])

    def test_settings_needed_per_stage(self):
        self.assertEqual(sr.settings_problems({}, ["verify"]), [])
        self.assertEqual(len(sr.settings_problems({}, ["upload"])), 2)
        self.assertTrue(sr.settings_problems({}, ["build"]))
        ok = {"vendor_root": "/x", "bucket": "b", "endpoint": "https://a.test"}
        self.assertEqual(sr.settings_problems(ok, sr.STAGES), [])
        self.assertTrue(sr.settings_problems(dict(ok, endpoint="http://a.test"), ["upload"]))

    def test_stage_order_matches_the_runbook(self):
        self.assertEqual(sr.STAGES, ["build", "package", "e2e", "notarize", "publish",
                                     "upload", "verify"])
        runbook = (ROOT / "docs/ramosus/UPDATER.md").read_text()
        self.assertIn(" → ".join(sr.STAGES), runbook)
        source = (ROOT / "mac/release/ship_release.py").read_text()
        # No secret handling of its own: tools read the Keychain / ~/.aws.
        for word in ("find-generic-password", "aws_secret_access_key", "-x "):
            self.assertNotIn(word, source)
        self.assertIn('"--cache-control", "no-cache"', source)
        self.assertIn('"User-Agent": "ramosus-release/1"', source)

    def test_e2e_tests_the_signed_release_before_it_goes_to_apple(self):
        # Releases are the official build, which nobody runs day to day: the
        # end-to-end tests run on the very app that is then notarized.
        self.assertLess(sr.STAGES.index("package"), sr.STAGES.index("e2e"))
        self.assertLess(sr.STAGES.index("e2e"), sr.STAGES.index("notarize"))
        calls = []
        saved = sr.run, sr.bundle_version
        sr.run = lambda cmd, env=None: calls.append((cmd, env))
        try:
            for version in ("8154.58.4", ""):  # the previous release; no app
                sr.bundle_version = lambda app: version
                with self.assertRaises(sr.ShipError):
                    sr.stage_e2e(5)
            self.assertEqual(calls, [])
            sr.bundle_version = lambda app: "8154.58.5"
            with contextlib.redirect_stdout(io.StringIO()):
                sr.stage_e2e(5)
        finally:
            sr.run, sr.bundle_version = saved
        (cmd, env), = calls
        # The display stays awake for the run only (it locks when it sleeps).
        self.assertEqual([str(c) for c in cmd],
                         ["caffeinate", "-d", sys.executable,
                          str(ROOT / "mac/tests/e2e/run.py")])
        self.assertEqual(env, {"RAMOSUS_APP": str(sr.APP)})

    def test_settings_live_outside_the_repo(self):
        self.assertFalse(str(sr.SETTINGS).startswith(str(ROOT)))
        json.dumps({"ok": True})

    def test_symbols_kept_only_for_the_apps_own_binaries(self):
        out = Path("/out/Release")
        app = Path("/dist/Ramosus.app/Contents")
        fw = app / "Frameworks/Ramosus Framework.framework/Versions/159/Ramosus Framework"
        main = app / "MacOS/Ramosus"
        uuids = {out / "Ramosus Framework.unstripped": {"A"}, fw: {"A"},
                 out / "Ramosus.unstripped": {"B"}, main: {"B"},
                 out / "protoc.unstripped": {"C"},              # a build tool
                 out / "Ramosus Helper.unstripped": {"OLD"},    # an older link
                 app / "Frameworks/x/Helpers/Ramosus Helper": {"D"}}
        plan = sr.symbol_plan(
            [p for p in uuids if p.name.endswith(".unstripped")],
            [p for p in uuids if not p.name.endswith(".unstripped")],
            lambda p: frozenset(uuids[p]))
        self.assertEqual(plan, [(out / "Ramosus Framework.unstripped", fw),
                                (out / "Ramosus.unstripped", main)])

    def test_symbols_must_include_the_framework(self):
        out = Path("/out/Release")
        fw = Path("/dist/Ramosus.app/Contents/Frameworks/F/Ramosus Framework")
        uuids = {out / "Ramosus Framework.unstripped": {"NEW"}, fw: {"SHIPPED"}}
        with self.assertRaises(sr.ShipError):
            sr.symbol_plan([out / "Ramosus Framework.unstripped"], [fw],
                           lambda p: frozenset(uuids[p]))

    def test_symbols_stay_out_of_the_upload_folder(self):
        self.assertNotEqual(sr.SYMBOLS, sr.RELEASES)
        self.assertFalse(str(sr.SYMBOLS).startswith(str(sr.RELEASES) + "/"))
        self.assertFalse(str(sr.SYMBOLS).startswith(str(ROOT)))


if __name__ == "__main__":
    unittest.main()
