"""Source-level contracts for "Beyond Arc" (docs/ramosus/BEYOND_ARC.md):
Living Spaces and Edit Space, the Library in the sidebar, Clear you can take
back, Copy as..., drag and drop with lines of light (and splitting by drag),
and Arc-style Settings. No browser or build checkout needed.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v

Each test guards a mistake that would compile and run silently: an icon name
missing from the generated Lucide table draws a circle, a tab closed without
a history entry never reaches the Archive (and Undo restores the wrong tabs),
and a tab drag that may tear off inside its own window makes reordering and
splitting feel broken.
"""
from pathlib import Path
import re
import unittest


REPO = Path(__file__).resolve().parents[2]
MORI = REPO / "linux/ramosus"
PATCH = REPO / "mac/patches/after-linux/0006-ramosus-sidebar-tab-drop.patch"


def read(name):
    return (MORI / name).read_text()


def function(source, signature):
    """The body of the first function whose definition starts `signature`."""
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 0
    for i in range(brace, len(source)):
        depth += {"{": 1, "}": -1}.get(source[i], 0)
        if depth == 0:
            return source[brace:i + 1]
    raise AssertionError(f"unbalanced: {signature}")


class LivingSpacesTest(unittest.TestCase):
    def test_space_icons_are_lucide(self):
        table = set(re.findall(r'\{"([a-z0-9-]+)", k', read("ramosus_lucide_icons.inc")))
        core = read("ramosus_spaces_core.h")
        block = core[core.index("kSpaceIcons[] = {"):]
        icons = re.findall(r'"([a-z0-9-]+)"', block[:block.index("};")])
        self.assertEqual(len(icons), 40)
        self.assertEqual(len(set(icons)), len(icons), "duplicate Space icons")
        self.assertEqual(sorted(set(icons) - table), [])

    def test_light_is_kept_only_in_range(self):
        core = read("ramosus_spaces_core.h")
        self.assertIn('if (space.light >= 0) {\n      dict.Set("light", space.light);', core)
        self.assertRegex(core, r'light && \*light >= 0 && \*light < kLightCount')

    def test_new_spaces_get_their_own_icon_and_light(self):
        core = read("ramosus_spaces_core.h")
        create = function(core, "inline std::optional<std::string> Create(")
        self.assertIn("NextIcon(store)", create)
        self.assertIn("NextLight(store)", create)

    def test_editor_is_reachable(self):
        tab_list = read("ramosus_tab_list.cc")
        self.assertIn('u"Edit Space…"', tab_list)
        self.assertIn("ShowEditSpace(", tab_list)
        self.assertIn("ShowEditSpace(", read("ramosus_spaces.cc"))
        self.assertIn('"ramosus_space_editor.cc"', read("BUILD.gn"))


class LibraryTest(unittest.TestCase):
    def test_library_opens_in_the_sidebar(self):
        library = read("ramosus_library.cc")
        self.assertIn("ToggleSidebarLibrary(browser);", function(library, "void ToggleLibrary("))
        for section in ("Spaces", "Downloads", "History", "Bookmarks", "Archive"):
            self.assertIn(f'u"{section}"', library)


class ClearUndoTest(unittest.TestCase):
    def test_cleared_tabs_reach_the_archive(self):
        tab_list = read("ramosus_tab_list.cc")
        archive = function(tab_list, "std::optional<tabs::TabHandle> ArchiveUnpinnedTabs(")
        self.assertIn("CLOSE_CREATE_HISTORICAL_TAB", archive)

    def test_undo_restores_and_removes_the_blank_tab(self):
        tab_list = read("ramosus_tab_list.cc")
        clear = function(tab_list, "  void Clear() {")
        self.assertIn('u"Undo"', clear)
        self.assertIn("IDC_RESTORE_TAB", clear)
        # Only an untouched new tab page is closed again.
        self.assertIn("GetEntryCount() <= 1", clear)
        self.assertIn("IsNewTabPage(", clear)


class CopyAsTest(unittest.TestCase):
    def test_three_formats(self):
        toolbar = read("ramosus_toolbar_layout.cc")
        self.assertIn('text = u"[" + safe + u"](" + url + u")";', toolbar)
        self.assertIn('text = title + u" — " + url;', toolbar)
        self.assertIn('u"Copied as a Markdown link"', toolbar)


class TabDropTest(unittest.TestCase):
    def test_patch_only_touches_the_drag_controller(self):
        patch = PATCH.read_text()
        files = re.findall(r"^\+\+\+ b/(\S+)", patch, re.M)
        self.assertEqual(files, ["chrome/browser/ui/views/tabs/dragging/tab_drag_controller.cc"])
        self.assertIn("mori::UpdateSidebarTabDrag(", patch)
        self.assertIn("mori::EndSidebarTabDrag(", patch)
        # A held drag leaves Chromium's tab list and goes no further: it never
        # reaches the code that tears tabs off into a new window.
        self.assertRegex(patch, r"mori::SidebarTabDrag::kHeld\) \{\n\+\s+UpdateDragTarget\(nullptr, point_in_screen\);\n\+\s+return Liveness::kAlive;")

    def test_only_leaving_the_window_tears_off(self):
        drop = read("ramosus_tab_drop.cc")
        update = function(drop, "SidebarTabDrag UpdateSidebarTabDrag(")
        outside = update.index("return SidebarTabDrag::kOutside;")
        self.assertIn("!browser_view->GetBoundsInScreen().Contains(point)", update[:outside])
        self.assertEqual(update.count("SidebarTabDrag::kOutside"), 1)

    def test_drop_and_lights_share_one_resolution(self):
        folders = read("ramosus_folders.cc")
        queue = function(folders, "void QueueSidebarTabDrop(")
        self.assertIn("QueueSplitDrop(browser, dragged, point)", queue)
        self.assertIn("ResolveSidebarDrop(browser, dragged, point)", queue)
        self.assertIn("ResolveSidebarDrop(browser, tabs, point)", read("ramosus_tab_drop.cc"))

    def test_space_header_drop_goes_to_the_top(self):
        folders = read("ramosus_folders.cc")
        queue = function(folders, "void QueueSidebarTabDrop(")
        self.assertIn("IndexAfterFolders(browser.get())", queue)
        self.assertIn('"MoriSpaceHeader"', function(folders, "std::optional<SidebarDrop> ResolveSidebarDrop("))

    def test_split_beside_the_page_you_were_on(self):
        drop = read("ramosus_tab_drop.cc")
        split = function(drop, "void SplitBeside(")
        self.assertIn("split_tabs::SplitTabCreatedSource::kDragAndDropTab", split)
        # The page you were on is the split's pivot: activated first.
        self.assertLess(split.index("model->ActivateTabAt(model->GetIndexOfTab(page));"),
                        split.index("model->AddToNewSplit("))
        self.assertIn("GetLastActiveTimeTicks()", drop)

    def test_lights_respect_reduced_motion(self):
        drop = read("ramosus_tab_drop.cc")
        self.assertIn("gfx::Animation::RichAnimationDuration(duration)", drop)
        self.assertNotRegex(drop, r"SetSlideDuration\(base::Milliseconds")


class SettingsTest(unittest.TestCase):
    def test_no_assistant_category(self):
        settings = read("ramosus_settings.cc")
        block = settings[settings.index("constexpr CategoryInfo kCategories[] = {"):]
        block = block[:block.index("};")]
        self.assertNotIn("Assistant", block)
        # Extensions joined on 2026-12-15 (in Ramosus's style).
        self.assertEqual(len(re.findall(r"\{Category::k\w+,", block)), 11)

    def test_tabs_fit_their_names(self):
        settings = read("ramosus_settings.cc")
        rail = function(settings, "  void BuildRail() {")
        self.assertIn("gfx::GetStringWidth(label, tab_font)", rail)
        # The tab's accessible name stays the full category name.
        self.assertIn("std::u16string(info.label)", rail)


if __name__ == "__main__":
    unittest.main()
