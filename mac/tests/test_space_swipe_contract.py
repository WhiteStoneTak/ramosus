"""Source-level contracts for Arc's two-finger swipe across the sidebar,
which switches Spaces (linux/ramosus/ramosus_space_swipe*.{h,cc}).

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v
"""
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def read(path):
    return (REPO / path).read_text()


class SpaceSwipeTest(unittest.TestCase):
    def test_every_window_gets_it(self):
        """Every normal window builds the sidebar bar; the swipe is attached
        there, so no window goes without it."""
        tab_list = read("linux/ramosus/ramosus_tab_list.cc")
        bar = tab_list[tab_list.index("CreateSidebarBar(BrowserWindowInterface* browser) {"):]
        bar = bar[:bar.index("\n}\n")]
        self.assertIn("AttachSpaceSwipe(bar.get(), browser);", bar)
        build = read("linux/ramosus/BUILD.gn")
        for name in ("ramosus_space_swipe.cc", "ramosus_space_swipe.h",
                     "ramosus_space_swipe_core.h"):
            self.assertIn(f'"{name}"', build)
        tests = read("linux/ramosus/tests/BUILD.gn")
        self.assertIn('":ramosus_space_swipe_tests"', tests)

    def test_only_over_the_sidebar(self):
        """A pre-target handler on the sidebar region only: a swipe over the
        page keeps going back and forward."""
        cc = read("linux/ramosus/ramosus_space_swipe.cc")
        self.assertIn("AsViewClass<VerticalTabStripRegionView>", cc)
        self.assertIn("region_->AddPreTargetHandler(this);", cc)
        self.assertIn("region_->RemovePreTargetHandler(this);", cc)
        self.assertNotIn("AddPreTargetHandler(this, ", cc)

    def test_switches_after_the_event_and_not_while_dragging(self):
        """Switching replaces the sidebar's tabs, maybe the view the event is
        going to: it is posted, never run inside the handler. A tab drag
        keeps its scrolls."""
        cc = read("linux/ramosus/ramosus_space_swipe.cc")
        handler = cc[cc.index("void OnScrollEvent("):cc.index("// views::ViewObserver:")]
        self.assertIn("PostTask(", handler)
        self.assertNotIn("SwitchSpaceBy(", handler)
        self.assertIn("TabDragController::IsActive()", handler)

    def test_same_feel_as_chromium(self):
        """Thresholds match Chromium's tab-group swipe on the same strip."""
        core = read("linux/ramosus/ramosus_space_swipe_core.h")
        self.assertIn("kAxisLock = 15.0f", core)
        self.assertIn("kSwitchDistance = 75.0f", core)
        self.assertIn("kResetSeconds = 0.3", core)


if __name__ == "__main__":
    unittest.main()
