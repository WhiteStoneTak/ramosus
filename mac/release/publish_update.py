#!/usr/bin/env python3
"""Turns a signed, notarized Ramosus.app into an update (docs/ramosus/UPDATER.md).

  python3 mac/release/publish_update.py <Ramosus.app> <release folder> [--notes notes.md]

The release folder is your local copy of what the feed's host serves: keep it
between releases (it holds appcast.xml and recent archives). This script:
  1. checks mac/updates.json has the feed and public key, and that the app
     carries the same two (it was built after they were set);
  2. checks the app is signed with a Developer ID, passes strict
     verification, and has a stapled notarization ticket;
  3. checks the public key matches the private key in your Keychain
     (Sparkle account "ramosus") and that the app's CFBundleVersion is newer
     than every update already in the appcast;
  4. zips the app (ditto), and runs Sparkle's generate_appcast, which signs
     the archive with your EdDSA key and adds it to appcast.xml;
  5. verifies the new entry's signature and prints what to upload.
Nothing is uploaded. --ed-key-file is for automation; by default the key is
used from the Keychain and never leaves it.
"""
import argparse
import json
import plistlib
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from urllib.parse import urlparse

sys.path.insert(0, str(Path(__file__).resolve().parent))
import updater_setup  # noqa: E402

SPARKLE_NS = "http://www.andymatuschak.org/xml-namespaces/sparkle"
ACCOUNT = updater_setup.ACCOUNT


def version_tuple(version):
    """'8103.78.2' -> (8103, 78, 2). Sparkle compares numerically, part by part."""
    if not re.fullmatch(r"\d+(\.\d+)*", version or ""):
        raise ValueError(f"not a numeric version: {version!r}")
    return tuple(int(p) for p in version.split("."))


def newer(a, b):
    """a > b the way Sparkle sees it (missing parts count as 0)."""
    ta, tb = version_tuple(a), version_tuple(b)
    n = max(len(ta), len(tb))
    return ta + (0,) * (n - len(ta)) > tb + (0,) * (n - len(tb))


def appcast_items(path):
    """[(version, enclosure url, edSignature)] of an appcast; [] if none yet."""
    if not path.exists():
        return []
    return appcast_items_from_bytes(path.read_bytes())


def appcast_items_from_bytes(data):
    """appcast_items for an appcast already in memory (e.g. the live one)."""
    root = ET.fromstring(data)
    items = []
    for item in root.iter("item"):
        enclosure = item.find("enclosure")
        version = item.findtext(f"{{{SPARKLE_NS}}}version")
        if version is None and enclosure is not None:
            version = enclosure.get(f"{{{SPARKLE_NS}}}version")
        url = enclosure.get("url") if enclosure is not None else None
        sig = enclosure.get(f"{{{SPARKLE_NS}}}edSignature") if enclosure is not None else None
        items.append((version, url, sig))
    return items


def upload_files(release, appcast):
    """Files in `release` that the appcast points at (full archives, deltas,
    release notes), then the appcast itself, which goes up last."""
    root = ET.parse(appcast).getroot()
    names = set()
    for el in root.iter():
        if el.tag == "enclosure" and el.get("url"):
            names.add(el.get("url").rsplit("/", 1)[-1])
        if el.tag == f"{{{SPARKLE_NS}}}releaseNotesLink" and el.text:
            names.add(el.text.strip().rsplit("/", 1)[-1])
    return sorted(release / n for n in names if (release / n).is_file()) + [appcast]


def config_problems(config, info):
    feed, key = config.get("feed_url", ""), config.get("public_ed_key", "")
    errors = []
    if not feed or not key:
        errors.append("mac/updates.json needs feed_url and public_ed_key "
                      "(mac/release/updater_setup.py)")
        return errors
    problem = updater_setup.feed_problem(feed)
    if problem:
        errors.append(f"mac/updates.json: {problem}")
    if not updater_setup.valid_public_key(key):
        errors.append("mac/updates.json: public_ed_key is not a 32-byte base64 key")
    if info.get("SUFeedURL") != feed or info.get("SUPublicEDKey") != key:
        errors.append("the app's SUFeedURL / SUPublicEDKey differ from "
                      "mac/updates.json: rebuild (mac/package.sh) after setting them")
    try:
        if len(version_tuple(info.get("CFBundleVersion", ""))) != 3:
            errors.append(f"CFBundleVersion {info.get('CFBundleVersion')!r} is not "
                          "<build>.<patch>.<release> (mac/tools/set_bundle_version.py)")
    except ValueError as e:
        errors.append(str(e))
    return errors


def signature_problems(app):
    errors = []
    details = subprocess.run(["/usr/bin/codesign", "-dv", "--verbose=2", str(app)],
                             capture_output=True, text=True).stderr
    if "Authority=Developer ID Application:" not in details:
        errors.append("the app is not signed with a Developer ID Application "
                      "certificate (Sparkle needs every release signed by the same one)")
    if subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(app)],
                      capture_output=True).returncode != 0:
        errors.append("codesign --verify --deep --strict fails")
    if subprocess.run(["/usr/bin/xcrun", "stapler", "validate", str(app)],
                      capture_output=True).returncode != 0:
        errors.append("no stapled notarization ticket (mac/release/notarize.sh)")
    return errors


def keychain_public_key(bin_dir):
    out = subprocess.run([str(bin_dir / "generate_keys"), "--account", ACCOUNT, "-p"],
                         capture_output=True, text=True)
    return out.stdout.strip() if out.returncode == 0 else None


def key_args(ed_key_file):
    return ["--ed-key-file", str(ed_key_file)] if ed_key_file else ["--account", ACCOUNT]


def build_feed(app, release, info, feed_url, bin_dir, ed_key_file=None, notes=None):
    """Zip `app` into `release`, update the appcast, verify the new entry.
    Returns (archive path, appcast path)."""
    version = info["CFBundleVersion"]
    appcast = release / Path(urlparse(feed_url).path).name
    for old_version, _, _ in appcast_items(appcast):
        if old_version and not newer(version, old_version):
            raise ValueError(f"version {version} is not newer than {old_version} "
                             f"already in {appcast.name}: raise mac/version.json "
                             "'release' and rebuild")
    release.mkdir(parents=True, exist_ok=True)
    archive = release / f"Ramosus-{info['CFBundleShortVersionString']}-r{version.split('.')[-1]}.zip"
    if archive.exists():
        raise ValueError(f"{archive} already exists")
    subprocess.run(["/usr/bin/ditto", "-c", "-k", "--sequesterRsrc", "--keepParent",
                    str(app), str(archive)], check=True)
    if notes:
        shutil.copyfile(notes, archive.with_suffix(Path(notes).suffix))
    prefix = feed_url.rsplit("/", 1)[0] + "/"
    subprocess.run([str(bin_dir / "generate_appcast"), *key_args(ed_key_file),
                    "--download-url-prefix", prefix, "-o", str(appcast), str(release)],
                   check=True)
    entry = [i for i in appcast_items(appcast) if i[0] == version]
    if not entry:
        raise ValueError(f"generate_appcast wrote no entry for {version}")
    _, url, sig = entry[0]
    if url != prefix + archive.name:
        raise ValueError(f"entry points at {url!r}, expected {prefix + archive.name!r}")
    if not sig:
        raise ValueError("the new entry has no sparkle:edSignature")
    subprocess.run([str(bin_dir / "sign_update"), *key_args(ed_key_file), "--verify",
                    str(archive), sig], check=True, capture_output=True)
    return archive, appcast


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("app", type=Path)
    ap.add_argument("release", type=Path)
    ap.add_argument("--notes", type=Path, help="release notes (.md or .html)")
    ap.add_argument("--ed-key-file", type=Path)
    a = ap.parse_args(argv)

    config = updater_setup.load()
    with (a.app / "Contents/Info.plist").open("rb") as f:
        info = plistlib.load(f)
    bin_dir = updater_setup.sparkle_bin()
    errors = config_problems(config, info) + signature_problems(a.app)
    if not a.ed_key_file and not errors:
        if keychain_public_key(bin_dir) != config["public_ed_key"]:
            errors.append("the Keychain's Sparkle key (account 'ramosus') does not "
                          "match public_ed_key: updates would be refused")
    if errors:
        for e in errors:
            print(f"publish_update: {e}", file=sys.stderr)
        return 1
    try:
        archive, appcast = build_feed(a.app, a.release, info, config["feed_url"],
                                      bin_dir, a.ed_key_file, a.notes)
    except (ValueError, subprocess.CalledProcessError) as e:
        print(f"publish_update: {e}", file=sys.stderr)
        return 1
    prefix = config["feed_url"].rsplit("/", 1)[0] + "/"
    print(f"Ready: version {info['CFBundleVersion']} ({archive.name}).")
    print(f"Upload to {prefix}, appcast last (files already there may be skipped):")
    for path in upload_files(a.release, appcast):
        print(f"  {path}")
    print(f"Leave {a.release}/old_updates/ out of the upload.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
