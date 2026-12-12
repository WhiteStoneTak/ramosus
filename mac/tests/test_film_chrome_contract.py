"""Source-level contracts for the film chrome (docs/ramosus/FILM_CHROME.md);
no browser or build checkout needed.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v

Several of these guard mistakes that compile and run silently: a Lucide name
that isn't in the generated table falls back to a circle, the assistant could
creep back through a menu or shortcut, and the sidebar drag must never request
a collapse again (that tore the drag down).
"""
from pathlib import Path
import re
import unittest


REPO = Path(__file__).resolve().parents[2]
MORI = REPO / "linux/ramosus"
PATCH = REPO / "mac/patches/after-linux/0005-ramosus-film-sidebar.patch"


def read(name):
    return (MORI / name).read_text()


def mori_sources():
    return {p.name: p.read_text() for p in MORI.glob("mori_*") if p.suffix in (".cc", ".h", ".mm")}


def code(source):
    """`source` without comments or string literals."""
    source = re.sub(r"//[^\n]*|/\*[\s\S]*?\*/", " ", source)
    return re.sub(r'u?"(?:\\.|[^"\\])*"', '""', source)


class LucideTest(unittest.TestCase):
    def test_every_named_icon_is_generated(self):
        table = set(re.findall(r'\{"([a-z0-9-]+)", k', read("ramosus_lucide_icons.inc")))
        used = set()
        for name, text in mori_sources().items():
            used |= set(re.findall(r'LucideIcon\("([a-z0-9-]+)"\)', text))
            used |= set(re.findall(r'PaintIcon\(canvas, "([a-z0-9-]+)"', text))
            used |= set(re.findall(r'PaintMorphIcon\(canvas, "([a-z0-9-]+)"', text))
            used |= set(re.findall(r'\bIcon\("([a-z0-9-]+)"\)', text))
            used |= set(re.findall(r'ShowToast\([^;]*?"([a-z0-9-]+)"\);', text, re.S))
            # Menus, commands and Settings name their icons beside a label.
            used |= set(re.findall(r'Item\(u"[^"]*",\s*"([a-z0-9-]+)"', text))
            used |= set(re.findall(r'command\(u"[^"]*",\s*u"[^"]*",\s*"([a-z0-9-]+)"', text))
            used |= set(re.findall(r'\{u"[^"]*", "([a-z0-9-]+)"\}', text))
            used |= set(re.findall(r'Category::k\w+, u"[^"]*", "([a-z0-9-]+)"\}', text))
        missing = sorted(used - table)
        self.assertEqual(missing, [], f"not in ramosus_lucide_icons.inc: {missing}")

    def test_licence_is_recorded(self):
        notices = (REPO / "THIRD_PARTY_NOTICES.md").read_text()
        self.assertIn("Lucide", notices)
        self.assertIn("ISC License", notices)
        self.assertIn("Cole Bemis", notices)


class NoAssistantTest(unittest.TestCase):
    def test_assistant_and_codex_sources_are_gone(self):
        # Under either name (the files were mori_*, the folder is ramosus_*).
        for prefix in ("mori_", "ramosus_"):
            for name in ("assistant.cc", "assistant_tools.cc",
                         "assistant_tools.h", "codex.cc", "codex.h"):
                self.assertFalse((MORI / (prefix + name)).exists(), name)
            build = read("BUILD.gn")
            self.assertNotIn(prefix + "assistant.cc", build)
            self.assertNotIn(prefix + "codex", build)

    def test_stub_never_docks_a_panel(self):
        stub = code(read("ramosus_assistant.h"))
        self.assertRegex(stub, r"GetVisibleAssistantPanel\([^)]*\)\s*\{\s*return nullptr;\s*\}")
        self.assertNotIn("ToggleAssistant", stub)
        self.assertNotIn("AskAssistant", stub)

    def test_no_entry_point_remains(self):
        for name, text in mori_sources().items():
            if name == "ramosus_assistant.h":
                continue
            body = code(text)
            for symbol in ("ToggleAssistant(", "AskAssistant(", "IsAssistantOpen(",
                           "FindCodexBinary"):
                self.assertNotIn(symbol, body, f"{symbol} in {name}")
            self.assertNotIn("Ask Assistant", text, name)
        # The retired command id stays only for patch 0025's key table.
        ids = code(read("ramosus_command_ids.cc"))
        self.assertNotIn("kCommandToggleAssistant", ids)


class SidebarTest(unittest.TestCase):
    def test_drag_never_collapses(self):
        patch = PATCH.read_text()
        self.assertIn("+  new_state.collapsed = false;", patch)
        self.assertIn("-      proposed_width <= tabs::kVerticalTabStripCollapseSnapWidth;", patch)
        self.assertIn("mori::CreateSidebarResizeArea(this, browser_view->browser())", patch)

    def test_patch_only_adds_hooks_to_known_files(self):
        files = re.findall(r"^\+\+\+ b/(\S+)", PATCH.read_text(), re.M)
        self.assertEqual(sorted(files), sorted([
            "chrome/browser/ui/tabs/vertical_tab_strip_state.h",
            "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.cc",
            "chrome/browser/ui/views/tabs/common/pinned_tab_container_view.cc",
        ]))

    def test_edge_line_follows_hover_and_drag(self):
        edge = code(read("ramosus_sidebar.cc"))
        self.assertIn("class SidebarEdge : public views::ResizeArea", edge)
        for hook in ("OnMouseEntered", "OnMouseExited", "OnMousePressed",
                     "OnMouseReleased", "OnMouseCaptureLost", "OnPaint"):
            self.assertIn(f"void {hook}" if hook != "OnMousePressed" else f"bool {hook}", edge)
        # The base class still runs the resize itself.
        self.assertIn("views::ResizeArea::OnMousePressed(event)", edge)
        self.assertIn("views::ResizeArea::OnMouseReleased(event)", edge)
        self.assertIn("PrefersReducedMotion", edge)

    def test_copy_link_copies_and_confirms(self):
        toolbar = code(read("ramosus_toolbar_layout.cc"))
        self.assertIn("class MoriCopyLinkButton", toolbar)
        self.assertIn("ScopedClipboardWriter", toolbar)
        self.assertIn("GetVisibleURL().spec()", toolbar)
        self.assertIn("ShowToast(", toolbar)
        self.assertIn("AnnounceText(", toolbar)
        self.assertIn("Slot::kCopyLink", toolbar)
        # It joins only normal windows' toolbars.
        self.assertIn("BrowserWindowInterface::TYPE_NORMAL", toolbar)

    def test_rows_around_the_tabs(self):
        rows = read("ramosus_tab_list.cc")
        for piece in ("class MoriSpaceHeader", "class ClearButton", "class Divider",
                      "class NewTabRow", "class EmptyFavoritesHint", "class SidebarBar"):
            self.assertIn(piece, rows)
        self.assertNotIn("sparkles", rows)
        folders = read("ramosus_folders.cc")
        self.assertIn('"MoriSpaceHeader"', folders)

    def test_ui_text_is_13px(self):
        self.assertRegex(read("ramosus_typography.h"), r"kUiFontSize = 13;")


class FilmTest(unittest.TestCase):
    def test_ground_is_made_off_the_ui_thread(self):
        film = code(read("ramosus_film.cc"))
        self.assertIn("base::ThreadPool::PostTaskAndReplyWithResult", film)
        self.assertIn("&MakeSheet", film)
        # Sheets are reused (one PaintImage per palette and appearance).
        self.assertIn("cc::PaintImage::CreateFromBitmap", film)
        self.assertIn("std::map<Key, cc::PaintImage>", film)

    def test_only_normal_windows_stand_on_the_film(self):
        film = code(read("ramosus_film.cc"))
        self.assertIn("BrowserWindowInterface::TYPE_NORMAL", film)
        themes = code(read("ramosus_themes.cc"))
        self.assertIn("film::PaintGround(canvas, view, browser_view)", themes)

    def test_reduced_motion_skips_the_fades(self):
        for name in ("ramosus_film.cc", "ramosus_toast.cc", "ramosus_spaces.cc",
                     "ramosus_toolbar_layout.cc", "ramosus_sidebar.cc"):
            self.assertIn("PrefersReducedMotion", read(name), name)

    def test_lens_has_the_spectral_rim(self):
        glass = code(read("ramosus_glass.cc"))
        lens = glass[glass.index("case Glass::kLens"):]
        self.assertIn("film::PaintSpectralRim(canvas, path, dark, 1.0f)", lens)


if __name__ == "__main__":
    unittest.main()
