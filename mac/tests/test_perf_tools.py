"""The measurement tools in mac/tests/perf (pure parts; nothing is launched)."""
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "mac/tests/perf"))
import app_size  # noqa: E402
import perfkit  # noqa: E402
import speedometer  # noqa: E402

PS = """    1     0 /sbin/launchd
  500     1 /Applications/Ramosus.app/Contents/MacOS/Ramosus
  600   500 /x/Ramosus Helper (Renderer).app/Contents/MacOS/Ramosus Helper (Renderer)
  601   500 /x/Ramosus Helper (GPU).app/Contents/MacOS/Ramosus Helper (GPU)
  700   600 /bin/child of renderer
  800     1 /other/app
"""


class PerfKit(unittest.TestCase):
    def test_process_tree_is_the_instance_and_nothing_else(self):
        rows = perfkit.parse_ps(PS)
        self.assertEqual(sorted(perfkit.descendants(500, rows)), [500, 600, 601, 700])
        self.assertEqual(perfkit.descendants(800, rows), [800])
        self.assertIn((600, 500, "/x/Ramosus Helper (Renderer).app/Contents/MacOS/Ramosus Helper (Renderer)"), rows)

    def test_process_kinds(self):
        self.assertEqual(perfkit.kind_of("/a/Ramosus"), "browser")
        self.assertEqual(perfkit.kind_of("Helper --type=renderer --lang=en"), "renderer")
        self.assertEqual(perfkit.kind_of("Helper --type=gpu-process"), "gpu")
        self.assertEqual(perfkit.kind_of(
            "Helper --type=utility --utility-sub-type=network.mojom.NetworkService"), "utility:network")

    def test_usage_adds_and_subtracts(self):
        a = perfkit.Usage(cpu_ns=10, footprint=5, processes=1)
        b = perfkit.Usage(cpu_ns=3, footprint=2, processes=1)
        self.assertEqual((a + b).cpu_ns, 13)
        self.assertEqual((a + b).processes, 2)
        self.assertEqual((a - b).footprint, 3)

    def test_own_process_usage_is_readable(self):
        import os
        u = perfkit.usage_of(os.getpid())
        self.assertIsNotNone(u)
        self.assertGreater(u.footprint, 0)
        self.assertGreater(u.cpu_ns, 0)

    def test_summary(self):
        s = perfkit.summary([3, 1, None, 2])
        self.assertEqual((s["n"], s["median"], s["min"], s["max"]), (3, 2, 1, 3))
        self.assertEqual(perfkit.summary([None])["n"], 0)

    def test_window_tool_filters_by_pid_not_by_name(self):
        self.assertIn("kCGWindowOwnerPID", perfkit._WINDOWS_SWIFT)
        self.assertNotIn("kCGWindowOwnerName", perfkit._WINDOWS_SWIFT)


class AppSize(unittest.TestCase):
    def test_segments(self):
        text = ("Segment __TEXT: 259309568\n\tSection __text: 234771620\n"
                "Segment __LINKEDIT: 179929088\ntotal 455852032\n")
        self.assertEqual(app_size.parse_segments(text),
                         {"__TEXT": 259309568, "__LINKEDIT": 179929088})

    def test_symbol_counts(self):
        text = ("     cmd LC_SYMTAB\n nsyms 1301576\n strsize 160000\n"
                "            cmd LC_DYSYMTAB\n      nlocalsym 1298929\n     nextdefsym 2000\n")
        self.assertEqual(app_size.parse_symtab(text)["nlocalsym"], 1298929)
        self.assertEqual(app_size.parse_symtab(text)["nsyms"], 1301576)


class Speedometer(unittest.TestCase):
    def test_finished_only_on_the_summary_with_a_score(self):
        self.assertFalse(speedometer.finished({"hash": "", "state": "valid", "score": ""}))
        self.assertFalse(speedometer.finished({"hash": "#running", "score": "12"}))
        self.assertTrue(speedometer.finished({"hash": "#summary", "state": "valid", "score": "31.7"}))

    def test_score(self):
        self.assertEqual(speedometer.parse_score(" 31.71 "), 31.71)
        self.assertIsNone(speedometer.parse_score("Error"))

    def test_runs_wait_for_an_idle_mac_before_showing_windows(self):
        with self.assertRaises(SystemExit):
            speedometer.main(["--app", "x.app", "--root", "/nonexistent", "--windowed",
                              "--min-idle", "60"])


class QuietGateTest(unittest.TestCase):
    def wait(self, screen, screens):
        why = iter(screens)
        slept = []
        ok = perfkit.wait_until_quiet(600, 3.0, None, say=lambda m: None, screen=screen,
                                      idle=lambda: 700.0, load=lambda: 1.0,
                                      unavailable=lambda: next(why), sleep=slept.append)
        return ok, slept

    def test_windowed_runs_wait_for_an_unlocked_awake_screen(self):
        ok, slept = self.wait(True, ["screen locked", "display asleep", None])
        self.assertTrue(ok)
        self.assertEqual(slept, [15, 15])

    def test_headless_runs_do_not_look_at_the_screen(self):
        ok, slept = self.wait(False, [])
        self.assertTrue(ok)
        self.assertEqual(slept, [])


class TabSwitchTest(unittest.TestCase):
    def test_bucket_percentiles(self):
        import launch
        buckets = [{"low": 20, "high": 30, "count": 6}, {"low": 10, "high": 20, "count": 3},
                   {"low": 30, "high": 50, "count": 1}]
        self.assertEqual(launch.bucket_percentile(buckets, 0.3), 20)
        self.assertEqual(launch.bucket_percentile(buckets, 0.5), 30)
        self.assertEqual(launch.bucket_percentile(buckets, 0.95), 50)
        self.assertIsNone(launch.bucket_percentile([], 0.5))


class WasteCheckTest(unittest.TestCase):
    def test_finds_each_kind_of_waste(self):
        import waste_check
        targets = [{"url": "chrome://omnibox-popup.top-chrome/"},
                   {"url": "chrome-extension://admccjkmockfdflocgggjfgdacdodkdf/background.js"},
                   {"url": "http://127.0.0.1:1/page0.html"}]
        commands = ["/A/Ramosus Helper --type=gpu-process --start-stack-profiler",
                    "/A/Ramosus Helper (Renderer) --type=renderer"]
        self.assertEqual(len(waste_check.problems(targets, commands)), 3)
        self.assertEqual(waste_check.problems(targets[2:], commands[1:]), [])


class VariantTest(unittest.TestCase):
    def test_app_alone_and_with_flags(self):
        self.assertEqual(perfkit.parse_variant("/a/Ramosus.app"), (Path("/a/Ramosus.app"), []))
        self.assertEqual(
            perfkit.parse_variant("/a b/Ramosus.app::--disable-stack-profiler --disable-features=X,Y"),
            (Path("/a b/Ramosus.app"), ["--disable-stack-profiler", "--disable-features=X,Y"]))


if __name__ == "__main__":
    unittest.main()
