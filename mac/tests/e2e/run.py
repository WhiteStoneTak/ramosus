#!/usr/bin/env python3
"""Run the Ramosus macOS end-to-end tests.

    mac/tests/e2e/run.py                 # everything
    mac/tests/e2e/run.py -k spaces       # tests whose id contains "spaces"
    mac/tests/e2e/run.py --list
    RAMOSUS_APP=/path/to/Ramosus.app mac/tests/e2e/run.py

Each test gets a fresh run directory (profiles, logs, failure screenshots) under
$RAMOSUS_E2E_ROOT or the system temp dir. Exit status: 0 all passed, 1 a test
failed or errored. Results are also written to results.json in the run directory.
"""
import argparse
import importlib.util
import inspect
import json
import os
import shutil
import sys
import tempfile
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import driver  # noqa: E402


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
    args = parser.parse_args()
    tests = [(i, f) for i, f in discover() if not args.k or any(k in i for k in args.k)]
    if args.list:
        print("\n".join(i for i, _ in tests))
        return 0
    base = Path(os.environ.get("RAMOSUS_E2E_ROOT") or tempfile.gettempdir()) / f"ramosus-e2e-{time.strftime('%Y%m%d-%H%M%S')}"
    base.mkdir(parents=True)
    results = []
    failed = 0
    for n, (test_id, fn) in enumerate(tests):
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
