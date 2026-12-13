"""Release-side updater tooling (docs/ramosus/UPDATER.md): version numbers,
one-time setup, and turning an app into a signed appcast entry.

Synthetic apps and a throwaway openssl key only; never the Keychain.
"""
import base64
import importlib.util
import json
import os
import plistlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "mac/release"))
import publish_update as pu  # noqa: E402
import updater_setup as us  # noqa: E402

spec = importlib.util.spec_from_file_location("sbv", ROOT / "mac/tools/set_bundle_version.py")
sbv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sbv)

FEED = "https://updates.example.test/ramosus/appcast.xml"


class BundleVersionTest(unittest.TestCase):
    def test_format(self):
        self.assertEqual(sbv.bundle_version("157.0.8103.78", 3), "8103.78.3")
        for bad in ("8103.78", "157.0.8103.x", ""):
            with self.assertRaises(ValueError):
                sbv.bundle_version(bad, 1)

    def test_every_release_and_chromium_upgrade_is_newer(self):
        self.assertTrue(pu.newer("8103.78.1", "8103.78"))     # first Ramosus release
        self.assertTrue(pu.newer("8103.78.2", "8103.78.1"))
        self.assertTrue(pu.newer("8104.10.0", "8103.78.9"))   # Chromium upgrade
        self.assertFalse(pu.newer("8103.78.2", "8103.78.2"))
        self.assertFalse(pu.newer("8103.78.10", "8104.1.1"))

    def test_idempotent_on_a_bundle(self):
        with tempfile.TemporaryDirectory() as d:
            plist = Path(d, "Contents/Info.plist")
            plist.parent.mkdir(parents=True)
            plistlib.dump({"CFBundleShortVersionString": "157.0.8103.78",
                           "CFBundleVersion": "8103.78"}, plist.open("wb"))
            with mock.patch.dict(os.environ, {"RAMOSUS_RELEASE": "4"}):
                sbv.main([d])
                sbv.main([d])
            info = plistlib.load(plist.open("rb"))
            self.assertEqual(info["CFBundleVersion"], "8103.78.4")
            self.assertEqual(info["CFBundleShortVersionString"], "157.0.8103.78")

    def test_brand_app_sets_version_before_embedding_sparkle(self):
        s = (ROOT / "mac/brand-app.sh").read_text()
        self.assertLess(s.index("set_bundle_version.py"), s.index("embed_sparkle.py"))
        self.assertIsInstance(json.loads((ROOT / "mac/version.json").read_text())["release"], int)


class SetupTest(unittest.TestCase):
    def test_validators(self):
        self.assertTrue(us.valid_public_key(base64.b64encode(b"x" * 32).decode()))
        self.assertFalse(us.valid_public_key(base64.b64encode(b"x" * 31).decode()))
        self.assertFalse(us.valid_public_key("not base64!"))
        self.assertIsNone(us.feed_problem(FEED))
        for bad in ("http://x.test/appcast.xml", "https://x.test/", "https:///a.xml"):
            self.assertIsNotNone(us.feed_problem(bad), bad)

    def test_feed_and_key_written_and_key_never_replaced(self):
        with tempfile.TemporaryDirectory() as d:
            cfg = Path(d, "updates.json")
            cfg.write_text(json.dumps({"_comment": "c", "feed_url": "", "public_ed_key": ""}))
            key1 = base64.b64encode(b"a" * 32).decode()
            key2 = base64.b64encode(b"b" * 32).decode()
            bin_dir = Path(d, "bin")
            bin_dir.mkdir()
            tool = bin_dir / "generate_keys"
            with mock.patch.object(us, "CONFIG", cfg), \
                    mock.patch.dict(os.environ, {"RAMOSUS_SPARKLE_BIN": str(bin_dir)}):
                self.assertEqual(us.main(["feed", "http://insecure.test/a.xml"]), 1)
                self.assertEqual(us.main(["feed", FEED]), 0)
                for key, want in ((key1, 0), (key1, 0), (key2, 1)):
                    tool.write_text(f"#!/bin/sh\n[ \"$3\" = -p ] && echo {key}\nexit 0\n")
                    tool.chmod(0o755)
                    self.assertEqual(us.main(["key"]), want)
            config = json.loads(cfg.read_text())
            self.assertEqual(config, {"_comment": "c", "feed_url": FEED, "public_ed_key": key1})


def make_key(d):
    der = Path(d, "t.der")
    subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-outform", "DER",
                    "-out", str(der)], check=True, capture_output=True)
    priv = Path(d, "private-test-only.txt")
    priv.write_text(base64.b64encode(der.read_bytes()[-32:]).decode())
    pub = subprocess.run(["openssl", "pkey", "-inform", "DER", "-in", str(der), "-pubout",
                          "-outform", "DER"], check=True, capture_output=True).stdout[-32:]
    return priv, base64.b64encode(pub).decode()


def make_app(d, version, public):
    app = Path(d, version, "Ramosus.app")
    (app / "Contents/MacOS").mkdir(parents=True)
    exe = app / "Contents/MacOS/Ramosus"
    exe.write_text("#!/bin/sh\n")
    exe.chmod(0o755)
    info = {"CFBundleExecutable": "Ramosus", "CFBundleIdentifier": "com.wovol.ramosus.test",
            "CFBundleName": "Ramosus", "CFBundlePackageType": "APPL",
            "CFBundleShortVersionString": "157.0.8103.78", "CFBundleVersion": version,
            "LSMinimumSystemVersion": "13.0", "SUFeedURL": FEED, "SUPublicEDKey": public}
    plistlib.dump(info, (app / "Contents/Info.plist").open("wb"))
    subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", str(app)],
                   check=True, capture_output=True)
    return app, info


class PublishTest(unittest.TestCase):
    def test_config_problems(self):
        key = base64.b64encode(b"k" * 32).decode()
        info = {"SUFeedURL": FEED, "SUPublicEDKey": key, "CFBundleVersion": "8103.78.1"}
        self.assertEqual(pu.config_problems({"feed_url": FEED, "public_ed_key": key}, info), [])
        self.assertTrue(pu.config_problems({"feed_url": "", "public_ed_key": ""}, info))
        stale = dict(info, SUPublicEDKey="")
        self.assertTrue(any("rebuild" in e for e in pu.config_problems(
            {"feed_url": FEED, "public_ed_key": key}, stale)))
        chromium_only = dict(info, CFBundleVersion="8103.78")
        self.assertTrue(any("release" in e for e in pu.config_problems(
            {"feed_url": FEED, "public_ed_key": key}, chromium_only)))

    def test_adhoc_app_refused(self):
        with tempfile.TemporaryDirectory() as d:
            app, _ = make_app(d, "8103.78.1", "x")
            errors = pu.signature_problems(app)
            self.assertTrue(any("Developer ID" in e for e in errors))
            self.assertTrue(any("notarization" in e for e in errors))

    @unittest.skipUnless((us.sparkle_bin() / "generate_appcast").exists(),
                         "Sparkle tools not fetched (mac/fetch-sparkle.sh)")
    def test_two_releases_signed_and_a_repeat_refused(self):
        with tempfile.TemporaryDirectory() as d:
            priv, pub = make_key(d)
            release = Path(d, "release")
            for v in ("8103.78.1", "8103.78.2"):
                app, info = make_app(d, v, pub)
                pu.build_feed(app, release, info, FEED, us.sparkle_bin(), priv)
            items = pu.appcast_items(release / "appcast.xml")
            self.assertEqual(sorted(i[0] for i in items), ["8103.78.1", "8103.78.2"])
            self.assertTrue(all(i[2] for i in items), "every entry is EdDSA-signed")
            self.assertIn("https://updates.example.test/ramosus/Ramosus-157.0.8103.78-r2.zip",
                          [i[1] for i in items])
            names = [p.name for p in pu.upload_files(release, release / "appcast.xml")]
            self.assertEqual(names[-1], "appcast.xml")
            self.assertTrue(any(n.endswith(".delta") for n in names))
            app, info = make_app(Path(d, "again"), "8103.78.2", pub)
            with self.assertRaises(ValueError):
                pu.build_feed(app, release, info, FEED, us.sparkle_bin(), priv)


if __name__ == "__main__":
    unittest.main()
