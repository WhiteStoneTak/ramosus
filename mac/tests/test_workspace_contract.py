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
MORI = REPO / "linux/ramosus"
AFTER = REPO / "mac/patches/after-linux"

WORKSPACE_SOURCES = [
    "ramosus_workspace.cc", "ramosus_workspace_store.cc", "ramosus_page_binding.cc",
    "ramosus_recent_order.cc", "ramosus_activities.cc", "ramosus_rewind.cc",
    "ramosus_workspace_core.h", "ramosus_auto_rules.cc", "ramosus_auto_rules_core.h",
    "ramosus_evidence_core.h", "ramosus_trails.cc", "ramosus_trails_core.h",
    "ramosus_share_core.h", "ramosus_ready.cc", "ramosus_ready_core.h",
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
        body = function(read("ramosus_workspace.cc"),
                        "bool WorkspaceService::IsEnabledFor(")
        for check in ("IsRegularProfile()", "IsOffTheRecord()",
                      "IsGuestSession()"):
            self.assertIn(check, body)
        self.assertIn("IsEnabledFor(profile)",
                      function(read("ramosus_workspace.cc"),
                               "WorkspaceService* WorkspaceService::For("))

    def test_navigation_without_page_state_or_post(self):
        """NG-PRV-03 / D-18."""
        body = function(read("ramosus_workspace.cc"),
                        "std::string WorkspaceService::SaveNavigation(content::WebContents*")
        self.assertIn("EXCLUDE_PAGE_STATE", body)
        self.assertIn("has_post_data()", body)

    def test_history_deletion_reaches_archive_and_checkpoints(self):
        """NG-PRV-05 (Phase 1–2 parts: Archive and checkpoints)."""
        body = function(read("ramosus_workspace.cc"),
                        "void WorkspaceService::OnHistoryDeletions(")
        self.assertIn("Container::kArchive", body)
        self.assertIn("PurgePages", body)
        self.assertIn("ListCheckpoints", body)

    def test_debug_log_never_writes_urls(self):
        body = function(read("ramosus_workspace.cc"),
                        "void WorkspaceService::Notify(")
        self.assertIn('"ramosus-workspace-log"', body)
        self.assertNotIn(".url", body)
        self.assertNotIn(".title", body)


class FlagsTest(unittest.TestCase):
    def test_flags_off_by_default(self):
        """D-08: on only once the acceptance rows pass (change this test in
        the same commit that turns one on)."""
        source = read("ramosus_workspace.cc")
        flags = re.findall(r"BASE_FEATURE\((\w+),\s*base::(\w+)\)", source)
        self.assertEqual(
            sorted(flags),
            [("kRamosusAutoRules", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusIdentities", "FEATURE_ENABLED_BY_DEFAULT"),
             ("kRamosusMoveToFront", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusReflex", "FEATURE_DISABLED_BY_DEFAULT"),
             # One window (2026-12-15): the merged bar is off by default.
             ("kRamosusSpacesFromOtherProfiles", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusStudio", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusTrails", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusWorkspace", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusWorkspaceSpaces", "FEATURE_DISABLED_BY_DEFAULT"),
             ("kRamosusWorkspaceSync", "FEATURE_DISABLED_BY_DEFAULT")])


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
        table = read("ramosus_lucide_icons.inc")
        names = set()
        for name in ("ramosus_activities.cc", "ramosus_peek.cc", "ramosus_app_menu.cc",
                     "ramosus_menu.cc", "ramosus_tab_list.cc"):
            source = read(name)
            names |= set(re.findall(r'(?:Icon|PaintLucide|LucideIcon|icon)\("([a-z0-9-]+)"', source))
            names |= set(re.findall(r'"([a-z0-9-]+)", u"(?:Dock|Open in Split|New Tab in|Activity options)', source))
        names |= {"layers", "clock", "rotate-ccw", "pause", "panel-left",
                  "columns-2", "arrow-down", "briefcase", "inbox", "pin",
                  "pin-off", "eye", "bookmark", "check", "trash", "pencil",
                  "plus", "ellipsis"}
        missing = sorted(n for n in names if f'"{n}"' not in table)
        self.assertEqual(missing, [])


class AutoRulesTest(unittest.TestCase):
    """NEXT_GEN_SPEC 6.8.5 / 6.8.6: what the automatic rules may never do."""

    def test_never_delete_or_purge(self):
        for name in ("ramosus_auto_rules.cc", "ramosus_auto_rules_core.h"):
            source = read(name)
            self.assertNotIn("DeleteActivity", source, name)
            self.assertNotIn("PurgePages", source, name)

    def test_every_rule_checks_feature_and_mode(self):
        body = function(read("ramosus_auto_rules.cc"), "bool AutoRuleOn(")
        self.assertIn("kRamosusAutoRules", body)
        self.assertIn("IsEnabledFor(profile)", body)
        self.assertIn("Mode::kAuto", body)

    def test_structural_rules_take_the_notice_slot(self):
        """A rule that moves pages shows it (with Undo) or does not act."""
        source = read("ramosus_auto_rules.cc")
        self.assertIn("TakeNoticeSlot",
                      function(source, "void ResumeOnRevisit("))
        self.assertIn("TakeNoticeSlot",
                      function(source, "void CheckIdle()"))
        self.assertIn("TakeNoticeSlot",
                      function(read("ramosus_tab_list.cc"), "void ArchiveIdleTabs()"))

    def test_rows_wait_for_the_sidebar(self):
        source = read("ramosus_auto_rules.cc")
        self.assertIn("SidebarBusy", function(source, "void ResumeOnRevisit("))
        self.assertIn("SidebarBusy", function(source, "void CheckIdle()"))

    def test_resume_keeps_the_selection(self):
        self.assertIn("keep_selection=*/true",
                      function(read("ramosus_auto_rules.cc"), "void ResumeNow("))

    def test_suggestions_never_act_alone(self):
        """6.8.4: in Suggest mode a rule only offers; the chip's accept runs it."""
        source = read("ramosus_auto_rules.cc")
        for name in ("void ResumeOnRevisit(", "void CheckGroup(",
                     "void CheckAlternation("):
            body = function(source, name)
            self.assertIn("Offer(", body, name)
        accept = function(source, "void AcceptSuggestion(")
        self.assertIn("ShouldPromote", accept)
        self.assertIn("Mode::kSuggest", accept)
        undone = function(source, "void NoteUndone(")
        self.assertIn("ShouldDemote", undone)

    def test_stats_stay_on_this_mac(self):
        """Counts live in the workspace database (not synced settings)."""
        source = read("ramosus_auto_rules.cc")
        self.assertIn("service->SetMeta(", function(source, "void SaveStats("))
        self.assertNotIn("SetAutoRuleSetting", function(source, "void SaveStats("))

    def test_split_only_within_a_section(self):
        body = function(read("ramosus_auto_rules.cc"), "void CheckAlternation(")
        self.assertIn("Different sections", body)

    def test_split_takes_the_alternated_tabs(self):
        """A page open in two tabs: split the ones gone back and forth
        between (their handles), never whichever its page id finds."""
        source = read("ramosus_auto_rules.cc")
        split = function(source, "void SplitNow(")
        self.assertIn("first.Get()", split)
        self.assertNotIn("TabOfPage", split)
        self.assertIn("ActivateTabAt", split)
        self.assertIn("before->GetHandle()",
                      function(source, "void CheckAlternation("))

    def test_automatic_split_waits_for_the_tab_strip(self):
        """AU-08 runs from OnTabStripModelChanged: changing the strip there
        trips TabStripModel's reentrancy CHECK (real-app crash 2026-12-12)."""
        body = function(read("ramosus_auto_rules.cc"), "void CheckAlternation(")
        self.assertIn("PostTask(", body)
        self.assertNotIn("SplitNow(browser_", body)

    def test_grouping_and_keep_show_themselves(self):
        source = read("ramosus_auto_rules.cc")
        group = function(source, "void CheckGroup(")
        self.assertIn("TakeNoticeSlot", group)
        self.assertIn("SidebarBusy", group)
        self.assertIn("DeclinedOpeners", group)
        keep = function(source, "void TabUsed(tabs::TabInterface* tab)")
        self.assertIn("TakeNoticeSlot", keep)

    def test_dissolve_archives_nothing(self):
        """6.8.2: a provisional Activity goes back to Today, not the Archive."""
        body = function(read("ramosus_auto_rules_core.h"),
                        "inline std::vector<Op> DissolveOps(")
        self.assertNotIn("ArchivePages", body)
        self.assertIn("Container::kRecent", body)

    def test_focus_respects_the_user(self):
        body = function(read("ramosus_auto_rules.cc"), "void CheckFocus()")
        self.assertIn("user_ended_", body)

    def test_window_close_pauses_but_quit_does_not(self):
        """Research Q1: quitting is left to session restore."""
        body = function(read("ramosus_auto_rules.cc"),
                        "void WillCloseAllTabs(TabStripModel* model) override")
        self.assertIn("browser_shutdown::IsTryingToQuit()", body)
        self.assertIn("PauseActivitiesForClosingWindow", body)
        stopped = function(read("ramosus_auto_rules.cc"),
                           "void CloseAllTabsStopped(")
        self.assertIn("kCloseAllCanceled", stopped)

    def test_pause_waits_for_someone_present(self):
        body = function(read("ramosus_auto_rules.cc"), "void CheckIdle()")
        self.assertIn("ui::CalculateIdleTime()", body)
        self.assertIn("IsActive()", body)

    def test_revisit_ignores_history(self):
        body = function(read("ramosus_auto_rules.cc"), "void CheckRevisit(")
        self.assertIn("IsHistory()", body)
        self.assertIn("StartedWithTransientActivation()", body)

    def test_pause_respects_discard_protection(self):
        body = function(read("ramosus_auto_rules.cc"),
                        "bool Protected(content::WebContents* contents)")
        self.assertIn("PROACTIVE", body)
        self.assertIn("kProtected", body)


class WindowSpacesTest(unittest.TestCase):
    """NEXT_GEN_SPEC 3.6 / D-17: one Space per window."""

    def test_a_space_shown_elsewhere_is_not_taken(self):
        body = function(read("ramosus_spaces.cc"), "void Show(BrowserWindowInterface* browser,")
        self.assertIn("WindowShowing(", body)
        self.assertIn("Move Here", body)

    def test_space_chosen_before_pages_are_filed(self):
        body = function(read("ramosus_page_binding.cc"), "void BindAll()")
        self.assertLess(body.index("EnsureWindowSpace"), body.index("bound_ = true"))

    def test_closing_a_window_saves_its_space(self):
        body = function(read("ramosus_page_binding.cc"),
                        "void WillCloseAllTabs(TabStripModel* model) override")
        self.assertIn("SaveWindowSpaceOnClose", body)

    def test_move_here_does_not_reload(self):
        body = function(read("ramosus_spaces.cc"), "void MoveSpaceHere(")
        self.assertIn("DetachTabAtForInsertion", body)
        self.assertIn("InsertDetachedTabAt", body)
        self.assertNotIn("RestoreSavedTab", body)

    def test_off_means_the_old_behaviour(self):
        body = function(read("ramosus_spaces.cc"), "std::string CurrentOf(")
        self.assertIn("return store.active;", body)


class PathTest(unittest.TestCase):
    """NEXT_GEN_SPEC 9.1."""

    def test_no_git_words_in_the_ui(self):
        """D-05: branch / merge / fork never show."""
        for name in ("ramosus_activities.cc", "ramosus_menu.cc"):
            for text in re.findall(r'u"([^"]*)"', read(name)):
                for word in ("branch", "merge", "fork", "commit"):
                    self.assertNotIn(word, text.lower(), f"{name}: {text}")

    def test_closing_a_path_saves_first_and_can_be_undone(self):
        body = function(read("ramosus_activities.cc"), "void CloseCurrentPath(")
        self.assertLess(body.index("PauseActivity"), body.index("ClosePath close"))
        self.assertIn('"Close Path"', body)
        self.assertIn("Undo", body)

    def test_main_is_never_closed(self):
        body = function(read("ramosus_workspace_core.h"), "bool Do(const ClosePath& op)")
        self.assertIn("the Main path cannot be closed", body)

    def test_explore_copies_and_leaves_main_alone(self):
        body = function(read("ramosus_activities.cc"), "void ExplorePath(")
        self.assertIn("CopyIntoPath", body)
        self.assertNotIn("MovePage", body)


class EvidenceTest(unittest.TestCase):
    """NEXT_GEN_SPEC 9.2 and 1.4-5: only the text the user selected."""

    def test_only_the_selection_is_kept(self):
        body = function(read("ramosus_activities.cc"), "void KeepAsEvidence(")
        self.assertIn("CleanQuote(base::UTF16ToUTF8(selection))", body)
        for api in ("ExecuteJavaScript", "innerText", "GetAXTreeSnapshot",
                    "RequestAXTreeSnapshot"):
            self.assertNotIn(api, body)

    def test_offered_only_with_a_selection_and_a_workspace(self):
        menu = function(read("ramosus_menu.cc"), "void RestylePageMenu(")
        self.assertIn("params.selection_text.empty()", menu)
        target = function(read("ramosus_activities.cc"),
                          "std::optional<std::pair<std::string, std::u16string>> EvidenceTarget(")
        self.assertIn("ServiceFor(browser)", target)

    def test_markdown_shape(self):
        body = function(read("ramosus_evidence_core.h"), "inline std::string EvidenceMarkdown(")
        for part in ('"> "', '"— ["', '"), accessed "', '" Conditions: "'):
            self.assertIn(part, body)


class LearningTest(unittest.TestCase):
    """D-06 / 9.3: learning on this Mac only, visible, stoppable, erasable."""

    def test_trails_need_learning_on(self):
        body = function(read("ramosus_trails.cc"), "bool TrailsOn(Profile* profile)")
        self.assertIn("kRamosusTrails", body)
        self.assertIn("LearnsFromUse(profile)", body)
        self.assertIn("IsEnabledFor(profile)", body)

    def test_suggestion_counts_need_learning_on(self):
        source = read("ramosus_auto_rules.cc")
        self.assertIn("LearnsFromUse", function(source, "void NoteUndone("))
        self.assertIn("LearnsFromUse", function(source, "void AcceptSuggestion("))
        self.assertIn("LearnsFromUse", function(source, "void TabUsed(tabs::TabInterface* tab)"))

    def test_excluded_and_internal_pages_are_not_learned(self):
        core = read("ramosus_trails_core.h")
        start = core.index("inline std::string TrailKeyOf(")
        body = core[start:core.index("\n}\n", start)]
        self.assertIn("SchemeIsHTTPOrHTTPS", body)
        self.assertIn("excluded", body)
        self.assertIn("ParseExcludedSites(LearningExcludedSites(profile))",
                      function(read("ramosus_trails.cc"), "void NoteTrailUse("))

    def test_forget_clears_everything_learned(self):
        body = function(read("ramosus_trails.cc"), "void ForgetLearning(")
        for part in ("ForgetTrails()", '"auto_rule_stats"', "use_days = 0"):
            self.assertIn(part, body)

    def test_history_deletion_reaches_trails(self):
        body = function(read("ramosus_workspace.cc"), "void WorkspaceService::OnHistoryDeletions(")
        self.assertIn("ForgetTrails()", body)
        self.assertIn("deleted_trail_edges", body)

    def test_trails_never_move_tabs(self):
        source = read("ramosus_trails.cc")
        for api in ("MoveWebContentsAt", "MovePage", "CloseWebContentsAt"):
            self.assertNotIn(api, source)


class WorkspaceSyncTest(unittest.TestCase):
    """NEXT_GEN_SPEC 10.1."""

    def test_off_until_chosen(self):
        little = read("ramosus_little.cc")
        self.assertIn('FindBool("sync_workspace").value_or(false)', little)
        self.assertIn('FindBool("sync_evidence").value_or(false)', little)
        self.assertIn("bool syncs_workspace_ = false;", little)
        body = function(read("ramosus_workspace_sync.cc"), "bool WorkspaceSyncOn(")
        for part in ("kRamosusWorkspaceSync", "IsEnabledFor(profile)", "SyncsWorkspace(profile)"):
            self.assertIn(part, body)
        self.assertIn("SyncsEvidence(profile)",
                      function(read("ramosus_workspace_sync.cc"), "void AddWorkspaceSyncSources("))

    def test_only_activity_and_later_pages_leave_the_device(self):
        core = read("ramosus_workspace_sync_core.h")
        body = function(core, "inline bool PageSyncs(const Page& page)")
        self.assertIn("Container::kActivity", body)
        self.assertIn("Container::kLater", body)
        self.assertIn("SchemeIsFile", body)
        self.assertNotIn("nav_hash", function(core, "inline Items PageItems("))
        self.assertNotIn("last_active", function(core, "inline Items PageItems("))

    def test_remote_changes_never_touch_live_tabs(self):
        body = function(read("ramosus_workspace_sync_core.h"), "inline MergeResult Merge(")
        self.assertIn("continue;  // Rules 1 and 4", body)
        self.assertIn("Container::kRecent", body)
        sync = read("ramosus_workspace_sync.cc")
        for api in ("CloseWebContentsAt", "MoveWebContentsAt", "Navigate(", "LoadURL"):
            self.assertNotIn(api, sync)

    def test_waiting_changes_still_count_as_present(self):
        """Else the engine would push deletions of what has not applied yet."""
        body = function(read("ramosus_workspace_sync.cc"),
                        "ws::Items ItemsFor(const std::string& collection)")
        self.assertIn("pending_.find(collection)", body)

    def test_checkpoint_before_deleting_an_open_activity(self):
        body = function(read("ramosus_workspace_sync.cc"), "void ApplyPending()")
        self.assertLess(body.index("kReasonSyncDelete"), body.index("service->Apply(*merged.records)"))

    def test_turning_on_reloads_instead_of_emptying(self):
        """An unregistered collection is left alone; reload merges from the start."""
        settings = read("ramosus_settings.cc")
        self.assertIn("ReloadSyncSources(p)", settings)
        reload = function(read("ramosus_sync.cc"), "void ReloadSources()")
        self.assertIn("cursor_ = 0;", reload)
        self.assertIn("merged_ = false;", reload)


class ShareTest(unittest.TestCase):
    """NEXT_GEN_SPEC 10.2 / 10.3."""

    def test_every_shared_link_is_cleaned(self):
        share = read("ramosus_share.cc")
        self.assertIn("SanitizeForShare", function(share, "share::SharedPage SharedFrom("))
        self.assertNotIn("page.url,", function(share, "std::optional<share::SharedScene> SceneOf("))

    def test_scene_leaves_out_the_name_and_note(self):
        body = function(read("ramosus_share.cc"), "std::optional<share::SharedScene> SceneOf(")
        self.assertIn("if (recipe) {", body)
        self.assertNotIn(".note", body)

    def test_files_from_elsewhere_are_not_trusted(self):
        share = read("ramosus_share.cc")
        body = function(share, "void OpenSceneFile(")
        self.assertIn("ReadFileToStringWithMaxSize", body)
        self.assertIn("share::kMaxFileBytes", body)
        self.assertIn("ParseShared", body)
        self.assertIn("OfferSharedScene", body)
        offer = function(share, "void OfferSharedScene(")
        self.assertIn("ShowConfirmDialog", offer)
        self.assertIn("FormatUrlForSecurityDisplay", function(share, "std::string ScenePreview(const share::SharedScene& scene) {"))
        # Nothing opens before "Open as New Activity".
        self.assertLess(offer.index("ShowConfirmDialog"), offer.index("CreateFromShared"))

    def test_html_is_inert(self):
        body = function(read("ramosus_share_core.h"), "inline std::string ShareHtml(")
        self.assertIn('"default-src "', body)
        self.assertIn("'none'; style-src 'unsafe-inline'", body)
        self.assertNotIn("<script", body)
        self.assertIn("EscapeForHTML", body)

    def test_only_scene_panes_load(self):
        body = function(read("ramosus_share.cc"), "void CreateFromShared(")
        self.assertIn("page.was_live = pane;", body)


class ReadyTest(unittest.TestCase):
    """NEXT_GEN_SPEC 11.2 / 11.3, Layer 2: no language model."""

    def test_events_only_while_learning(self):
        body = function(read("ramosus_ready.cc"), "bool ReflexOn(Profile* profile)")
        for part in ("kRamosusReflex", "IsEnabledFor(profile)", "LearnsFromUse(profile)"):
            self.assertIn(part, body)

    def test_events_hold_no_addresses(self):
        body = function(read("ramosus_workspace.cc"), "void WorkspaceService::RecordEvent(")
        self.assertNotIn("url", body.lower())
        self.assertIn("ForgetEvents()", function(read("ramosus_trails.cc"), "void ForgetLearning("))

    def test_ready_must_earn_the_shelf(self):
        body = function(read("ramosus_ready.cc"), "std::vector<workspace::Activity> OrderForShelf(")
        self.assertIn("ReplayResumes", body)
        self.assertIn("if (!cached.adopt)", body)

    def test_r4_never_acts_alone(self):
        source = read("ramosus_auto_rules.cc")
        self.assertIn("!autorules::SuggestOnly(rule)", function(source, "bool AutoRuleOn("))
        self.assertIn("autorules::Promotable(rule) &&", function(source, "void AcceptSuggestion("))
        self.assertIn("Offer(", function(source, "void CheckTidyToday()"))

    def test_no_language_model(self):
        for name in ("ramosus_ready.cc", "ramosus_ready_core.h"):
            source = read(name).lower()
            for word in ("llm", "language model api", "openai", "anthropic", "ollama"):
                self.assertNotIn(word, source.replace("no language model", ""))


class LeftoversTest(unittest.TestCase):
    """Phase 3b / 4b items built 2026-12-12."""

    def test_compare_paths_is_not_a_scene(self):
        body = function(read("ramosus_activities.cc"), "void ComparePaths(")
        self.assertNotIn("SetScene", body)
        self.assertNotIn("kTabPageKey", body)  # A plain tab, not the page.

    def test_keep_in_main_brings_evidence(self):
        body = function(read("ramosus_activities.cc"), "void KeepTabInMain(")
        self.assertIn("PutEvidence", body)

    def test_clipboard_is_untrusted_too(self):
        share = read("ramosus_share.cc")
        body = function(share, "void OpenSceneFromClipboard(")
        self.assertIn("share::kMaxFileBytes", body)
        self.assertIn("ParseShared", body)
        self.assertIn("OfferSharedScene", body)
        self.assertIn("ShowConfirmDialog", function(share, "void OfferSharedScene("))

    def test_recipe_export_is_cleaned(self):
        body = function(read("ramosus_share.cc"), "void ExportRecipe(")
        self.assertIn("ParseShared", body)

    def test_sync_restore_comes_from_the_checkpoint(self):
        body = function(read("ramosus_workspace_sync.cc"), "void ApplyPending()")
        self.assertIn("OpenRewindPointAsActivity", body)
        self.assertLess(body.index("FlushNow()"), body.index("OpenRewindPointAsActivity"))

    def test_trail_reopens_only_later_pages(self):
        body = function(read("ramosus_trails.cc"), "std::optional<std::string> SavedPageForTrail(")
        self.assertIn("Container::kLater", body)
        self.assertIn("!TabForPage", body)


class WindowLifetimeTest(unittest.TestCase):
    """A task posted from a window-close handler must not carry the window's
    raw pointer: it dangles when the task runs (Chromium aborts on it; the
    2026-12-12 idle-time check run hit this in AttachAutoRules)."""

    def test_close_handlers_post_addresses_not_pointers(self):
        for path in sorted(MORI.glob("mori_*.cc")):
            self.assertNotIn("[](BrowserWindowInterface* key)", path.read_text(), path.name)

    def test_auto_rules_stop_their_tick_on_close(self):
        body = function(read("ramosus_auto_rules.cc"), "void AttachAutoRules(")
        self.assertLess(body.index("rules->Shutdown()"), body.index("DeleteSoon"))


class OrderTest(unittest.TestCase):
    def test_one_normaliser(self):
        """D-11: the strip is reordered by the folder normaliser (and the
        Move-to-Front step inside Today), nowhere else in the workspace."""
        for name in ("ramosus_workspace.cc", "ramosus_page_binding.cc",
                     "ramosus_activities.cc", "ramosus_rewind.cc"):
            self.assertNotIn("MoveWebContentsAt", read(name), name)
        self.assertIn("MoveWebContentsAt",
                      function(read("ramosus_folders.cc"), "void NormalizeFolders("))

    def test_clear_and_auto_archive_spare_activities(self):
        tab_list = read("ramosus_tab_list.cc")
        self.assertIn("ActivitySlotOf(browser,",
                      function(tab_list, "std::optional<tabs::TabHandle> ArchiveUnpinnedTabs("))
        self.assertIn("ActivitySlotOf(browser_, tab)",
                      function(tab_list, "void ArchiveIdleTabs()"))

    def test_new_tabs_go_to_today(self):
        self.assertIn("IndexAfterActivities",
                      function(read("ramosus_tab_list.cc"), "int IndexForNewTab("))


if __name__ == "__main__":
    unittest.main()


class PageMenuTest(unittest.TestCase):
    def test_own_items_skip_chromium_menu_metrics(self):
        """Mori's page-menu items (Keep as Evidence, Open Link in Peek) have
        no UMA enum: RecordUsedItem must return before UmaEnumForCommand,
        which NOTREACHEDs on unknown ids (real-app crash 2026-12-12)."""
        patch = (REPO / "linux/patches/0018-ramosus-context-menus.patch").read_text()
        hunk = patch[patch.index("RenderViewContextMenu::RecordUsedItem"):]
        hunk = hunk[:hunk.index("@@")]
        self.assertIn("mori::IsMoriMenuItem(id)", hunk)
        self.assertLess(hunk.index("IsMoriMenuItem"), hunk.index("enum_id"))


class KeepPagesOnCloseTest(unittest.TestCase):
    def test_kept_closes_survive_async_removal(self):
        """A live page's tab finishes closing after its unload handlers,
        possibly after ScopedKeepPagesOnClose is gone and the Activity is
        open again (pause then resume: switch/close path, Explore). Closes
        in a keep scope go through keep.Close, which marks the tab; the
        binding honours the mark (real-app data loss 2026-12-12)."""
        for name in ("ramosus_activities.cc", "ramosus_spaces.cc"):
            source = read(name)
            for scope in re.finditer(r"ScopedKeepPagesOnClose keep\(", source):
                block = source[scope.start():source.index("\n  }", scope.start())]
                self.assertNotIn("->CloseWebContentsAt(", block, name)
                self.assertIn("keep.Close(", block, name)
        binding = read("ramosus_page_binding.cc")
        self.assertIn("contents->GetUserData(kKeepPageOnCloseKey)",
                      function(binding, "void OnRemoved("))
        self.assertIn("SetUserData(kKeepPageOnCloseKey",
                      function(binding, "void ScopedKeepPagesOnClose::Close("))


    def test_closing_tabs_no_longer_count(self):
        """Resume right after a pause: the paused tabs still in the strip
        must not make the Activity look open, nor hold their pages."""
        self.assertIn("IsClosingKeepingPage(",
                      function(read("ramosus_activities.cc"),
                               "std::vector<tabs::TabInterface*> TabsOf("))
        self.assertIn("IsClosingKeepingPage(",
                      function(read("ramosus_page_binding.cc"),
                               "tabs::TabInterface* TabForPage("))

    def test_window_tracker_is_deaf_after_close(self):
        """Quit with two windows: the second window's close notifies Spaces
        changes while the first window's tracker waits for DeleteSoon; it
        must not reach its freed window (real-app crash 2026-12-12,
        WindowTracker::SyncSpaces at 0xefef…)."""
        binding = read("ramosus_page_binding.cc")
        close = binding[binding.index("close_subscription_ = browser->RegisterBrowserDidClose"):]
        close = close[:close.index("}));")]
        self.assertLess(close.index("tracker->Shutdown();"), close.index("DeleteSoon"))
        shutdown = function(binding, "void Shutdown() {")
        for part in ("spaces_subscription_ = {}", "changed_subscription_ = {}",
                     "InvalidateWeakPtrs()", "browser_ = nullptr"):
            self.assertIn(part, shutdown)

