#!/usr/bin/env python3
"""Append new mac/patches/after-linux patches to an already verified tree.

The tree's manifest (build/mori-patches.sha256) records the digest of every
applied patch. A patch already applied is never rewritten: this only adds
after-linux patches newer than the recorded set, in order, and refuses if the
recorded manifest matches no prefix of the current patch list (an earlier
patch changed; use a fresh fetch tree then).

Each new patch is applied with `patch --forward`, or, when the tree already
contains exactly its changes (it was developed in this tree), recorded after
a reverse dry run proves that. Run through mac/tools/with-build-lock.py.

  python3 mac/tools/with-build-lock.py <root> \\
      python3 mac/tools/append-after-linux-patches.py <root>
"""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess


def digest(paths):
    return hashlib.sha256(b"".join(p.read_bytes() for p in paths)).hexdigest()


def patch_cmd(src, *extra):
    return ["patch", "-d", str(src), "-p1", "--batch", "--silent", *extra]


def dry_run(src, patch, *extra):
    result = subprocess.run(patch_cmd(src, "--dry-run", *extra),
                            input=patch.read_bytes(), capture_output=True)
    return result.returncode == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root", type=Path)
    parser.add_argument("--check", action="store_true",
                        help="report what would be appended; change nothing")
    args = parser.parse_args()
    args.root = args.root.resolve(strict=True)
    if not args.check and os.environ.get("RAMOSUS_LOCKED_ROOT") != str(args.root):
        raise SystemExit("Run through mac/tools/with-build-lock.py for this checkout.")
    repo = Path(__file__).resolve().parents[2]
    src = args.root / "build/src"
    linux = sorted((repo / "linux/patches").glob("*.patch"))
    after = sorted((repo / "mac/patches/after-linux").glob("*.patch"))
    rebrand = repo / "mac/tools/rebrand.py"
    marker = args.root / "build/mori-patches.sha256"
    recorded = marker.read_text().strip()

    applied = None
    for count in range(len(after), -1, -1):
        if digest(linux + after[:count] + [rebrand]) == recorded:
            applied = count
            break
    if applied is None:
        raise SystemExit("The recorded manifest matches no prefix of the current "
                         "patches. Use a fresh fetch tree; nothing changed.")
    new = after[applied:]
    if not new:
        print("All after-linux patches are recorded; nothing to do.")
        return
    plan = []
    for patch in new:
        if dry_run(src, patch, "--forward"):
            plan.append((patch, "apply"))
        elif dry_run(src, patch, "--reverse"):
            plan.append((patch, "already in the tree"))
        else:
            raise SystemExit(f"{patch.name} neither applies nor is present; nothing changed.")
    for patch, action in plan:
        print(f"{patch.name}: {action}")
    if args.check:
        return
    backup = marker.with_name(f"mori-patches.before-{new[0].stem}.sha256")
    backup.write_text(recorded + "\n")
    for patch, action in plan:
        if action == "apply":
            subprocess.run(patch_cmd(src, "--forward"), input=patch.read_bytes(),
                           check=True)
    marker.write_text(digest(linux + after + [rebrand]) + "\n")
    print("Recorded", ", ".join(p.name for p in new), "- previous manifest in", backup.name)


if __name__ == "__main__":
    main()
