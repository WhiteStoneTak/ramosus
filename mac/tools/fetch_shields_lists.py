#!/usr/bin/env python3
"""Downloads Shields' filter lists and builds its resources from uBlock Origin.

Reads mac/shields_lists.json. Writes a snapshot next to the vendor root,
<vendor root>/../shields/<YYYY-MM-DD>/, and points <...>/shields/current at it
when every list passed its checks (mac/tools/embed_shields_lists.py ships
`current` in the app):

  - each list downloads over HTTPS, is at most 16 MB, reads as a filter list
    (no HTML), and has at least its `min_rules` rules;
  - `!#include` lines (uBO's lists are split into parts) are fetched from the
    same directory and inlined, since the engine does not follow them;
  - uBlock Origin's source matches the pinned SHA-256 before its resources
    are converted (mac/tools/shields/assemble_resources.mjs, run with node).

  RAMOSUS_VENDOR_ROOT=/path/to/root python3 mac/tools/fetch_shields_lists.py
"""
import datetime
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import urllib.parse
import urllib.request

REPO = Path(__file__).resolve().parents[2]
MAX_BYTES = 16 * 1024 * 1024
USER_AGENT = "Ramosus-Shields-Fetch/1"


def fetch(url):
    if not url.startswith("https://"):
        raise SystemExit(f"Refusing a non-HTTPS list: {url}")
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read(MAX_BYTES + 1)
    if len(data) > MAX_BYTES:
        raise SystemExit(f"{url}: larger than {MAX_BYTES} bytes")
    return data


def rule_count(text):
    return sum(1 for line in text.splitlines()
               if line.strip() and not line.lstrip().startswith(("!", "[")))


def fetch_list(url, depth=0):
    text = fetch(url).decode("utf-8", errors="replace")
    head = text[:2048].lower()
    if "<html" in head or "<!doctype" in head:
        raise SystemExit(f"{url}: an HTML page, not a filter list")
    out = []
    for line in text.splitlines():
        if line.startswith("!#include ") and depth < 2:
            part = line[len("!#include "):].strip()
            part_url = urllib.parse.urljoin(url, part)
            if urllib.parse.urlsplit(part_url).netloc != urllib.parse.urlsplit(url).netloc:
                raise SystemExit(f"{url}: include from another host: {part}")
            out.append(f"! Included: {part}")
            out.append(fetch_list(part_url, depth + 1))
        else:
            out.append(line)
    return "\n".join(out)


def main():
    root = Path(os.environ.get("RAMOSUS_VENDOR_ROOT", "")).resolve()
    if not os.environ.get("RAMOSUS_VENDOR_ROOT") or not root.is_dir():
        raise SystemExit("Set RAMOSUS_VENDOR_ROOT to the vendor checkout.")
    config = json.loads((REPO / "mac/shields_lists.json").read_text())
    base = root.parent / "shields"
    snapshot = base / datetime.date.today().isoformat()
    if snapshot.exists():
        raise SystemExit(f"{snapshot} exists; trash it first to fetch again.")
    work = base / (snapshot.name + ".partial")
    if work.exists():
        raise SystemExit(f"{work} exists from an interrupted run; trash it first.")
    work.mkdir(parents=True)

    manifest = {"version": snapshot.name, "lists": [], "resources": "resources.json"}
    for entry in config["lists"]:
        text = fetch_list(entry["url"])
        rules = rule_count(text)
        if rules < entry["min_rules"]:
            raise SystemExit(f"{entry['id']}: {rules} rules, expected at least "
                             f"{entry['min_rules']}")
        name = entry["id"] + ".txt"
        (work / name).write_text(text)
        manifest["lists"].append({
            "id": entry["id"], "title": entry["title"], "file": name,
            "trusted": entry["trusted"], "url": entry["url"],
            "license": entry["license"], "rules": rules,
            "sha256": hashlib.sha256(text.encode()).hexdigest(),
        })
        print(f"{entry['id']}: {rules} rules")

    ubo = config["ublock_origin"]
    download = base / "download" / f"uBlock-{ubo['version']}.tar.gz"
    download.parent.mkdir(parents=True, exist_ok=True)
    if not download.exists():
        download.write_bytes(fetch(ubo["url"]))
    digest = hashlib.sha256(download.read_bytes()).hexdigest()
    if digest != ubo["sha256"]:
        raise SystemExit(f"uBlock Origin {ubo['version']}: sha256 {digest}, "
                         f"expected {ubo['sha256']}")
    source = base / "download" / f"uBlock-{ubo['version']}"
    if not source.exists():
        with tarfile.open(download) as archive:
            archive.extractall(source, filter="data")
    tree = next(source.iterdir())
    node = shutil.which("node")
    if not node:
        raise SystemExit("node is needed to read uBlock Origin's scriptlets.")
    subprocess.run([node, str(REPO / "mac/tools/shields/assemble_resources.mjs"),
                    str(tree), str(work / "resources.json")],
                   check=True, cwd=str(work))
    shutil.copy(tree / "LICENSE.txt", work / "LICENSE-uBlock-Origin-GPL-3.0.txt")
    manifest["ublock_origin"] = ubo["version"]
    # The manifest last: a snapshot with shields.json is a complete one.
    (work / "shields.json").write_text(json.dumps(manifest, indent=1) + "\n")
    work.rename(snapshot)
    current = base / "current"
    if current.is_symlink() or current.exists():
        current.unlink()
    current.symlink_to(snapshot.name)
    print(f"Shields lists: {snapshot} (current)")


if __name__ == "__main__":
    main()
