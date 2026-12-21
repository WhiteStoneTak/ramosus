#!/usr/bin/env python3
"""Embeds Shields' filter-list snapshot into Ramosus.app.

  python3 mac/tools/embed_shields_lists.py <Ramosus.app>

Copies <vendor root>/../shields/current (made by
mac/tools/fetch_shields_lists.py), or $RAMOSUS_SHIELDS_LISTS, to
Contents/Resources/shields. The browser blocks with this snapshot from the
first launch and replaces it with newer lists it downloads itself
(docs/ramosus/SHIELDS_PLAN.md). Checks the snapshot first: its manifest, and
each list's SHA-256 against the manifest. Missing: says so, and the app runs
with Shields idle until its first list update.
"""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys


def snapshot_dir():
    explicit = os.environ.get("RAMOSUS_SHIELDS_LISTS")
    if explicit:
        return Path(explicit)
    root = os.environ.get("RAMOSUS_VENDOR_ROOT")
    if not root:
        return None
    return Path(root).resolve().parent / "shields" / "current"


def main():
    app = Path(sys.argv[1])
    source = snapshot_dir()
    dest = app / "Contents/Resources/shields"
    if source is None or not (source / "shields.json").is_file():
        print(f"embed_shields_lists: no snapshot ({source}); run "
              "mac/tools/fetch_shields_lists.py. Shields waits for its first "
              "list update.")
        return
    source = source.resolve()
    manifest = json.loads((source / "shields.json").read_text())
    for entry in manifest["lists"]:
        text = (source / entry["file"]).read_text()
        if hashlib.sha256(text.encode()).hexdigest() != entry["sha256"]:
            sys.exit(f"embed_shields_lists: {entry['file']} does not match "
                     "its manifest")
    if not (source / manifest["resources"]).is_file():
        sys.exit("embed_shields_lists: resources.json missing")
    if dest.exists():
        subprocess.run(["trash", str(dest)], check=True)
    subprocess.run(["/usr/bin/ditto", str(source), str(dest)], check=True)
    rules = sum(entry["rules"] for entry in manifest["lists"])
    print(f"embed_shields_lists: {manifest['version']}, "
          f"{len(manifest['lists'])} lists, {rules} rules")


if __name__ == "__main__":
    main()
