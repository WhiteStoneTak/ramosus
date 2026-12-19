"""The e2e driver never types into someone else's app, and --wait-idle runs
tests only while nobody uses the Mac (owner's rule, 2026-12-18)."""
import contextlib
import importlib.util
import io
import os
import re
import sys
import tempfile
import types
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests/e2e"))
import driver  # noqa: E402

spec = importlib.util.spec_from_file_location("e2e_run", ROOT / "tests/e2e/run.py")
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)


class KeysGoOnlyToTheTestBrowser(unittest.TestCase):
    def setUp(self):
        self.scripts = []
        self.saved = driver.osa
        driver.osa = lambda script, **kw: self.scripts.append(script) or ""
        self.app = driver.App.__new__(driver.App)
        self.app.proc = types.SimpleNamespace(pid=4242)
        self.saved_sleep = driver.time.sleep
        driver.time.sleep = lambda s: None

    def tearDown(self):
        driver.osa = self.saved
        driver.time.sleep = self.saved_sleep

    def guarded(self, script):
        return script.startswith('tell application "System Events"\nif (unix id of (first '
                                 'process whose frontmost is true)) is not 4242 then error')

    def test_key_and_type_check_the_frontmost_app_first(self):
        self.app.key("t", "command")
        self.app.key(".")
        self.app.type("a b")
        self.assertEqual(len(self.scripts), 5)
        for script in self.scripts:
            self.assertTrue(self.guarded(script), script)
        self.assertIn("key code 17 using {command down}", self.scripts[0])
        self.assertIn('keystroke "."', self.scripts[1])
        self.assertIn("key code 49", self.scripts[3])

    def test_no_other_unguarded_system_events_keys(self):
        for path in (ROOT / "tests/e2e").glob("*.py"):
            for line in path.read_text().splitlines():
                if re.search(r'System Events" to (keystroke|key code)', line):
                    self.fail(f"{path.name}: keys sent without the frontmost check: {line.strip()}")


class WaitIdleGate(unittest.TestCase):
    def run_gate(self, n, idles, screens=None):
        clock = iter(idles)
        screen = iter(screens) if screens is not None else None
        slept = []
        run.gate(n, 600, idle=lambda: next(clock), sleep=slept.append,
                 say=lambda *a, **k: None,
                 unavailable=(lambda: next(screen)) if screen else (lambda: None))
        return slept

    def test_first_test_waits_for_ten_quiet_minutes(self):
        slept = self.run_gate(0, [5, 300, 601])
        self.assertEqual(len(slept), 2)

    def test_next_test_goes_on_after_a_quiet_moment(self):
        self.assertEqual(self.run_gate(1, [3.0]), [3.0])

    def test_input_after_a_test_means_someone_is_back(self):
        slept = self.run_gate(1, [0.4, 0.5, 700])
        self.assertEqual(slept[0], 3.0)
        self.assertEqual(len(slept), 2)

    def test_a_locked_screen_is_waited_out(self):
        # Ten quiet minutes, but the owner locked the Mac when leaving: the
        # run waits until the screen can show windows again.
        slept = self.run_gate(0, [700, 760, 820], ["screen locked", "display asleep", None])
        self.assertEqual(slept, [30.0, 30.0])

    def test_next_test_waits_if_the_screen_locked_meanwhile(self):
        slept = self.run_gate(1, [3.0, 700, 760], ["screen locked", "screen locked", None])
        self.assertEqual(slept, [3.0, 30.0])

    def test_less_than_ten_minutes_is_refused(self):
        with self.assertRaises(SystemExit):
            sys.argv = ["run.py", "--wait-idle", "60", "--list"]
            run.main()


class LockedScreenRun(unittest.TestCase):
    """Without --wait-idle (as in ship_release.py's e2e stage) a locked screen
    stops the run before any test, instead of 31 failures that test nothing."""

    def setUp(self):
        self.saved = (sys.argv, run.discover, run.perfkit.screen_unavailable,
                      os.environ.get("RAMOSUS_E2E_ROOT"))
        self.root = tempfile.TemporaryDirectory()
        os.environ["RAMOSUS_E2E_ROOT"] = self.root.name
        self.ran = []
        run.discover = lambda: [("test_fake.test_one", lambda ctx: self.ran.append(ctx))]

    def tearDown(self):
        sys.argv, run.discover, run.perfkit.screen_unavailable, root = self.saved
        if root is None:
            os.environ.pop("RAMOSUS_E2E_ROOT", None)
        else:
            os.environ["RAMOSUS_E2E_ROOT"] = root
        self.root.cleanup()

    def test_a_locked_screen_stops_the_run_before_any_test(self):
        for why in ("screen locked", "display asleep"):
            run.perfkit.screen_unavailable = lambda: why
            sys.argv = ["run.py"]
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(run.main(), 2)
            self.assertIn(why, err.getvalue())
        self.assertEqual(self.ran, [])
        self.assertEqual(os.listdir(self.root.name), [])

    def test_listing_needs_no_screen(self):
        run.perfkit.screen_unavailable = lambda: self.fail("--list looked at the screen")
        sys.argv = ["run.py", "--list"]
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(run.main(), 0)
        self.assertEqual(out.getvalue().strip(), "test_fake.test_one")


if __name__ == "__main__":
    unittest.main()
