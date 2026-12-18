#!/usr/bin/env python3
"""Check a built Ramosus.app for launch work it should not do (headless).

    python3 mac/tests/perf/waste_check.py path/to/Ramosus.app --root /tmp/waste

Starts the app with a fresh isolated profile and one local page, waits a few
seconds, and fails if any of these is there (docs/ramosus/PERFORMANCE.md):
  - a helper started with --start-stack-profiler   (patch ramosus-no-stack-profiler)
  - the Gemini component extension's worker         (patch ramosus-no-gemini-extension)
  - the omnibox's WebUI suggestion popup            (patch ramosus-omnibox-popup-on-focus)
No window appears, so it may run while someone uses the Mac.
"""
from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import perfkit  # noqa: E402
from driver import Fixture  # noqa: E402

GEMINI_EXTENSION = "chrome-extension://admccjkmockfdflocgggjfgdacdodkdf/"
OMNIBOX_POPUP = "chrome://omnibox-popup.top-chrome/"
PROFILER_SWITCH = "--start-stack-profiler"


def problems(targets: list[dict], child_commands: list[str]) -> list[str]:
    found = []
    urls = [t.get("url", "") for t in targets]
    if any(u.startswith(GEMINI_EXTENSION) for u in urls):
        found.append("the Gemini component extension runs")
    if any(u.startswith(OMNIBOX_POPUP) for u in urls):
        found.append("the omnibox popup WebUI was made at launch")
    profiled = [c for c in child_commands if PROFILER_SWITCH in c.split()]
    if profiled:
        found.append(f"{len(profiled)} helper(s) started with {PROFILER_SWITCH}")
    return found


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("app", help="Ramosus.app, optionally with flags: 'A.app::--flag'")
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--wait", type=float, default=8.0,
                        help="seconds after the page loads (the extension worker starts at launch)")
    args = parser.parse_args(argv)
    args.root.mkdir(parents=True, exist_ok=True)
    app, flags = perfkit.parse_variant(args.app)
    fixture = Fixture()
    inst = perfkit.Instance(app=app, root=args.root, name=f"waste-{int(time.time())}",
                            port=9790, headless=True, extra=flags)
    try:
        inst.start(fixture.url("page0"))
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline and "page0" not in {p.get("title") for p in inst.pages()}:
            time.sleep(0.1)
        time.sleep(args.wait)
        targets = inst.json("/json/list")
        kids = perfkit.descendants(inst.proc.pid, perfkit.process_table())
        commands = list(perfkit.command_lines(kids).values())
    finally:
        inst.quit()
        fixture.stop()
    found = problems(targets, commands)
    for p in found:
        print("FAIL", p)
    print("OK: none of the launch work Ramosus turns off" if not found else f"{len(found)} problem(s)")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
