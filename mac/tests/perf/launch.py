#!/usr/bin/env python3
"""Launch time, memory and idle cost of Ramosus.app builds, interleaved.

    python3 mac/tests/perf/launch.py --app A.app --app B.app --runs 5 \\
        --root /tmp/launch [--tabs 10] [--min-idle 600] [--json out.json]

Each run starts a fresh isolated profile with --tabs local pages (served on
127.0.0.1), and records:
  devtools_s   launch -> the browser process answers on its DevTools port
  window_s     launch -> its first window is on screen (by pid)
  loaded_s     launch -> every page has its title
  footprint    phys_footprint of the browser and all its helpers, --settle
               seconds after loading (Activity Monitor's "Memory"), by kind
  idle         CPU %, wakeups/s and instructions/s over --idle seconds with
               nobody touching it
Windows appear on screen, so every run first waits until nobody has used the
Mac for --min-idle seconds (at least 600) and the load is low. Builds alternate
within a round and the order flips every round.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import perfkit  # noqa: E402
from driver import Fixture  # noqa: E402

MB = 1 << 20


def windows(tool: Path, pid: int) -> int:
    out = subprocess.run([str(tool), str(pid)], capture_output=True, text=True).stdout.strip()
    return int(out) if out.isdigit() else 0


def run_once(app: Path, root: Path, name: str, port: int, urls: list[str], titles: set[str],
             tool: Path | None, settle: float, idle: float) -> dict:
    inst = perfkit.Instance(app=app, root=root, name=name, port=port, headless=tool is None)
    result = {"app": str(app), "name": name}
    try:
        # Headless Chromium takes one URL on the command line; the rest open
        # through DevTools there (windowed runs pass all, like a session).
        result["devtools_s"] = round(inst.start(*(urls[:1] if tool is None else urls)), 3)
        if tool is None:
            for url in urls[1:]:
                inst.open_tab(url)
        window_s = loaded_s = None
        while time.monotonic() - inst.started < 60 and (loaded_s is None or
                                                        (tool and window_s is None)):
            if tool and window_s is None and windows(tool, inst.proc.pid) >= 1:
                window_s = time.monotonic() - inst.started
            if loaded_s is None:
                try:
                    if titles <= {p.get("title") for p in inst.pages()}:
                        loaded_s = time.monotonic() - inst.started
                except Exception:
                    pass
            time.sleep(0.02)
        result["window_s"] = round(window_s, 3) if window_s else None
        result["loaded_s"] = round(loaded_s, 3) if loaded_s else None

        time.sleep(settle)
        total, by_kind = perfkit.instance_usage(inst.proc.pid)
        result["processes"] = total.processes
        result["footprint_mb"] = round(total.footprint / MB, 1)
        result["footprint_by_kind_mb"] = {k: round(u.footprint / MB, 1) for k, u in sorted(by_kind.items())}
        result["processes_by_kind"] = {k: u.processes for k, u in sorted(by_kind.items())}

        before, _ = perfkit.instance_usage(inst.proc.pid)
        t0 = time.monotonic()
        time.sleep(idle)
        after, _ = perfkit.instance_usage(inst.proc.pid)
        span = time.monotonic() - t0
        delta = after - before
        result["idle_cpu_percent"] = round(100 * delta.cpu_ns / 1e9 / span, 3)
        # Package idle wakeups stay 0 on Apple Silicon; interrupt wakeups count.
        result["idle_wakeups_per_s"] = round((delta.idle_wakeups + delta.interrupt_wakeups) / span, 1)
        result["idle_instructions_per_s"] = round(delta.instructions / span)
    finally:
        inst.quit()
    return result


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--app", action="append", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--tabs", type=int, default=10)
    parser.add_argument("--settle", type=float, default=20)
    parser.add_argument("--idle", type=float, default=30)
    parser.add_argument("--min-idle", type=float, default=600,
                        help="seconds without keyboard/mouse input before each run (>= 600)")
    parser.add_argument("--max-load", type=float, default=3.0)
    parser.add_argument("--headless", action="store_true",
                        help="no window (window_s is not measured); --min-idle may be 0")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args(argv)
    if not args.headless and args.min_idle < 600:
        parser.error("windows appear on screen: --min-idle must be 600 or more")

    args.root.mkdir(parents=True, exist_ok=True)
    tool = None if args.headless else perfkit.window_counter(args.root)
    fixture = Fixture()
    names = [f"page{i}" for i in range(args.tabs)]
    urls = [fixture.url(n) for n in names]
    results = []
    port = 9860
    try:
        for round_ in range(args.runs):
            order = list(enumerate(args.app))
            if round_ % 2:
                order.reverse()
            for index, app in order:
                perfkit.wait_until_quiet(args.min_idle, args.max_load, None,
                                         say=lambda m: print(m, flush=True))
                port += 1
                r = run_once(app, args.root, f"launch-{index}-{round_}", port, urls, set(names),
                             tool, args.settle, args.idle)
                r["round"] = round_
                results.append(r)
                print(json.dumps(r), flush=True)
                if args.json:
                    args.json.write_text(json.dumps(results, indent=2) + "\n")
    finally:
        fixture.stop()

    print()
    for index, app in enumerate(args.app):
        mine = [r for r in results if r["app"] == str(app)]
        print(f"[{index}] {app}")
        for key in ("devtools_s", "window_s", "loaded_s", "processes", "footprint_mb",
                    "idle_cpu_percent", "idle_wakeups_per_s", "idle_instructions_per_s"):
            s = perfkit.summary([r.get(key) for r in mine])
            print(f"    {key:24} median {s.get('median')}  min {s.get('min')}  max {s.get('max')}  n={s['n']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
