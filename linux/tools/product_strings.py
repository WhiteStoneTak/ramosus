#!/usr/bin/env python3
"""Put the product name into Chromium's user-visible strings, by rule.

Replaces what was linux/patches/0023-ramosus-name-in-strings.patch: instead of
1,100 diff hunks that break whenever Chromium edits a nearby line, a list of
message ids (product_strings.json) and one rule. In each listed message, the
words "Chrome" and "Chromium" become the product name, except where they name
something that is not the browser:

  Google Chrome (text for Google-branded builds only), Chrome Web Store,
  Chrome Apps, Chrome for Testing, Chrome extension(s), and the "Chromium"
  link to the open-source project (END_LINK_CHROMIUM).

"texts" in the JSON gives a whole new text for the few messages the rule
cannot express ("{name}" is the product name).

A message Chromium has removed or renamed is reported, not an error: its text
is no longer shown. New Chromium messages are not covered until listed.
Idempotent.

  product_strings.py <src> [--name Ramosus] [--strict]
"""
import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
MANIFEST = HERE / "product_strings.json"

MESSAGE = re.compile(
    r'(<message\s+name\s*=\s*"([A-Z0-9_]+)"(?:"[^"]*"|[^>"])*>)(.*?)(</message>)', re.S)
PRODUCT = re.compile(
    r'(?<!Google )\bChrom(?:e|ium)\b'
    r'(?! Web Store| Apps\b| for Testing| extension\b)'
    r'(?!<ph name="END_LINK_CHROMIUM)')


def rename(body, name, text=None):
    if text is None:
        return PRODUCT.sub(name, body)
    # Keep the message's own leading and trailing whitespace (indentation).
    lead = body[:len(body) - len(body.lstrip())]
    trail = body[len(body.rstrip()):]
    return lead + text.replace("{name}", name) + trail


def apply_file(path, ids, texts, name):
    """Returns (new text, ids not found)."""
    source = path.read_text(encoding="utf-8")
    wanted = set(ids)
    found = set()

    def sub(m):
        mid = m.group(2)
        if mid not in wanted:
            return m.group(0)
        found.add(mid)
        return m.group(1) + rename(m.group(3), name, texts.get(mid)) + m.group(4)

    return MESSAGE.sub(sub, source), sorted(wanted - found)


def apply(src, name="Ramosus", manifest=MANIFEST):
    """Rewrites the listed messages under src. Returns a report dict."""
    data = json.loads(Path(manifest).read_text(encoding="utf-8"))
    texts = data.get("texts", {})
    report = {"files_changed": 0, "missing_files": [], "missing_messages": []}
    for rel, ids in sorted(data["messages"].items()):
        path = Path(src) / rel
        if not path.is_file():
            report["missing_files"].append(rel)
            continue
        new, missing = apply_file(path, ids, texts, name)
        report["missing_messages"] += ["%s %s" % (rel, m) for m in missing]
        if new != path.read_text(encoding="utf-8"):
            path.write_text(new, encoding="utf-8")
            report["files_changed"] += 1
    return report


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src", type=Path)
    ap.add_argument("--name", default="Ramosus")
    ap.add_argument("--strict", action="store_true",
                    help="exit 1 if a listed file or message is missing")
    args = ap.parse_args(argv)
    r = apply(args.src, args.name)
    print("product strings: %d files changed, %d files and %d messages not found"
          % (r["files_changed"], len(r["missing_files"]), len(r["missing_messages"])))
    for item in r["missing_files"] + r["missing_messages"]:
        print("  not found: " + item)
    if args.strict and (r["missing_files"] or r["missing_messages"]):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
