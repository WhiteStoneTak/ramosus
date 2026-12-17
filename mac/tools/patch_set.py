#!/usr/bin/env python3
"""What a macOS Chromium tree is changed by, in order, and its digest.

mac/build.sh applies linux/patches/*.patch, then mac/patches/after-linux/*.patch,
then the rewrite scripts (rebrand.py, which runs product_strings.py). The digest
of all of them is the tree's manifest (build/mori-patches.sha256): a tree whose
manifest differs was made from a different set and needs a fresh fetch.

  patch_set.py --digest     print the digest of the current set
"""
import hashlib
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def linux_patches(repo=REPO):
    return sorted((repo / "linux/patches").glob("*.patch"))


def after_linux_patches(repo=REPO):
    return sorted((repo / "mac/patches/after-linux").glob("*.patch"))


def rewriters(repo=REPO):
    """Applied after every patch; a change to any of them changes the tree."""
    return [repo / "mac/tools/rebrand.py",
            repo / "linux/tools/product_strings.py",
            repo / "linux/tools/product_strings.json"]


def files(repo=REPO):
    return linux_patches(repo) + after_linux_patches(repo) + rewriters(repo)


def digest(paths):
    return hashlib.sha256(b"".join(Path(p).read_bytes() for p in paths)).hexdigest()


if __name__ == "__main__":
    if sys.argv[1:] != ["--digest"]:
        sys.exit(__doc__)
    print(digest(files()))
