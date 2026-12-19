#!/usr/bin/env python3
"""Run the Ramosus macOS end-to-end tests.

    mac/tests/e2e/run.py                 # everything
    mac/tests/e2e/run.py -k spaces       # tests whose id contains "spaces"
    mac/tests/e2e/run.py --list
    RAMOSUS_APP=/path/to/Ramosus.app mac/tests/e2e/run.py
    mac/tests/e2e/run.py --wait-idle 600 # start (and go on) only while nobody uses the Mac

Each test gets a fresh run directory (profiles, logs, failure screenshots) under
$RAMOSUS_E2E_ROOT or the system temp dir. Exit status: 0 all passed, 1 a test
failed or errored, 2 nothing ran because the screen was locked or the display
asleep (only without --wait-idle, which waits for the screen instead). Results
are also written to results.json in the run directory.
"""
import argparse
import importlib.util
import inspect
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "perf"))
import driver  # noqa: E402
import perfkit  # noqa: E402  (screen_unavailable)


class Context:
    def __init__(self, root: Path, port_base: int):
        self.root = root
        self.fixture = driver.Fixture()
        self._apps: list[driver.App] = []
        self._port = port_base

    def app(self, name: str = "profile") -> driver.App:
        self._port += 1
        app = driver.App(self.root, name, self._port)
        self._apps.append(app)
        return app

    def teardown(self):
        for app in self._apps:
            try:
                app.quit()
                app.kill()
            except Exception:
                pass
        self.fixture.stop()


def check_failures(ctx) -> list[str]:
    found = []
    for app in ctx._apps:
        try:
            text = Path(app.log).read_text(errors="replace")
        except OSError:
            continue
        found += [l.strip() for l in text.splitlines() if "Check failed" in l or "DUMP_WILL_BE_CHECK" in l]
    return found


def hid_idle_seconds() -> float:
    """Seconds since the last keyboard or mouse input on this Mac."""
    out = subprocess.run(["ioreg", "-c", "IOHIDSystem"], capture_output=True, text=True).stdout
    m = re.search(r'"HIDIdleTime" = (\d+)', out)
    return int(m.group(1)) / 1e9 if m else 0.0


def wait_for_idle(seconds: float, idle=hid_idle_seconds, sleep=time.sleep, say=print,
                  unavailable=perfkit.screen_unavailable):
    """Until nobody has used the Mac for `seconds` and its screen can show the
    test windows: System Events sees no windows behind the lock screen, and a
    sleeping display presents nothing."""
    told = set()
    while True:
        now = idle()
        why = unavailable() if now >= seconds else None
        if now >= seconds and why is None:
            return
        if why not in told:
            say(f"waiting: {why}" if why else
                f"waiting until nobody has used the Mac for {seconds:.0f} s (now {now:.0f} s)",
                flush=True)
            told.add(why)
        sleep(30.0 if why else min(30.0, max(1.0, seconds - now)))


def gate(n: int, seconds: float, idle=hid_idle_seconds, sleep=time.sleep, say=print,
         unavailable=perfkit.screen_unavailable):
    """Before test n with --wait-idle: the first waits for `seconds` without
    input. The tests' own keys and clicks may restart that clock, so later
    ones look at a quiet moment after the previous test instead: input during
    it is someone at the Mac, and the run waits for them to leave again. Every
    test also waits while the screen is locked or the display asleep."""
    if n == 0:
        wait_for_idle(seconds, idle, sleep, say, unavailable)
        return
    sleep(3.0)
    if idle() < 2.5 or unavailable():
        wait_for_idle(seconds, idle, sleep, say, unavailable)


def discover():
    tests = []
    for path in sorted(HERE.glob("test_*.py")):
        spec = importlib.util.spec_from_file_location(path.stem, path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        for name, fn in inspect.getmembers(module, inspect.isfunction):
            if name.startswith("test_"):
                tests.append((f"{path.stem}.{name}", fn))
    return tests


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("-k", action="append", default=[], help="substring of the test id (OR)")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--wait-idle", type=float, default=0, metavar="SECONDS",
                        help="run only while nobody has used the Mac for SECONDS (600 or more)")
    args = parser.parse_args()
    if 0 < args.wait_idle < 600:
        parser.error("--wait-idle: 600 seconds or more")
    tests = [(i, f) for i, f in discover() if not args.k or any(k in i for k in args.k)]
    if args.list:
        print("\n".join(i for i, _ in tests))
        return 0
    # Behind the lock screen System Events sees no windows, so every test
    # would fail without testing anything (31 of 32 on 2026-12-18).
    why = None if args.wait_idle else perfkit.screen_unavailable()
    if why:
        print(f"run.py: {why}. The tests need an unlocked screen with the display on: "
              "unlock it and run again, or wait for it with --wait-idle 600.", file=sys.stderr)
        return 2
    base = Path(os.environ.get("RAMOSUS_E2E_ROOT") or tempfile.gettempdir()) / f"ramosus-e2e-{time.strftime('%Y%m%d-%H%M%S')}"
    base.mkdir(parents=True)
    results = []
    failed = 0
    for n, (test_id, fn) in enumerate(tests):
        if args.wait_idle:
            gate(n, args.wait_idle)
        root = base / test_id
        root.mkdir()
        ctx = Context(root, 9400 + n * 5)
        start = time.time()
        verdict, detail = "PASS", ""
        try:
            fn(ctx)
        except driver.DriverError as e:
            verdict, detail = "ERROR", str(e)
        except AssertionError as e:
            verdict, detail = "FAIL", str(e) or traceback.format_exc(limit=2)
        except Exception:
            verdict, detail = "FAIL", traceback.format_exc(limit=4)
        # A failed CHECK that release builds only log (base/check.cc, patch
        # after-linux/0021) is still a bug: fail the test and show it.
        if verdict == "PASS":
            checks = check_failures(ctx)
            if checks:
                verdict, detail = "FAIL", "browser logged: " + " | ".join(checks[:3])
        if verdict != "PASS":
            failed += 1
            for app in ctx._apps:
                try:
                    app.screenshot(root / f"failure-{app.profile.name}.png")
                except Exception:
                    pass
        ctx.teardown()
        results.append({"id": test_id, "verdict": verdict, "seconds": round(time.time() - start, 1), "detail": detail})
        print(f"{verdict:5} {test_id} ({results[-1]['seconds']}s)" + (f"\n      {detail}" if detail else ""), flush=True)
    (base / "results.json").write_text(json.dumps(results, indent=1))
    print(f"\n{len(tests) - failed}/{len(tests)} passed; run directory {base}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
