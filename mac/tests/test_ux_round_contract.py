"""Source-level contracts for the 2026-12-12 UX round (owner's list):
search engines, no "Mori" wording, the app's own icon, the empty window's
field, the last tab, the sidebar's drag-to-hide, and the two drag bugs.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v
"""
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC = REPO / "linux/ramosus"
AFTER = REPO / "mac/patches/after-linux"


def read(name):
    return (SRC / name).read_text()


def added(patch_name):
    """The lines a patch adds."""
    text = (AFTER / patch_name).read_text()
    return "\n".join(l[1:] for l in text.splitlines()
                     if l.startswith("+") and not l.startswith("+++"))


class SearchEnginesTest(unittest.TestCase):
    def test_the_five_in_order_google_first(self):
        header = read("ramosus_search_engines.h")
        labels = re.findall(r'\{u"([A-Za-z]+)", u"', header)
        self.assertEqual(labels, ["Google", "Bing", "DuckDuckGo", "Brave",
                                  "Perplexity"])
        for url in re.findall(r'"(https?://[^"]+)"', header):
            self.assertTrue(url.startswith("https://"), url)

    def test_google_is_default_once_only(self):
        """A new profile starts on Google; a later choice is never undone."""
        cc = read("ramosus_search_engines.cc")
        apply = cc[cc.index("void Apply(Profile* profile)"):]
        self.assertLess(apply.index("if (SearchEnginesSetUp(profile))"),
                        apply.index("SetUserSelectedDefaultSearchProvider"))
        self.assertIn("SetSearchEnginesSetUp(profile);", apply)
        self.assertIn("SetUpSearchEngines(browser->GetProfile())",
                      read("ramosus_tab_list.cc"))

    def test_settings_offers_exactly_them(self):
        settings = read("ramosus_settings.cc")
        self.assertIn("for (const SearchEngine& choice : kSearchEngines)", settings)
        self.assertNotIn("engines->GetTemplateURLs()", settings)


class WordingTest(unittest.TestCase):
    def test_no_mori_in_visible_text(self):
        """Ramosus's UI says Ramosus (the mori:// scheme is internal)."""
        for path in SRC.glob("*.cc"):
            for literal in re.findall(r'u"([^"]*)"', path.read_text()):
                if literal.startswith("mori://"):
                    continue
                self.assertNotRegex(literal.lower(), r"\bmori\b|mori-sync",
                                    f"{path.name}: {literal}")


class AppIconTest(unittest.TestCase):
    def test_about_and_empty_window_show_the_app_icon(self):
        self.assertIn("AppIconImage(28)", read("ramosus_settings.cc"))
        self.assertIn("AppIconImage(kLogoSize)", read("ramosus_new_tab.cc"))
        self.assertIn("NSApp.applicationIconImage", read("ramosus_app_icon_mac.mm"))


class EmptyWindowFieldTest(unittest.TestCase):
    def test_field_sits_where_the_command_bar_opens(self):
        new_tab = read("ramosus_new_tab.cc")
        field = new_tab[new_tab.index("gfx::Rect Field() const {"):]
        self.assertIn("CommandBarInputBounds(browser_view)", field[:600])
        bar = read("ramosus_command_bar.cc")
        update = bar[bar.index("void UpdateBounds() {"):]
        self.assertIn("CommandBarInputBounds(browser_view_)", update[:400])

    def test_one_field_at_a_time(self):
        new_tab = read("ramosus_new_tab.cc")
        self.assertIn("if (IsCommandBarShowing(browser_)) {", new_tab)
        bar = read("ramosus_command_bar.cc")
        self.assertEqual(bar.count("VisibilityCallbacks().Notify();"), 2)


class LastTabTest(unittest.TestCase):
    def test_closing_the_last_tab_keeps_the_window(self):
        patch = added("0011-ramosus-last-tab-keeps-window.patch")
        self.assertEqual(patch.count('"close-window-with-last-tab") != "always"'), 2)
        text = (AFTER / "0011-ramosus-last-tab-keeps-window.patch").read_text()
        self.assertIn("browser_tab_strip_model_delegate.cc", text)
        self.assertIn("tabs/tab_strip_model.cc", text)


class SidebarDragTest(unittest.TestCase):
    def test_narrow_hides_wide_shows_on_release(self):
        sidebar = read("ramosus_sidebar.cc")
        release = sidebar[sidebar.index("void OnMouseReleased(const ui::MouseEvent& event) override {\n    views::ResizeArea::OnMouseReleased"):]
        self.assertIn("CollapseOrExpandAfterDrag", release[:400])
        decide = sidebar[sidebar.index("void CollapseOrExpandAfterDrag(int moved)"):]
        decide = decide[:decide.index("\n  }\n")]
        self.assertIn("PostTask", decide)  # Never mid-drag (patch 0005).
        self.assertIn("kCollapseBelowWidth", decide)
        self.assertIn("kExpandAfterDrag", decide)


class DragBugsTest(unittest.TestCase):
    def test_dragging_every_tab_is_not_a_window_move(self):
        patch = added("0012-ramosus-sidebar-drag-keeps-window.patch")
        self.assertIn("mori::SidebarTabDragStaysInWindow", patch)
        self.assertIn("SidebarTabDragStaysInWindow", read("ramosus_tab_drop.h"))

    def test_a_dragged_release_is_not_a_title_bar_double_click(self):
        patch = added("0013-ramosus-drag-is-not-a-double-click.patch")
        self.assertIn("_lastLeftMouseDownInWindow = event.locationInWindow;", patch)
        self.assertIn("!movedSincePress", patch)


if __name__ == "__main__":
    unittest.main()
