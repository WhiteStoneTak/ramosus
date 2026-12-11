"""Source-level contracts for the next-gen workspace (docs/ramosus/
NEXT_GEN_SPEC.md 15.3, 17.3). No browser or build checkout needed.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v

Each test guards a promise that would compile and run silently if broken:
the workspace never talks to the network, never exists in incognito or
guest profiles, never keeps form contents, stays off until its acceptance
rows pass, and reorders the tab strip from one place only.
"""
from pathlib import Path
import re
import unittest

REPO = Path(__file__).resolve().parents[2]
MORI = REPO / "linux/mori"
AFTER = REPO / "mac/patches/after-mori"

WORKSPACE_SOURCES = [
    "mori_workspace.cc", "mori_workspace_store.cc", "mori_page_binding.cc",
    "mori_recent_order.cc", "mori_activities.cc", "mori_rewind.cc",
    "mori_workspace_core.h",
]


def read(name):
    return (MORI / name).read_text()


def function(source, signature):
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 0
    for i in range(brace, len(source)):
        depth += {"{": 1, "}": -1}.get(source[i], 0)
        if depth == 0:
            return source[brace:i + 1]
    raise AssertionError(f"unbalanced: {signature}")


class PrivacyTest(unittest.TestCase):
    def test_no_network_api(self):
        """NG-PRV-01: the workspace keeps everything on the device."""
        for name in WORKSPACE_SOURCES:
            source = read(name)
            for api in ("SimpleURLLoader", "URLLoaderFactory",
                        "network::ResourceRequest", "net::URLRequest"):
                self.assertNotIn(api, source, f"{name} uses {api}")

    def test_no_service_in_incognito_or_guest(self):
        """NG-PRV-02."""
        body = function(read("mori_workspace.cc"),
                        "bool WorkspaceService::IsEnabledFor(")
        for check in ("IsRegularProfile()", "IsOffTheRecord()",
                      "IsGuestSession()"):
            self.assertIn(check, body)
        self.assertIn("IsEnabledFor(profile)",
                      function(read("mori_workspace.cc"),
                               "WorkspaceService* WorkspaceService::For("))

    def test_navigation_without_page_state_or_post(self):
        """NG-PRV-03 / D-18."""
        body = function(read("mori_workspace.cc"),
                        "std::string WorkspaceService::SaveNavigation(content::WebContents*")
        self.assertIn("EXCLUDE_PAGE_STATE", body)
        self.assertIn("has_post_data()", body)

    def test_history_deletion_reaches_archive_and_checkpoints(self):
        """NG-PRV-05 (Phase 1–2 parts: Archive and checkpoints)."""
        body = function(read("mori_workspace.cc"),
                        "void WorkspaceService::OnHistoryDeletions(")
        self.assertIn("Container::kArchive", body)
        self.assertIn("PurgePages", body)
        self.assertIn("ListCheckpoints", body)

    def test_debug_log_never_writes_urls(self):
        body = function(read("mori_workspace.cc"),
                        "void WorkspaceService::Notify(")
        self.assertIn('"ramosus-workspace-log"', body)
        self.assertNotIn(".url", body)
        self.assertNotIn(".title", body)


class FlagsTest(unittest.TestCase):
    def test_flags_off_by_default(self):
        """D-08: on only once the acceptance rows pass (change this test in
        the same commit that turns one on)."""
        source = read("mori_workspace.cc")
        flags = re.findall(r"BASE_FEATURE\((\w+),\s*base::(\w+)\)", source)
        self.assertEqual(
            sorted(flags),
            [("kRamosusMoveToFront", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusWorkspace", "FEATURE_DISABLED_BY_DEFAULT")])


class PatchesTest(unittest.TestCase):
    def test_patches_present(self):
        for name in ("0007-ramosus-workspace-session-hooks.patch",
                     "0008-ramosus-workspace-db-tag.patch",
                     "0009-ramosus-workspace-shortcuts.patch",
                     "0010-ramosus-docking-shortcuts.patch"):
            self.assertTrue((AFTER / name).exists(), name)

    def test_session_hooks_pass_whole_maps(self):
        """So new keys never need another Chromium patch (0007)."""
        patch = (AFTER / "0007-ramosus-workspace-session-hooks.patch").read_text()
        for hook in ("GetWorkspaceTabData", "RestoreTabWorkspace",
                     "GetWorkspaceWindowData", "RestoreWindowWorkspace"):
            self.assertIn(hook, patch)

    def test_db_tag_sorted(self):
        patch = (AFTER / "0008-ramosus-workspace-db-tag.patch").read_text()
        self.assertIn('+  <variant name="RamosusWorkspace"', patch)
        before = patch.index('<variant name="Quota"')
        after = patch.index('<variant name="RazeNullDB"')
        self.assertLess(before, patch.index("RamosusWorkspace"))
        self.assertLess(patch.index("RamosusWorkspace"), after)

    def test_no_duplicate_mac_shortcuts(self):
        """14.1: the keys the patches add are not taken twice."""
        rows = []
        for patch in sorted(AFTER.glob("*.patch")):
            for line in patch.read_text().splitlines():
                m = re.match(r"\+\s*\{(true|false),\s*(true|false),\s*(true|false),"
                             r"\s*(true|false),\s*(\w+),", line)
                if m:
                    rows.append(m.groups())
        self.assertEqual(len(rows), len(set(rows)), rows)


class IconsTest(unittest.TestCase):
    def test_icons_exist(self):
        """A Lucide name missing from the generated table draws nothing."""
        table = read("mori_lucide_icons.inc")
        names = set()
        for name in ("mori_activities.cc", "mori_peek.cc", "mori_app_menu.cc",
                     "mori_menu.cc", "mori_tab_list.cc"):
            source = read(name)
            names |= set(re.findall(r'(?:Icon|PaintLucide|LucideIcon|icon)\("([a-z0-9-]+)"', source))
            names |= set(re.findall(r'"([a-z0-9-]+)", u"(?:Dock|Open in Split|New Tab in|Activity options)', source))
        names |= {"layers", "clock", "rotate-ccw", "pause", "panel-left",
                  "columns-2", "arrow-down", "briefcase", "inbox", "pin",
                  "pin-off", "eye", "bookmark", "check", "trash", "pencil",
                  "plus", "ellipsis"}
        missing = sorted(n for n in names if f'"{n}"' not in table)
        self.assertEqual(missing, [])


class OrderTest(unittest.TestCase):
    def test_one_normaliser(self):
        """D-11: the strip is reordered by the folder normaliser (and the
        Move-to-Front step inside Today), nowhere else in the workspace."""
        for name in ("mori_workspace.cc", "mori_page_binding.cc",
                     "mori_activities.cc", "mori_rewind.cc"):
            self.assertNotIn("MoveWebContentsAt", read(name), name)
        self.assertIn("MoveWebContentsAt",
                      function(read("mori_folders.cc"), "void NormalizeFolders("))

    def test_clear_and_auto_archive_spare_activities(self):
        tab_list = read("mori_tab_list.cc")
        self.assertIn("ActivitySlotOf(browser,",
                      function(tab_list, "std::optional<tabs::TabHandle> ArchiveUnpinnedTabs("))
        self.assertIn("ActivitySlotOf(browser_, tab)",
                      function(tab_list, "void ArchiveIdleTabs()"))

    def test_new_tabs_go_to_today(self):
        self.assertIn("IndexAfterActivities",
                      function(read("mori_tab_list.cc"), "int IndexForNewTab("))


if __name__ == "__main__":
    unittest.main()
