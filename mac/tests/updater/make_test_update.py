#!/usr/bin/env python3
"""Builds a local, throwaway update for the in-app updater's real-app check.

  python3 mac/tests/updater/make_test_update.py <work dir> [port]

Makes, under <work dir>:
  keys/      a TEST-ONLY Ed25519 key pair (openssl; never the release key,
             nothing in the Keychain)
  old/Ramosus.app   the current build, pointed at http://127.0.0.1:<port>/
  feed/      new Ramosus-<v>.zip (same build, higher version) and a signed
             appcast.xml for it

Then run check_updater.py <work dir>. Synthetic only; nothing leaves the Mac.

Signing: Sparkle installs an update only if it is signed with the same
certificate as the running app. Ad-hoc signatures never match each other, so
for the real check set RAMOSUS_SIGN_IDENTITY to your Developer ID
("Developer ID Application: NAME (TEAMID)"): both copies are then signed
with mac/release/sign.sh, as a release is. codesign reads the identity from
your Keychain; this script never reads the key. Without it the copies are
ad-hoc signed and Sparkle will refuse the update (by design).
"""
import os
import plistlib
import shutil
import subprocess
import sys
from pathlib import Path

APP = Path(os.environ.get(
    "RAMOSUS_APP",
    "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app"))
SPARKLE_BIN = Path(os.environ.get(
    "RAMOSUS_SPARKLE_BIN", "/Volumes/Development/ramosus-verify/sparkle/2.10.1/x/bin"))
WORK = Path(sys.argv[1]).resolve()
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8765
FEED = f"http://127.0.0.1:{PORT}/appcast.xml"


def run(*args, **kw):
    return subprocess.run([str(a) for a in args], check=True, **kw)


def fresh(path):
    if path.exists():
        run("trash", path)
    path.mkdir(parents=True)


def set_info(app, values):
    plist = app / "Contents/Info.plist"
    with plist.open("rb") as f:
        info = plistlib.load(f)
    info.update(values)
    with plist.open("wb") as f:
        plistlib.dump(info, f)
    return info


IDENTITY = os.environ.get("RAMOSUS_SIGN_IDENTITY", "")
REPO = Path(__file__).resolve().parents[3]


def sign(app):
    if IDENTITY and IDENTITY != "-":
        run(REPO / "mac/release/sign.sh", app)  # Reads RAMOSUS_SIGN_IDENTITY.
    else:
        run("/usr/bin/codesign", "--force", "--deep", "--sign", "-",
            "--preserve-metadata=entitlements,flags,runtime", app)


def main():
    if not (APP / "Contents/Frameworks/Sparkle.framework").is_dir():
        sys.exit(f"{APP} has no Sparkle.framework: build with mac/build.sh "
                 "after mac/fetch-sparkle.sh")
    keys, old, feed = WORK / "keys", WORK / "old", WORK / "feed"
    for d in (keys, old, feed):
        fresh(d)
    # 1. A throwaway key: the 32-byte seed and public key, base64 (Sparkle's
    #    --ed-key-file and SUPublicEDKey formats).
    der = keys / "test-only.der"
    run("openssl", "genpkey", "-algorithm", "ed25519", "-outform", "DER", "-out", der)
    seed = der.read_bytes()[-32:]
    pub = subprocess.run(["openssl", "pkey", "-inform", "DER", "-in", str(der),
                          "-pubout", "-outform", "DER"], check=True,
                         capture_output=True).stdout[-32:]
    import base64
    (keys / "private.txt").write_text(base64.b64encode(seed).decode())
    public = base64.b64encode(pub).decode()
    (keys / "public.txt").write_text(public)

    # 2. The old app: this build, with the local feed and the test key.
    run("/usr/bin/ditto", APP, old / "Ramosus.app")
    info = set_info(old / "Ramosus.app",
                    {"SUFeedURL": FEED, "SUPublicEDKey": public})
    sign(old / "Ramosus.app")
    version = info["CFBundleVersion"]
    short = info.get("CFBundleShortVersionString", version)

    # 3. The update: the same build, one step newer, zipped and signed.
    new_version, new_short = version + ".1", short + ".1"
    staging = WORK / "staging"
    fresh(staging)
    run("/usr/bin/ditto", APP, staging / "Ramosus.app")
    set_info(staging / "Ramosus.app", {
        "CFBundleVersion": new_version,
        "CFBundleShortVersionString": new_short,
        "SUFeedURL": FEED, "SUPublicEDKey": public})
    sign(staging / "Ramosus.app")
    archive = feed / f"Ramosus-{new_short}.zip"
    run("/usr/bin/ditto", "-c", "-k", "--sequesterRsrc", "--keepParent",
        staging / "Ramosus.app", archive)
    attrs = subprocess.run([str(SPARKLE_BIN / "sign_update"), "--ed-key-file",
                            str(keys / "private.txt"), str(archive)],
                           check=True, capture_output=True, text=True).stdout.strip()
    (feed / "appcast.xml").write_text(f"""<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>Ramosus (local test)</title>
    <item>
      <title>Ramosus {new_short}</title>
      <sparkle:version>{new_version}</sparkle:version>
      <sparkle:shortVersionString>{new_short}</sparkle:shortVersionString>
      <description>Local test update.</description>
      <enclosure url="http://127.0.0.1:{PORT}/{archive.name}" type="application/octet-stream" {attrs} />
    </item>
  </channel>
</rss>
""")
    run("trash", staging)
    print("signed with:", IDENTITY if IDENTITY and IDENTITY != "-" else
          "ad hoc (Sparkle will refuse this update: set RAMOSUS_SIGN_IDENTITY)")
    print(f"old app: {old / 'Ramosus.app'} (version {version})")
    print(f"update:  {archive.name} (version {new_version}), feed {FEED}")
    (WORK / "expected-version.txt").write_text(new_version)


if __name__ == "__main__":
    main()
