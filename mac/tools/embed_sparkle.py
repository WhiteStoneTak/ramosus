#!/usr/bin/env python3
"""Embeds Sparkle (in-app updates, docs/ramosus/UPDATER.md) into Ramosus.app.

  python3 mac/tools/embed_sparkle.py <Ramosus.app>

Copies the pinned Sparkle.framework (mac/vendor.json, fetched by
mac/fetch-sparkle.sh) to Contents/Frameworks and writes the update feed and
its public EdDSA key from mac/updates.json into Info.plist. With either one
empty, the keys are removed and the app shows no updater (the framework is
still embedded, unused). Signing is left to the caller: brand-app.sh re-signs
ad hoc, mac/release/sign.sh signs Sparkle's parts inside out.

Where Sparkle is: $RAMOSUS_SPARKLE_FRAMEWORK, else
<vendor root>/../sparkle/<version>/x/Sparkle.framework. Missing: says so and
leaves the app without an updater.
"""
import json
import os
import plistlib
import shutil
import subprocess
import sys
from pathlib import Path

MAC = Path(__file__).resolve().parents[1]


def sparkle_framework(version):
    explicit = os.environ.get("RAMOSUS_SPARKLE_FRAMEWORK")
    if explicit:
        return Path(explicit)
    root = os.environ.get("RAMOSUS_VENDOR_ROOT")
    if not root:
        return None
    return Path(root).resolve().parent / "sparkle" / version / "x" / "Sparkle.framework"


def main():
    app = Path(sys.argv[1])
    plist_path = app / "Contents/Info.plist"
    vendor = json.loads((MAC / "vendor.json").read_text())
    config = json.loads((MAC / "updates.json").read_text())
    framework = sparkle_framework(vendor["sparkle_version"])
    with plist_path.open("rb") as f:
        info = plistlib.load(f)

    feed = config.get("feed_url", "").strip()
    key = config.get("public_ed_key", "").strip()
    if feed and not (feed.startswith("https://") or
                     feed.startswith("http://127.0.0.1:") or
                     feed.startswith("http://localhost:")):
        sys.exit(f"updates.json: feed_url must be https:// (got {feed!r})")

    if framework is None or not framework.is_dir():
        print(f"embed_sparkle: no Sparkle.framework ({framework}); "
              "run mac/fetch-sparkle.sh. The app has no updater.")
        feed = key = ""
    else:
        dest = app / "Contents/Frameworks/Sparkle.framework"
        if dest.exists():
            subprocess.run(["trash", str(dest)], check=True)
        subprocess.run(["/usr/bin/ditto", str(framework), str(dest)], check=True)
        # Its license ships with it (THIRD_PARTY_NOTICES.md).
        shutil.copyfile(MAC / "third_party/sparkle/LICENSE",
                        app / "Contents/Resources/Sparkle-LICENSE.txt")

    for name in ("SUFeedURL", "SUPublicEDKey"):
        info.pop(name, None)
    if feed and key:
        info["SUFeedURL"] = feed
        info["SUPublicEDKey"] = key
        print(f"embed_sparkle: updates from {feed}")
    else:
        print("embed_sparkle: no feed configured (mac/updates.json); updater off")
    with plist_path.open("wb") as f:
        plistlib.dump(info, f)


if __name__ == "__main__":
    main()
