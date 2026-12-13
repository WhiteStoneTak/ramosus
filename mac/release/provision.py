#!/usr/bin/env python3
"""Provisioning profile support for sign.sh (iCloud Keychain passkeys).

Chromium offers the passkeys saved on this Mac (iCloud Keychain) only when the
app is signed with Apple's managed entitlement
com.apple.developer.web-browser.public-key-credential
(device/fido/mac/icloud_keychain_sys.mm, ProcessHasEntitlement). A managed
entitlement must be authorised by a provisioning profile embedded at
Contents/embedded.provisionprofile (what Chrome's own signing does:
chrome/installer/mac/signing/parts.py), and the app's entitlements must name
the App ID (com.apple.application-identifier = TEAMID.bundle-id), as in
chrome/app/app-entitlements-chrome.plist.

  provision.py entitlements --profile X.provisionprofile --base app.plist \\
      --bundle-id com.wovol.ramosus --identity "Developer ID Application: … (TEAMID)" \\
      --out merged.plist

Checks the profile and writes the app's entitlements: the base ones plus
only what the profile authorises for passkeys. Exits 1 with the reasons when
the profile does not fit. Reads nothing from the Keychain; the profile is a
signed plist that `security cms -D` decodes.
"""
import argparse
import datetime as dt
import plistlib
import re
import subprocess
import sys

PASSKEY = "com.apple.developer.web-browser.public-key-credential"
APP_ID = "com.apple.application-identifier"
TEAM = "com.apple.developer.team-identifier"


def decode(path):
    """The profile's plist (a dict). Raises ValueError when it can't be read."""
    try:
        out = subprocess.run(["/usr/bin/security", "cms", "-D", "-i", path],
                             capture_output=True, check=True, timeout=30).stdout
        return plistlib.loads(out)
    except (OSError, subprocess.SubprocessError, plistlib.InvalidFileException) as e:
        raise ValueError(f"cannot decode provisioning profile {path}: {e}") from e


def team_of_identity(identity):
    """'Developer ID Application: Name (ABCDE12345)' -> 'ABCDE12345', else None."""
    m = re.search(r"\(([A-Z0-9]{10})\)\s*$", identity or "")
    return m.group(1) if m else None


def check(profile, bundle_id, identity, now=None):
    """Reasons the profile can't sign `bundle_id` for passkeys; [] when it can."""
    now = now or dt.datetime.now(dt.timezone.utc)
    errors = []
    ents = profile.get("Entitlements") or {}
    teams = profile.get("TeamIdentifier") or []
    team = teams[0] if teams else None
    if not team:
        errors.append("profile has no TeamIdentifier")
    if "OSX" not in (profile.get("Platform") or []):
        errors.append("profile is not a macOS profile (Platform lacks OSX)")
    if ents.get(PASSKEY) is not True:
        errors.append(f"profile does not grant {PASSKEY} (has Apple approved the "
                      "request, and was the profile regenerated after it?)")
    app_id = ents.get(APP_ID)
    if team and app_id != f"{team}.{bundle_id}":
        errors.append(f"profile App ID is {app_id!r}, expected {team}.{bundle_id!r} "
                      "(an explicit App ID; wildcards can't carry managed entitlements)")
    exp = profile.get("ExpirationDate")
    if isinstance(exp, dt.datetime):
        if exp.tzinfo is None:
            exp = exp.replace(tzinfo=dt.timezone.utc)
        if exp <= now:
            errors.append(f"profile expired on {exp:%Y-%m-%d}")
    else:
        errors.append("profile has no ExpirationDate")
    id_team = team_of_identity(identity)
    if identity == "-":
        errors.append("ad-hoc signing can't use a provisioning profile; set "
                      "RAMOSUS_SIGN_IDENTITY to the Developer ID Application identity")
    elif id_team and team and id_team != team:
        errors.append(f"signing identity is team {id_team}, profile is team {team}")
    if not profile.get("ProvisionsAllDevices") and profile.get("ProvisionedDevices"):
        errors.append("this is a development profile (limited to listed Macs); "
                      "use a Developer ID profile for distribution")
    return errors


def merged_entitlements(base, profile, bundle_id):
    """`base` plus the App ID, team and passkey entitlements from the profile."""
    team = profile["TeamIdentifier"][0]
    out = dict(base)
    out[APP_ID] = f"{team}.{bundle_id}"
    out[TEAM] = team
    out[PASSKEY] = True
    return out


def main(argv=None):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    e = sub.add_parser("entitlements")
    e.add_argument("--profile", required=True)
    e.add_argument("--base", required=True)
    e.add_argument("--bundle-id", required=True)
    e.add_argument("--identity", required=True)
    e.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    try:
        profile = decode(a.profile)
    except ValueError as err:
        print(f"provision: {err}", file=sys.stderr)
        return 1
    errors = check(profile, a.bundle_id, a.identity)
    if errors:
        for err in errors:
            print(f"provision: {err}", file=sys.stderr)
        return 1
    with open(a.base, "rb") as f:
        base = plistlib.load(f)
    with open(a.out, "wb") as f:
        plistlib.dump(merged_entitlements(base, profile, a.bundle_id), f)
    print(f"provision: profile OK (team {profile['TeamIdentifier'][0]}, "
          f"expires {profile['ExpirationDate']:%Y-%m-%d}); entitlements -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
