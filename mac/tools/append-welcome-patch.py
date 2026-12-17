#!/usr/bin/env python3
"""Explicit, one-time append of welcome patch to an already verified mac tree.

No existing patch is rewritten. Refuses modified prior patch sets, concurrent
builds (caller must hold the normal build lock), and unexpected source context.
Use a fresh fetch tree instead for any other patch-set change.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import patch_set  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    args.root = args.root.resolve(strict=True)
    if os.environ.get("RAMOSUS_LOCKED_ROOT") != str(args.root):
        raise SystemExit("Run through mac/tools/with-build-lock.py for this checkout.")
    repo = Path(__file__).resolve().parents[2]
    patch = repo / "mac/patches/after-linux/0004-ramosus-welcome-before-browser.patch"
    files = patch_set.files(repo)
    digest = patch_set.digest
    marker = args.root / "build/mori-patches.sha256"
    before = digest([p for p in files if p != patch])
    after = digest(files)
    actual = marker.read_text().strip()
    if actual == after:
        print("Welcome patch already recorded; no changes.")
        return
    if actual != before:
        raise SystemExit("Prior patch manifest differs. Use a fresh fetch tree; nothing changed.")
    command = ["patch", "-d", str(args.root / "build/src"), "-p1", "--batch", "--forward"]
    subprocess.run(command + ["--dry-run"], input=patch.read_bytes(), check=True)
    backup = marker.with_name("mori-patches.before-welcome.sha256")
    if backup.exists() and backup.read_text().strip() != before:
        raise SystemExit("Unexpected backup manifest; nothing changed.")
    backup.write_text(before + "\n")
    subprocess.run(command, input=patch.read_bytes(), check=True)
    marker.write_text(after + "\n")
    print("Appended only 0004; previous manifest preserved in", backup)


if __name__ == "__main__":
    main()
