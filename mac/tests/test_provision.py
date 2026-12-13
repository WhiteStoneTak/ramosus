"""Provisioning profile checks for passkey signing (synthetic profiles only)."""
import datetime as dt
import importlib.util
import plistlib
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("provision", ROOT / "mac/release/provision.py")
provision = importlib.util.module_from_spec(spec)
spec.loader.exec_module(provision)

TEAM = "ABCDE12345"
BUNDLE = "com.wovol.ramosus"
IDENTITY = f"Developer ID Application: Test Person ({TEAM})"
NOW = dt.datetime(2026, 12, 13, tzinfo=dt.timezone.utc)


def profile(**over):
    p = {
        "TeamIdentifier": [TEAM],
        "Platform": ["OSX"],
        "ProvisionsAllDevices": True,
        "ExpirationDate": dt.datetime(2044, 1, 1),
        "Entitlements": {
            provision.APP_ID: f"{TEAM}.{BUNDLE}",
            provision.TEAM: TEAM,
            provision.PASSKEY: True,
        },
    }
    p.update(over)
    return p


class CheckTest(unittest.TestCase):
    def test_good_profile(self):
        self.assertEqual(provision.check(profile(), BUNDLE, IDENTITY, NOW), [])

    def test_missing_passkey_entitlement(self):
        p = profile()
        del p["Entitlements"][provision.PASSKEY]
        errs = provision.check(p, BUNDLE, IDENTITY, NOW)
        self.assertTrue(any("does not grant" in e for e in errs))

    def test_wrong_app_id_and_wildcard(self):
        for app_id in (f"{TEAM}.com.other", f"{TEAM}.*"):
            p = profile()
            p["Entitlements"][provision.APP_ID] = app_id
            self.assertTrue(any("App ID" in e for e in provision.check(p, BUNDLE, IDENTITY, NOW)))

    def test_expired(self):
        errs = provision.check(profile(ExpirationDate=dt.datetime(2026, 1, 1)), BUNDLE, IDENTITY, NOW)
        self.assertTrue(any("expired" in e for e in errs))

    def test_team_mismatch_and_adhoc(self):
        other = "Developer ID Application: X (ZZZZZ99999)"
        self.assertTrue(any("team" in e for e in provision.check(profile(), BUNDLE, other, NOW)))
        self.assertTrue(any("ad-hoc" in e for e in provision.check(profile(), BUNDLE, "-", NOW)))

    def test_sha1_identity_skips_team_compare(self):
        self.assertEqual(provision.check(profile(), BUNDLE, "0123456789ABCDEF0123456789ABCDEF01234567", NOW), [])

    def test_development_profile_and_ios(self):
        dev = profile(ProvisionsAllDevices=False, ProvisionedDevices=["X"])
        self.assertTrue(any("development" in e for e in provision.check(dev, BUNDLE, IDENTITY, NOW)))
        ios = profile(Platform=["iOS"])
        self.assertTrue(any("macOS" in e for e in provision.check(ios, BUNDLE, IDENTITY, NOW)))


class MergeAndCliTest(unittest.TestCase):
    def test_merge_keeps_base_and_adds_only_passkey_keys(self):
        base = {"com.apple.security.device.camera": True}
        out = provision.merged_entitlements(base, profile(), BUNDLE)
        self.assertEqual(out, {
            "com.apple.security.device.camera": True,
            provision.APP_ID: f"{TEAM}.{BUNDLE}",
            provision.TEAM: TEAM,
            provision.PASSKEY: True,
        })
        self.assertNotIn(provision.PASSKEY, base)

    def test_cli_writes_entitlements(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d, "app.plist")
            base.write_bytes(plistlib.dumps({"com.apple.security.device.usb": True}))
            out = Path(d, "out.plist")
            with mock.patch.object(provision, "decode", return_value=profile()):
                rc = provision.main(["entitlements", "--profile", "x", "--base", str(base),
                                     "--bundle-id", BUNDLE, "--identity", IDENTITY, "--out", str(out)])
            self.assertEqual(rc, 0)
            self.assertIs(plistlib.loads(out.read_bytes())[provision.PASSKEY], True)

    def test_cli_refuses_bad_profile_and_garbage_file(self):
        with tempfile.TemporaryDirectory() as d:
            junk = Path(d, "junk.provisionprofile")
            junk.write_bytes(b"not a profile")
            args = ["entitlements", "--profile", str(junk), "--base", str(junk),
                    "--bundle-id", BUNDLE, "--identity", IDENTITY, "--out", str(Path(d, "o"))]
            self.assertEqual(provision.main(args), 1)  # real `security cms` rejects it
            with mock.patch.object(provision, "decode", return_value=profile(Platform=["iOS"])):
                self.assertEqual(provision.main(args), 1)
            self.assertFalse(Path(d, "o").exists())


class SignScriptContractTest(unittest.TestCase):
    def test_sign_embeds_profile_before_app_signature(self):
        s = (ROOT / "mac/release/sign.sh").read_text()
        self.assertIn("RAMOSUS_PROVISION_PROFILE", s)
        self.assertLess(s.index('Contents/embedded.provisionprofile"'),
                        s.index('sign --entitlements "$app_ent" "$app"'))

    def test_verify_checks_passkey_entitlement(self):
        self.assertIn("passkey entitlement", (ROOT / "mac/release/verify.sh").read_text())


if __name__ == "__main__":
    unittest.main()
