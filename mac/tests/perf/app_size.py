#!/usr/bin/env python3
"""How big a Ramosus.app is, and where the bytes are. Launches nothing.

    python3 mac/tests/perf/app_size.py A.app [B.app ...] [--zip DIR] [--json out.json]

--zip DIR also makes the update archive the way the release does (ditto -c -k
--keepParent, as Sparkle unpacks it) in DIR and reports its size.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path


def tree_bytes(path: Path) -> int:
    """Apparent size of every regular file below `path` (links not followed)."""
    if path.is_symlink():
        return 0
    if path.is_file():
        return path.stat().st_size
    return sum(p.stat().st_size for p in path.rglob("*") if p.is_file() and not p.is_symlink())


def parse_segments(size_m: str) -> dict[str, int]:
    """`size -m` output -> {segment: bytes}."""
    return {m.group(1): int(m.group(2))
            for m in re.finditer(r"^Segment (\S+): (\d+)", size_m, re.M)}


def parse_symtab(otool_l: str) -> dict[str, int]:
    """Symbol counts from `otool -l` (LC_SYMTAB / LC_DYSYMTAB)."""
    out = {}
    for key in ("nsyms", "strsize", "nlocalsym", "nextdefsym", "nundefsym"):
        match = re.search(rf"^\s*{key} (\d+)", otool_l, re.M)
        if match:
            out[key] = int(match.group(1))
    return out


def framework_version_dir(app: Path) -> Path:
    versions = app / "Contents/Frameworks/Ramosus Framework.framework/Versions"
    found = [p for p in versions.iterdir() if p.is_dir() and not p.is_symlink()]
    if len(found) != 1:
        raise SystemExit(f"{app}: expected one framework version, found {found}")
    return found[0]


def report(app: Path, zip_dir: Path | None = None) -> dict:
    app = app.resolve()
    version = framework_version_dir(app)
    binary = version / "Ramosus Framework"
    size_m = subprocess.run(["size", "-m", str(binary)], capture_output=True, text=True, check=True).stdout
    otool = subprocess.run(["otool", "-l", str(binary)], capture_output=True, text=True, check=True).stdout
    resources = version / "Resources"
    locales = [p for p in resources.iterdir() if p.suffix == ".lproj"]
    out = {
        "app": str(app),
        "bundle_bytes": tree_bytes(app),
        "framework_binary_bytes": binary.stat().st_size,
        "segments": parse_segments(size_m),
        "symbols": parse_symtab(otool),
        "framework_resources_bytes": tree_bytes(resources),
        "locales": len(locales),
        "locales_bytes": sum(tree_bytes(p) for p in locales),
        "libraries_bytes": tree_bytes(version / "Libraries"),
        "helpers_bytes": tree_bytes(version / "Helpers"),
    }
    if zip_dir is not None:
        zip_dir.mkdir(parents=True, exist_ok=True)
        archive = zip_dir / f"{app.parent.name}-{app.name}.zip"
        if archive.exists():
            archive.unlink()  # our own scratch archive from an earlier run
        subprocess.run(["ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", str(app), str(archive)],
                       check=True)
        out["zip_bytes"] = archive.stat().st_size
    return out


def mb(n: int | None) -> str:
    return "-" if n is None else f"{n / 1e6:8.1f} MB"


def print_table(reports: list[dict]) -> None:
    rows = [("app bundle", "bundle_bytes"), ("framework binary", "framework_binary_bytes"),
            ("  __TEXT", ("segments", "__TEXT")), ("  __LINKEDIT", ("segments", "__LINKEDIT")),
            ("framework resources", "framework_resources_bytes"),
            ("  locales", "locales_bytes"), ("libraries", "libraries_bytes"),
            ("helpers", "helpers_bytes"), ("update zip", "zip_bytes")]
    for label, key in rows:
        cells = []
        for r in reports:
            value = r.get(key[0], {}).get(key[1]) if isinstance(key, tuple) else r.get(key)
            cells.append(mb(value))
        print(f"{label:22}" + "  ".join(cells))
    print(f"{'local symbols':22}" + "  ".join(f"{r['symbols'].get('nlocalsym', 0):11,d}" for r in reports))


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("apps", nargs="+", type=Path)
    parser.add_argument("--zip", type=Path, help="make and measure the update zip in this directory")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args(argv)
    reports = [report(app, args.zip) for app in args.apps]
    print_table(reports)
    if args.json:
        args.json.write_text(json.dumps(reports, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
