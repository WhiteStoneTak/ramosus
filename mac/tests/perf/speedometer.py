#!/usr/bin/env python3
"""Speedometer 3.1 on one or more Ramosus.app builds, interleaved, headless.

    python3 mac/tests/perf/speedometer.py --app A.app --app B.app --runs 5 \\
        --root /tmp/speedo [--windowed] [--min-idle 600] [--max-load 3]

Each run starts a fresh isolated profile, opens Speedometer 3.1 from
browserbench.org with startAutomatically, waits for its score (the page's
#result-number once #summary is "valid"), then quits. Builds alternate within
each round, and the order flips every round, so drift (heat, background work)
lands on both. Before each run it waits until nobody has used the Mac for
--min-idle seconds and the load average is under --max-load (no build running).
Headless by default: no window appears. Scores are comparable only between
runs of the same mode on the same Mac.
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import perfkit  # noqa: E402

URL = "https://browserbench.org/Speedometer3.1/"
# When the last iteration ends, Speedometer shows #summary (location.hash) with
# #summary's class "valid" or "invalid" and the score in #result-number.
STATE = ("(() => { const s = document.getElementById('summary');"
         " const r = document.getElementById('result-number');"
         " const c = document.getElementById('confidence-number');"
         " return {hash: location.hash, state: s ? s.className : '',"
         " score: r ? r.textContent : '', delta: c ? c.textContent : ''}; })()")


def finished(state: dict) -> bool:
    return state.get("hash") == "#summary" and bool((state.get("score") or "").strip())


def parse_score(text: str) -> float | None:
    try:
        return float(text.strip())
    except (TypeError, ValueError):
        return None


def run_once(spec: str, root: Path, name: str, port: int, iterations: int,
             headless: bool, timeout: float) -> dict:
    app, flags = perfkit.parse_variant(spec)
    inst = perfkit.Instance(app=app, root=root, name=name, port=port, headless=headless,
                            extra=flags)
    try:
        inst.start("about:blank")
        url = f"{URL}?startAutomatically=true&iterationCount={iterations}"
        inst.navigate(url, match="about:blank")
        began = time.monotonic()
        state = {}
        while time.monotonic() - began < timeout:
            time.sleep(3)
            try:
                state = inst.evaluate(STATE, match="browserbench.org") or {}
            except Exception:
                continue
            if finished(state):
                break
        score = parse_score(state.get("score")) if finished(state) and state.get("state") == "valid" else None
        return {"app": spec, "name": name, "score": score, "delta": state.get("delta"),
                "state": state.get("state"), "seconds": round(time.monotonic() - began, 1)}
    finally:
        inst.quit()


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--app", action="append", required=True,
                        help="Ramosus.app, optionally with flags: 'A.app::--flag'")
    parser.add_argument("--root", type=Path, required=True, help="scratch directory for profiles and logs")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--iterations", type=int, default=10, help="Speedometer iterationCount")
    parser.add_argument("--windowed", action="store_true", help="show the window (owner away only)")
    parser.add_argument("--min-idle", type=float, default=0, help="seconds without keyboard/mouse input")
    parser.add_argument("--max-load", type=float, default=3.0, help="1-minute load average limit")
    parser.add_argument("--timeout", type=float, default=900)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args(argv)
    if args.windowed and args.min_idle < 600:
        parser.error("--windowed puts windows on screen: use --min-idle 600 or more")

    args.root.mkdir(parents=True, exist_ok=True)
    results = []
    port = 9810
    for round_ in range(args.runs):
        order = list(enumerate(args.app))
        if round_ % 2:
            order.reverse()
        for index, app in order:
            perfkit.wait_until_quiet(args.min_idle, args.max_load, None,
                                     say=lambda m: print(m, flush=True),
                                     screen=args.windowed)
            port += 1
            r = run_once(app, args.root, f"speedo-{index}-{round_}", port, args.iterations,
                         not args.windowed, args.timeout)
            r["round"] = round_
            results.append(r)
            print(json.dumps(r), flush=True)
            if args.json:
                args.json.write_text(json.dumps(results, indent=2) + "\n")

    print("\nSpeedometer 3.1 (" + ("windowed" if args.windowed else "headless") + ")")
    medians = []
    for index, app in enumerate(args.app):
        s = perfkit.summary([r["score"] for r in results if r["app"] == app])
        medians.append(s.get("median"))
        print(f"  [{index}] {app}: median {s.get('median')} min {s.get('min')} max {s.get('max')} n={s['n']}")
    if len(medians) == 2 and all(medians):
        print(f"  [1]/[0] = {medians[1] / medians[0]:.3f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
