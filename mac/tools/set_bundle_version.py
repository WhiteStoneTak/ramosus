#!/usr/bin/env python3
"""Gives Ramosus.app a version Sparkle can compare (docs/ramosus/UPDATER.md).

  python3 mac/tools/set_bundle_version.py <Ramosus.app>

Chromium writes CFBundleVersion as <build>.<patch> (e.g. 8103.78), so two
Ramosus releases on the same Chromium would look identical to Sparkle and
no update would be offered. This sets CFBundleVersion to
<build>.<patch>.<release>, with <release> from mac/version.json (or
$RAMOSUS_RELEASE). The Chromium version itself (CFBundleShortVersionString,
157.0.8103.78) is left alone: Chromium reads it, and it is what users know.

Idempotent: the build and patch always come from CFBundleShortVersionString.
Chromium never reads the outer app's CFBundleVersion (the framework path is
compiled in, chrome/app/chrome_exe_main_mac.cc).
"""
import json
import os
import plistlib
import sys
from pathlib import Path

MAC = Path(__file__).resolve().parents[1]


def release_number():
    raw = os.environ.get("RAMOSUS_RELEASE") or json.loads(
        (MAC / "version.json").read_text())["release"]
    release = int(raw)
    if release < 0:
        raise ValueError(f"release must be 0 or more (got {release})")
    return release


def bundle_version(short_version, release):
    """'157.0.8103.78', 3 -> '8103.78.3'."""
    parts = short_version.split(".")
    if len(parts) != 4 or not all(p.isdigit() for p in parts):
        raise ValueError(f"unexpected Chromium version {short_version!r}")
    return f"{parts[2]}.{parts[3]}.{release}"


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    plist = Path(argv[0]) / "Contents/Info.plist"
    with plist.open("rb") as f:
        info = plistlib.load(f)
    info["CFBundleVersion"] = bundle_version(info["CFBundleShortVersionString"],
                                             release_number())
    with plist.open("wb") as f:
        plistlib.dump(info, f)
    print(f"set_bundle_version: CFBundleVersion {info['CFBundleVersion']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
