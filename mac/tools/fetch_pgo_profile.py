#!/usr/bin/env python3
"""Fetch the PGO profile that Chromium names for a release build.

Official Chromium builds optimise with a profile recorded by Google's bots
(profile-guided optimisation, PGO). The source tarball carries only the Linux
profile; chrome/build/<target>.pgo.txt names the one for each other platform,
kept in Chromium's public bucket. ungoogled-chromium's macOS wrapper fetches
the same file when it clones the source.

The file is checked against the size and MD5 the bucket publishes for it, is
written next to the other profiles (a gzip-stored object is decompressed after
the check), and nothing else there is touched (unlike
tools/update_pgo_profiles.py, which deletes profiles it does not use).

    python3 mac/tools/fetch_pgo_profile.py --source <vendor>/build/src
    python3 mac/tools/fetch_pgo_profile.py --source <src> --check   # no download
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import re
import sys
import tempfile
import urllib.parse
import urllib.request
import zlib
from pathlib import Path

BUCKET = "chromium-optimization-profiles"
PREFIX = "pgo_profiles"
USER_AGENT = "ramosus-build/1"


def profile_name(source: Path, target: str) -> str:
    """The profile chrome/build/<target>.pgo.txt names."""
    name = (source / "chrome" / "build" / f"{target}.pgo.txt").read_text().strip()
    if not name.endswith(".profdata") or "/" in name or name.startswith("."):
        raise ValueError(f"unexpected profile name in {target}.pgo.txt: {name!r}")
    return name


# chrome-<target>-<branch>-<time>-<sha1 of the profile>-<sha1>.profdata: the
# name (from the hash-checked source tarball) carries the profile's own SHA-1.
_NAME = re.compile(r"chrome-[a-z0-9-]+?-\d+-\d+-(?P<sha1>[0-9a-f]{40})-[0-9a-f]{40}\.profdata")


def content_sha1(name: str) -> str | None:
    match = _NAME.fullmatch(name)
    return match.group("sha1") if match else None


def metadata_url(name: str) -> str:
    obj = urllib.parse.quote(f"{PREFIX}/{name}", safe="")
    return (f"https://storage.googleapis.com/storage/v1/b/{BUCKET}/o/{obj}"
            "?fields=name,size,md5Hash,contentEncoding")


def media_url(name: str) -> str:
    return f"https://storage.googleapis.com/{BUCKET}/{PREFIX}/{urllib.parse.quote(name)}"


def _open(url: str):
    # Accept-Encoding: gzip makes the bucket send the object as stored (its
    # size and MD5 are of those bytes) instead of decompressing it on the way.
    return urllib.request.urlopen(
        urllib.request.Request(url, headers={"User-Agent": USER_AGENT,
                                             "Accept-Encoding": "gzip"}),
        timeout=60)


def fetch_metadata(name: str, opener=_open) -> dict:
    with opener(metadata_url(name)) as response:
        meta = json.loads(response.read())
    if meta.get("name") != f"{PREFIX}/{name}":
        raise ValueError(f"bucket answered for {meta.get('name')!r}, not {name!r}")
    encoding = meta.get("contentEncoding", "")
    if encoding not in ("", "gzip"):
        raise ValueError(f"{name}: unexpected content encoding {encoding!r}")
    return {"size": int(meta["size"]), "md5": base64.b64decode(meta["md5Hash"]).hex(),
            "gzip": encoding == "gzip"}


def matches(path: Path, meta: dict) -> bool:
    """The stored object's digest is kept beside the profile once it is checked
    (a gzip-stored object is decompressed, so the profile itself differs)."""
    stamp = path.with_name(path.name + ".md5")
    if not path.is_file() or not stamp.is_file():
        return False
    return stamp.read_text().split() == [str(meta["size"]), meta["md5"]]


def download(name: str, destination: Path, meta: dict, opener=_open) -> None:
    """Download into a temporary file beside `destination`, check, then rename."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    fd, temp = tempfile.mkstemp(prefix=".fetch-", suffix=".part", dir=destination.parent)
    try:
        md5 = hashlib.md5()
        size = 0
        inflate = zlib.decompressobj(16 + zlib.MAX_WBITS) if meta["gzip"] else None
        with os.fdopen(fd, "wb") as out, opener(media_url(name)) as response:
            try:
                for block in iter(lambda: response.read(1 << 20), b""):
                    md5.update(block)
                    size += len(block)
                    out.write(inflate.decompress(block) if inflate else block)
                if inflate:
                    out.write(inflate.flush())
                    if not inflate.eof:
                        raise ValueError(f"{name}: gzip stream ends early")
            except zlib.error as e:
                raise ValueError(f"{name}: not the gzip data the bucket lists ({e})") from e
        if (size, md5.hexdigest()) != (meta["size"], meta["md5"]):
            raise ValueError(
                f"{name}: got {size} bytes md5 {md5.hexdigest()}, "
                f"bucket says {meta['size']} bytes md5 {meta['md5']}")
        expected = content_sha1(name)
        if expected:
            sha1 = hashlib.sha1()
            with open(temp, "rb") as f:
                for block in iter(lambda: f.read(1 << 20), b""):
                    sha1.update(block)
            if sha1.hexdigest() != expected:
                raise ValueError(f"{name}: profile SHA-1 {sha1.hexdigest()}, name says {expected}")
        os.chmod(temp, 0o644)
        os.replace(temp, destination)
        destination.with_name(destination.name + ".md5").write_text(
            f"{meta['size']} {meta['md5']}\n")
    finally:
        if os.path.exists(temp):
            os.unlink(temp)  # our own partial download, never a user file


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", required=True, type=Path, help="Chromium src directory")
    parser.add_argument("--target", default="mac-arm", help="mac-arm (default) or mac")
    parser.add_argument("--check", action="store_true",
                        help="only report whether the profile is present and intact")
    args = parser.parse_args(argv)

    name = profile_name(args.source, args.target)
    destination = args.source / "chrome" / "build" / "pgo_profiles" / name
    meta = fetch_metadata(name)
    if matches(destination, meta):
        print(f"PGO profile present: {destination} ({meta['size']} bytes, md5 {meta['md5']})")
        return 0
    if args.check:
        print(f"PGO profile missing or different: {destination}", file=sys.stderr)
        return 1
    print(f"Downloading {media_url(name)} ({meta['size']} bytes)")
    download(name, destination, meta)
    print(f"PGO profile verified: {destination} (md5 {meta['md5']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
