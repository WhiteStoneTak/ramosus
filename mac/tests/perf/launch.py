#!/usr/bin/env python3
"""Launch time, memory and idle cost of Ramosus.app builds, interleaved.

    python3 mac/tests/perf/launch.py --app A.app --app B.app --runs 5 \\
        --root /tmp/launch [--tabs 10] [--min-idle 600] [--json out.json]

An --app may carry flags: --app 'A.app::--disable-stack-profiler'.

Each run starts a fresh isolated profile with --tabs local pages (served on
127.0.0.1), and records:
  devtools_s   launch -> the browser process answers on its DevTools port
  window_s     launch -> its first window is on screen (by pid)
  loaded_s     launch -> every page has its title
  footprint    phys_footprint of the browser and all its helpers, --settle
               seconds after loading (Activity Monitor's "Memory"), by kind
  idle         CPU %, wakeups/s and instructions/s over --idle seconds with
               nobody touching it
  startup      Chromium's own startup histograms (ms from process creation),
               read through DevTools (Browser.getHistograms; nothing is sent)
  tab_switch   after the idle window, switch through the tabs --switch-rounds
               times and read Chromium's own tab-switch latency
               (Browser.Tabs.TotalSwitchDuration3: the switch -> the new tab's
               frame presented; mean exact, p50/p95 from its buckets). Headless
               runs present frames too, off screen: compare like with like.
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
from driver import CDP, Fixture  # noqa: E402

MB = 1 << 20
# Chromium's startup histograms (chrome/browser/metrics/startup_metric_utils),
# ms from the browser process's creation unless noted.
STARTUP_HISTOGRAMS = (
    "Startup.BrowserMessageLoopStartTime",
    "Startup.BrowserWindow.FirstPaint",
    "Startup.FirstWebContents.MainNavigationStart",
    "Startup.FirstWebContents.NonEmptyPaint3",
    "Startup.BrowserMessageLoopFirstIdle",
    "Startup.BrowserMainRunnerImplInitializeLongTime",  # a duration
    "Startup.BrowserMessageLoopStartHardFaultCount",    # page faults
)


def startup_histograms(inst) -> dict:
    ws = CDP(inst.json("/json/version")["webSocketDebuggerUrl"])
    try:
        found = ws.call("Browser.getHistograms", {"query": "Startup."})["histograms"]
    finally:
        ws.close()
    means = {h["name"]: h["sum"] / h["count"] for h in found if h.get("count")}
    return {name: means.get(name) for name in STARTUP_HISTOGRAMS}


SWITCH_HISTOGRAM = "Browser.Tabs.TotalSwitchDuration3"


def bucket_percentile(buckets: list[dict], q: float) -> int | None:
    """Upper bound (exclusive) of the bucket that holds the q-quantile sample."""
    total = sum(b["count"] for b in buckets)
    seen = 0
    for b in sorted(buckets, key=lambda b: b["low"]):
        seen += b["count"]
        if total and seen >= q * total:
            return b["high"]
    return None


def histogram(inst, name: str) -> dict | None:
    ws = CDP(inst.json("/json/version")["webSocketDebuggerUrl"])
    try:
        found = ws.call("Browser.getHistograms", {"query": name})["histograms"]
    finally:
        ws.close()
    for h in found:
        if h["name"] == name and h.get("count"):
            return {"count": h["count"], "mean_ms": round(h["sum"] / h["count"], 1),
                    "p50_ms": bucket_percentile(h["buckets"], 0.5),
                    "p95_ms": bucket_percentile(h["buckets"], 0.95)}
    return None


def tab_switches(inst, titles: set[str], rounds: int, pause: float = 0.3) -> dict | None:
    """Switch through the test tabs and read Chromium's own latency."""
    ids = [p["id"] for p in sorted(inst.pages(), key=lambda p: p.get("title", ""))
           if p.get("title") in titles]
    for _ in range(rounds):
        for target in ids:
            inst.activate(target)
            time.sleep(pause)
    time.sleep(1)
    return histogram(inst, SWITCH_HISTOGRAM)


def windows(tool: Path, pid: int) -> int:
    out = subprocess.run([str(tool), str(pid)], capture_output=True, text=True).stdout.strip()
    return int(out) if out.isdigit() else 0


def run_once(spec: str, root: Path, name: str, port: int, urls: list[str], titles: set[str],
             tool: Path | None, settle: float, idle: float, switch_rounds: int = 0) -> dict:
    app, flags = perfkit.parse_variant(spec)
    inst = perfkit.Instance(app=app, root=root, name=name, port=port, headless=tool is None,
                            extra=flags)
    result = {"app": spec, "name": name}
    try:
        # Headless Chromium takes one URL on the command line; the rest open
        # through DevTools there (windowed runs pass all, like a session).
        result["devtools_s"] = round(inst.start(*(urls[:1] if tool is None else urls)), 3)
        if tool is None:
            # After the first page has its title, so that Chromium's
            # first-page startup metrics are not abandoned by a new tab.
            first = sorted(titles)[0]
            while time.monotonic() - inst.started < 60:
                try:
                    if first in {p.get("title") for p in inst.pages()}:
                        break
                except Exception:
                    pass
                time.sleep(0.02)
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
        try:
            result["startup"] = startup_histograms(inst)
        except Exception as e:  # recorded once the first page has painted
            result["startup"] = {"error": str(e)}
        # What else runs: WebUI and extension targets (test profile only).
        result["other_targets"] = sorted(f"{t.get('type')} {t.get('url', '').split('?')[0]}"
                                         for t in inst.json("/json/list") if t.get("type") != "page")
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
        if switch_rounds:
            result["tab_switch"] = tab_switches(inst, titles, switch_rounds)
    finally:
        inst.quit()
    return result


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--app", action="append", required=True,
                        help="Ramosus.app, optionally with flags: 'A.app::--flag'")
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
    parser.add_argument("--switch-rounds", type=int, default=3,
                        help="times to switch through all tabs after the idle window (0: none)")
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
                                         say=lambda m: print(m, flush=True),
                                         screen=not args.headless)
                port += 1
                r = run_once(app, args.root, f"launch-{index}-{round_}", port, urls, set(names),
                             tool, args.settle, args.idle, args.switch_rounds)
                r["round"] = round_
                results.append(r)
                print(json.dumps(r), flush=True)
                if args.json:
                    args.json.write_text(json.dumps(results, indent=2) + "\n")
    finally:
        fixture.stop()

    print()
    for index, app in enumerate(args.app):
        mine = [r for r in results if r["app"] == app]
        print(f"[{index}] {app}")
        for key in ("devtools_s", "window_s", "loaded_s", "processes", "footprint_mb",
                    "idle_cpu_percent", "idle_wakeups_per_s", "idle_instructions_per_s"):
            s = perfkit.summary([r.get(key) for r in mine])
            print(f"    {key:24} median {s.get('median')}  min {s.get('min')}  max {s.get('max')}  n={s['n']}")
        for name in STARTUP_HISTOGRAMS:
            s = perfkit.summary([(r.get("startup") or {}).get(name) for r in mine])
            print(f"    {name:48} median {s.get('median')}  n={s['n']}")
        for key in ("mean_ms", "p50_ms", "p95_ms"):
            s = perfkit.summary([(r.get("tab_switch") or {}).get(key) for r in mine])
            if s["n"]:
                print(f"    tab switch {key:13} median {s.get('median')}  n={s['n']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
