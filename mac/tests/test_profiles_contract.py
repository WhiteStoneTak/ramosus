"""Identity, Context and Mode (docs/ramosus/PROFILES_SPEC.md) source contracts."""
from pathlib import Path
import re
import unittest

REPO = Path(__file__).resolve().parents[2]
RAMOSUS = REPO / "linux/ramosus"


class LinkRoutingContractTest(unittest.TestCase):
    """P3 link routing, Favorites sharing and Space Mode memory (pure core)."""

    CORE = RAMOSUS / "ramosus_link_routing_core.h"
    TEST = RAMOSUS / "tests/ramosus_link_routing_test.cc"

    def test_core_is_pure(self):
        core = self.CORE.read_text()
        includes = re.findall(r'#include "([^"]+)"', core)
        for inc in includes:
            self.assertTrue(inc.startswith(("base/strings/", "base/values.h",
                                            "url/")), inc)
        for banned in ("net/", "content/", "chrome/browser/profiles",
                       "components/", "ui/views", "network", "llm",
                       "OpenAI", "Anthropic"):
            self.assertNotIn(banned, "\n".join(includes))
        for banned in ("WriteFile", "ReadFile", "Cookie", "PasswordStore",
                       "HistoryService", "ExtensionRegistry"):
            self.assertNotIn(banned, core)
        self.assertIn("namespace mori::routing", core)

    def test_favorites_carry_only_url_and_title(self):
        core = self.CORE.read_text()
        body = re.search(r"struct FavoriteEntry \{(.*?)\n\};", core, re.S)
        self.assertIsNotNone(body)
        fields = re.findall(r"^\s+(?:std::string|int64_t|bool) (?!operator)(\w+)",
                            body.group(1), re.M)
        self.assertEqual(fields, ["id", "url", "title", "updated_at",
                                  "deleted"])

    def test_sharing_is_opt_in(self):
        core = self.CORE.read_text()
        self.assertIn("enum class FavoritesSharing { kOwn, kShared }", core)
        self.assertIn('return key == "shared" ? FavoritesSharing::kShared '
                      ': FavoritesSharing::kOwn;', core)

    def test_caps(self):
        core = self.CORE.read_text()
        self.assertIn("kMaxRules = 200", core)
        self.assertIn("kMaxSpaceModes = 500", core)
        self.assertIn("kMaxSharedFavorites = 1000", core)

    def test_only_http_routes(self):
        core = self.CORE.read_text()
        body = core[core.index("inline std::optional<Destination> Route("):]
        self.assertIn("SchemeIsHTTPOrHTTPS()", body[:700])

    def test_target_registered_and_covered(self):
        build = (RAMOSUS / "tests/BUILD.gn").read_text()
        self.assertIn('":ramosus_link_routing_tests"', build)
        self.assertIn('executable("ramosus_link_routing_tests")', build)
        main_build = (RAMOSUS / "BUILD.gn").read_text()
        self.assertIn('"ramosus_link_routing_core.h"', main_build)
        test = self.TEST.read_text()
        for needle in ("Precedence()", "xn--r8jz45g.jp", "*.com",
                       "com.slack_app", "del_newer", "tie1", "kMaxRules",
                       "kMaxSharedFavorites", "kMaxSpaceModes",
                       "ShouldStudioRunFor", "InitializeICU"):
            self.assertIn(needle, test)


class IdentityCoreContractTest(unittest.TestCase):
    """P2 merged Spaces bar, window handoff plan and Space search (pure)."""

    CORE = RAMOSUS / "ramosus_identity_core.h"
    TEST = RAMOSUS / "tests/ramosus_identity_test.cc"

    def test_core_is_pure(self):
        core = self.CORE.read_text()
        includes = re.findall(r'#include "([^"]+)"', core)
        self.assertTrue(includes)
        for inc in includes:
            self.assertIn(inc, ("base/hash/hash.h",
                                "base/strings/string_util.h"))
        for banned in ("WriteFile", "ReadFile", "Cookie", "PasswordStore",
                       "HistoryService", "ExtensionRegistry", "ProfileManager",
                       "BrowserList", "PrefService", "net::", "URLLoader",
                       "SimpleURLLoader"):
            self.assertNotIn(banned, core)
        self.assertIn("namespace mori::identity", core)

    def test_hue_uses_persistent_hash(self):
        core = self.CORE.read_text()
        body = core[core.index("inline int MarkHue("):]
        self.assertIn("base::PersistentHash(profile_key)", body[:300])
        self.assertNotIn("FastHash(", core)
        self.assertNotIn("std::hash<", core)

    def test_handoff_fullscreen_fallback_never_hides(self):
        core = self.CORE.read_text()
        body = core[core.index("inline HandoffPlan PlanHandoff("):]
        full = body[body.index("if (current.is_fullscreen)"):]
        full = full[:full.index("return plan;")]
        self.assertIn("plan.fallback = true;", full)
        self.assertNotIn("hide_current = true", full)
        self.assertNotIn("plan.frame =", full)

    def test_flag_declared_default_on(self):
        """On by default since release 2 (real-app checks passed, bb69c8d)."""
        header = (RAMOSUS / "ramosus_workspace.h").read_text()
        source = (RAMOSUS / "ramosus_workspace.cc").read_text()
        self.assertIn("BASE_DECLARE_FEATURE(kRamosusIdentities);", header)
        self.assertIn("BASE_FEATURE(kRamosusIdentities, "
                      "base::FEATURE_ENABLED_BY_DEFAULT);", source)

    def test_target_registered_and_covered(self):
        build = (RAMOSUS / "tests/BUILD.gn").read_text()
        self.assertIn('":ramosus_identity_tests"', build)
        self.assertIn('executable("ramosus_identity_tests")', build)
        main_build = (RAMOSUS / "BUILD.gn").read_text()
        self.assertIn('"ramosus_identity_core.h"', main_build)
        test = self.TEST.read_text()
        for needle in ("BarStoredOrder()", "Gone/zz", "Default/a/b",
                       "HandoffReason::kCurrentFullscreen",
                       "HandoffReason::kTargetFullscreen",
                       "HandoffReason::kNoUsableFrame", "\\U0001F600",
                       "\\u3000", "SearchSpaces(u\"\", {})"):
            self.assertIn(needle, test)


class IdentityRuntimeContractTest(unittest.TestCase):
    """P2a runtime: merged Spaces bar and window handoff (kRamosusIdentities)."""

    RUNTIME = RAMOSUS / "ramosus_identities.cc"
    HEADER = RAMOSUS / "ramosus_identities.h"
    SPACES = RAMOSUS / "ramosus_spaces.cc"
    LITTLE = RAMOSUS / "ramosus_little.cc"

    def _function(self, text, signature, length=4000):
        start = text.index(signature)
        return text[start:start + length]

    def test_registered(self):
        main_build = (RAMOSUS / "BUILD.gn").read_text()
        self.assertIn('"ramosus_identities.cc"', main_build)
        self.assertIn('"ramosus_identities.h"', main_build)

    def test_gated_by_flag(self):
        runtime = self.RUNTIME.read_text()
        self.assertIn("base::FeatureList::IsEnabled(kRamosusIdentities)",
                      runtime)
        spaces = self.SPACES.read_text()
        ctor = self._function(spaces, "explicit SpaceSwitcher(", 1500)
        self.assertIn("if (IdentitiesEnabled()) {", ctor)
        self.assertIn("AddIdentityBarCallback(", ctor)
        rebuild = self._function(spaces, "  void Rebuild() {", 900)
        gate = rebuild.index("if (IdentitiesEnabled()) {")
        self.assertLess(gate, rebuild.index("IdentityBarFor(browser_)"))
        # Alone, the bar keeps its plain behaviour.
        self.assertIn("if (bar.HasOtherIdentities()) {", rebuild)

    def test_loads_every_identity_safely_and_stays_local(self):
        """As in Arc, every listed profile's Spaces are in the bar from launch:
        profiles are loaded (no window), never created, never a locked or
        left-out one, and kept loaded until deleted or teardown."""
        runtime = self.RUNTIME.read_text()
        for banned in ("CreateMultiProfileAsync", "GetOrCreateProfile",
                       "CreateProfileAsync", "OpenBrowserWindowForProfile(entry",
                       "Cookie", "PasswordStore", "HistoryService",
                       "ExtensionRegistry", "URLLoader", "net/",
                       "services/network"):
            self.assertNotIn(banned, runtime)
        self.assertIn("manager->GetLoadedProfiles()", runtime)
        self.assertIn("profile->IsRegularProfile()", runtime)
        load = self._function(runtime, "  void LoadEveryIdentity(", 1200)
        self.assertIn("if (!IdentitiesEnabled() || !OtherProfilesInBar()) {", load)
        for skip in ("entry->IsOmitted()", "entry->IsSigninRequired()",
                     "entry->IsEphemeral()", "manager->GetProfileByPath("):
            self.assertIn(skip, load)
        self.assertIn("LoadProfileByPath(entry->GetPath(), /*incognito=*/false",
                      load)
        start = self._function(runtime, "  void Start() {", 900)
        self.assertLess(start.index("manager_observation_.Observe(manager)"),
                        start.index("LoadEveryIdentity(manager)"))
        # Kept loaded with a scoped keep-alive, released on deletion/teardown.
        watch = self._function(runtime, "  void Watch(Profile* profile) {", 1400)
        self.assertIn("ScopedProfileKeepAlive::TryAcquire(", watch)
        unwatch = self._function(runtime, "  void Unwatch(Profile* profile) {", 600)
        self.assertIn("keep_alives_.erase(profile);", unwatch)
        teardown = self._function(runtime, "void OnProfileManagerDestroying()", 500)
        self.assertIn("keep_alives_.clear();", teardown)
        deletion = self._function(runtime, "void OnProfileMarkedForPermanentDeletion(", 400)
        self.assertIn("Unwatch(profile);", deletion)
        # Incognito and Guest windows keep the plain bar.
        bar = self._function(runtime, "IdentityBar IdentityBarFor(", 600)
        self.assertIn("!own->IsRegularProfile()", bar)
        self.assertIn("entry->IsOmitted()", runtime)

    def test_arc_import_keeps_one_window_with_flag(self):
        cc = (RAMOSUS / "ramosus_identities.cc").read_text()
        body = cc[cc.index("bool TuckAwayIdentityWindow("):]
        body = body[:body.index("\n}\n")]
        self.assertIn("!IdentitiesEnabled()", body)
        self.assertIn("HasModalSheet(browser)", body)
        self.assertIn("!keep_visible->GetWindow()->IsVisible()", body)
        # The window that stays is shown before the other is ordered out.
        self.assertLess(body.index("keep_visible->GetWindow()->Activate()"),
                        body.index("browser->GetWindow()->Hide()"))
        self.assertIn("RememberHidden(browser, keep_visible)", body)
        importer = (RAMOSUS / "ramosus_import.cc").read_text()
        # Another profile's window is ordered out as soon as it opens, before
        # its Spaces are filled in (no window per profile flashes up and
        # stays); a second try follows the commit.
        opened = importer[importer.index("void OnBrowserOpened("):]
        opened = opened[:opened.index("void OnSpacesChanged(")]
        self.assertLess(opened.index("TuckAwayIdentityWindow(browser, origin_.get())"),
                        opened.index("ImportCurrent(browser->GetWeakPtr())"))
        commit = importer[importer.index("void ImportCurrent("):]
        commit = commit[:commit.index("void CompleteCurrent(")]
        self.assertLess(commit.index("CommitToBrowser("),
                        commit.index("TuckAwayIdentityWindow("))
        # Arc's Default profile goes into this window: never tucked away.
        self.assertIn("plan.destination != importer::ArcDestination::kCurrent && origin_",
                      commit)
        # The whole import runs in the import sheet.
        sheet = importer[importer.index("void ShowArcProfileSheet("):]
        self.assertIn("ShowImportSheet(", sheet)

    def test_no_startup_profile_picker_with_flag(self):
        patch = (REPO / "mac/patches/after-linux/"
                 "0016-ramosus-identities-no-startup-profile-picker.patch").read_text()
        self.assertIn("+++ b/chrome/browser/ui/profiles/profile_picker.cc", patch)
        self.assertIn("+  if (mori::IdentitiesEnabled()) {\n"
                      "+    return StartupProfileMode::kBrowserWindow;", patch)
        # Right after the forced-picker policy check (the hunk's context), so
        # a forced picker policy still wins.
        hunk = patch[patch.index("@@ -181"):]
        self.assertLess(hunk.index("     return StartupProfileMode::kProfilePicker;"),
                        hunk.index("mori::IdentitiesEnabled()"))

    def test_handoff_shows_target_before_hiding(self):
        runtime = self.RUNTIME.read_text()
        body = self._function(runtime, "void FinishHandoff(", 3000)
        self.assertLess(body.index("window->Show();"),
                        body.index("from->GetWindow()->Hide();"))
        hide_guard = body[body.index("if (!plan.hide_current"):
                          body.index("from->GetWindow()->Hide();")]
        self.assertIn("HasModalSheet(from)", hide_guard)
        self.assertIn("DisplayStillThere(plan.display_id)", body)
        self.assertIn("RememberHidden(from, target)", body)
        self.assertIn("identity::PlanHandoff(", runtime)
        self.assertIn("profiles::OpenBrowserWindowForProfile(", runtime)

    def test_hidden_windows_stay_reachable(self):
        runtime = self.RUNTIME.read_text()
        closed = self._function(runtime, "void OnBrowserClosed(", 3500)
        self.assertLess(closed.index("if (Quitting())"),
                        closed.index("PostTask("))
        # Closing the window on screen closes the windows hidden behind it
        # (owner: closing one window showed another Space's window).
        self.assertIn("entry.stands_in == closed", closed)
        self.assertIn("window->GetWindow()->Close();", closed)
        self.assertLess(closed.index("HasLeavePrompt(window)"),
                        closed.index("window->GetWindow()->Close();"))
        remember = self._function(runtime, "  void RememberHidden(", 900)
        # A -> B -> C: every hidden window follows the one on screen.
        self.assertIn("entry.stands_in = to;", remember)
        reshow = self._function(runtime, "void MaybeReshowHidden() {", 1200)
        self.assertIn("identity::ShouldReshowHidden(", reshow)
        self.assertIn("window->IsMinimized()", reshow)
        self.assertIn("recent->GetWindow()->Show();", reshow)
        self.assertIn("identity::PickTargetWindow(", runtime)
        self.assertIn("OnProfileManagerDestroying() override", runtime)

    def test_bar_order_is_local_settings(self):
        little = self.LITTLE.read_text()
        setter = self._function(little, "void set_identity_bar_order(", 300)
        self.assertIn("if (!loaded_) {", setter)
        self.assertIn("identity::SanitizeBarKeys(", setter)
        self.assertIn('FindList("identity_bar_order")', little)
        sync = (RAMOSUS / "ramosus_sync_sources.cc").read_text()
        self.assertNotIn("identity_bar_order", sync)
        self.assertNotIn("IdentityBarOrder", sync)
        spaces = self.SPACES.read_text()
        drop = self._function(spaces, "  void DropMerged(", 1500)
        self.assertIn("identity::OwnSpaceAfter(", drop)
        self.assertIn("SetIdentityBarOrderFor(", drop)

    def test_other_identity_chips_are_managed_in_their_profile(self):
        # Owner: every Space should be manageable from the bar. Another
        # Identity's chip gets Edit/Delete too, acting on that profile's
        # Spaces store only.
        spaces = self.SPACES.read_text()
        body = self._function(spaces, "  void RebuildMerged(", 2600)
        self.assertIn("chip->set_context_menu_controller(this);\n      if (own) {",
                      body)
        self.assertIn("chip->set_mark(*entry.mark);", body)
        self.assertIn("chip_others_[chip] = {entry.space.profile_key", body)
        execute = self._function(spaces, "  void ExecuteCommand(int command_id", 1600)
        self.assertIn("PromptDeleteSpaceIn(browser_, other, menu_target_);", execute)
        self.assertIn("ShowEditSpace(browser_, menu_target_,", execute)
        delete = self._function(spaces, "void PromptDeleteSpaceIn(", 4500)
        self.assertIn("SpaceStore::For(profile)", delete)
        self.assertIn("Each profile keeps at least one Space", delete)
        # The Space list manages every profile's Spaces too.
        sheet = self.LIST.read_text() if hasattr(self, "LIST") else \
            (RAMOSUS / "ramosus_space_list.cc").read_text()
        self.assertIn("PromptDeleteSpaceIn(browser_, profile, target.space_id);", sheet)
        self.assertIn("ShowEditSpace(browser_, target.space_id, rows_[index], profile);",
                      sheet)

    def test_runtime_helpers_covered(self):
        test = (RAMOSUS / "tests/ramosus_identity_test.cc").read_text()
        for needle in ("RuntimeBookkeeping();", "MoveBarKey(", "OwnSpaceAfter(",
                       "PickTargetWindow(", "ShouldReshowHidden(0, 2, true)",
                       "kMaxStoredBarKeys", '"Default 2/b"'):
            self.assertIn(needle, test)


class SpaceListContractTest(unittest.TestCase):
    """P2b: Space search in the command bar and the Space list sheet."""

    RUNTIME = RAMOSUS / "ramosus_identities.cc"
    HEADER = RAMOSUS / "ramosus_identities.h"
    COMMANDS = RAMOSUS / "ramosus_commands.cc"
    COMMAND_BAR = RAMOSUS / "ramosus_command_bar.cc"
    LIST = RAMOSUS / "ramosus_space_list.cc"
    SPACES = RAMOSUS / "ramosus_spaces.cc"
    CORE = RAMOSUS / "ramosus_identity_core.h"

    def _function(self, text, signature, length=4000):
        start = text.index(signature)
        return text[start:start + length]

    def test_registered(self):
        self.assertIn('"ramosus_space_list.cc"',
                      (RAMOSUS / "BUILD.gn").read_text())
        header = self.HEADER.read_text()
        for decl in ("void ShowSpaceList(BrowserWindowInterface* browser);",
                     "bool SpaceSearchAvailable(",
                     "SpaceCatalog SpaceCatalogFor(",
                     "void SwitchToIdentitySpaceSoon("):
            self.assertIn(decl, header)

    def test_search_gated_by_flag_and_regular_profiles(self):
        runtime = self.RUNTIME.read_text()
        gate = self._function(runtime, "bool SpaceSearchAvailable(", 400)
        self.assertIn("!IdentitiesEnabled()", gate)
        self.assertIn("profile->IsRegularProfile()", gate)
        catalog = self._function(runtime, "SpaceCatalog SpaceCatalogFor(", 400)
        self.assertIn("if (!SpaceSearchAvailable(browser)) {", catalog)
        # Recency stays in memory: never written to a file or pref.
        for banned in ("recent_spaces", "SetRecent", "WriteFile"):
            self.assertNotIn(banned, runtime)
        self.assertIn("identity::NoteRecent(recent_, key)", runtime)

    def test_command_bar_uses_core_search_and_handoff(self):
        commands = self.COMMANDS.read_text()
        merge = self._function(commands, "std::vector<CommandItem> WithSpaceMatches(",
                               2000)
        self.assertIn("!SpaceSearchAvailable(browser)", merge)
        self.assertIn("return commands;", merge)
        self.assertIn("identity::SearchSpaces(query, catalog.items)", merge)
        self.assertIn("identity::GoToTitle(", merge)
        self.assertIn("identity::kStrongSpaceScore", merge)
        # Activation reuses the P2a entry point; no second handoff.
        self.assertIn("&SwitchToIdentitySpaceSoon", merge)
        for banned in ("FinishHandoff", "PlanHandoff", "->Hide()"):
            self.assertNotIn(banned, commands)
        # With search on, the per-Space "Switch to" rows are not repeated,
        # and "All Spaces" opens the list.
        self.assertIn("if (space_search) {\n          continue;", commands)
        self.assertIn('action(u"All Spaces"', commands)
        bar = self.COMMAND_BAR.read_text()
        self.assertIn("WithSpaceMatches(browser_view_->browser()", bar)

    def test_sheet_behaviour(self):
        sheet = self.LIST.read_text()
        self.assertIn("Overlay::Layer::kPageSheet", sheet)
        self.assertIn("identity::BuildSpaceList(", sheet)
        self.assertIn("identity::StepSelection(", sheet)
        for key in ("VKEY_DOWN", "VKEY_UP", "VKEY_RETURN", "VKEY_ESCAPE"):
            self.assertIn(key, sheet)
        self.assertIn("identity::RowAccessibleName(", sheet)
        self.assertIn("SwitchToIdentitySpaceSoon(", sheet)
        for banned in ("FinishHandoff", "LoadProfileByPath", "Cookie",
                       "HistoryService", "URLLoader"):
            self.assertNotIn(banned, sheet)
        show = self._function(sheet, "void ShowSpaceList(", 300)
        self.assertIn("if (!SpaceSearchAvailable(browser)) {", show)

    def test_sheet_follows_spacing_scale(self):
        sheet = self.LIST.read_text()
        values = dict(re.findall(r"constexpr int (k\w+) = (\d+);", sheet))
        self.assertEqual(values["kPanelPadding"], "24")
        self.assertEqual(values["kCaptionGap"], "8")
        self.assertEqual(values["kGroupGap"], "24")
        self.assertGreaterEqual(int(values["kRowHeight"]), 44)
        for name in ("kTitleGap", "kFieldGap", "kRowInset", "kRowGap"):
            self.assertIn(int(values[name]), (4, 8, 12, 16, 24, 32), name)

    def test_overflow_opens_list_only_with_flag(self):
        spaces = self.SPACES.read_text()
        show_all = self._function(spaces, "  void ShowAll() {", 600)
        gate = show_all.index("if (SpaceSearchAvailable(browser_)) {")
        self.assertLess(gate, show_all.index("ShowSpaceList(browser_);"))
        self.assertLess(gate, show_all.index("menu_model_.Clear();"))

    def test_core_helpers_covered(self):
        core = self.CORE.read_text()
        for fn in ("NoteRecent(", "RecencyRanks(", "SearchItemsFor(",
                   "GoToTitle(", "RowAccessibleName(", "BuildSpaceList(",
                   "StepSelection("):
            self.assertIn("inline", core[core.index(fn) - 60:core.index(fn)])
        test = (RAMOSUS / "tests/ramosus_identity_test.cc").read_text()
        self.assertIn("SpaceListAndCommands();", test)
        for needle in ("NoteRecent(", "RecencyRanks(", "BuildSpaceList(",
                       "StepSelection(", "GoToTitle(", "kStrongSpaceScore"):
            self.assertIn(needle, test)


class LinkRulesAndSharingRuntimeContractTest(unittest.TestCase):
    """P3 at runtime: link routing, Profiles settings, Favorites sharing."""

    LINKS = RAMOSUS / "ramosus_identity_links.cc"
    LINKS_H = RAMOSUS / "ramosus_identity_links.h"
    LITTLE = RAMOSUS / "ramosus_little.cc"
    SETTINGS = RAMOSUS / "ramosus_settings.cc"
    IDENTITIES = RAMOSUS / "ramosus_identities.cc"
    CORE = RAMOSUS / "ramosus_link_routing_core.h"

    @staticmethod
    def _function(text, start, length):
        index = text.index(start)
        return text[index:index + length]

    def test_registered(self):
        build = (RAMOSUS / "BUILD.gn").read_text()
        self.assertIn('"ramosus_identity_links.cc"', build)
        self.assertIn('"ramosus_identity_links.h"', build)

    def test_hook_routes_only_with_flag(self):
        little = self.LITTLE.read_text()
        should = self._function(little, "bool ShouldOpenInLittle(", 700)
        self.assertIn("IdentitiesEnabled() && RouteLinkFrom(", should)
        # Without the flag the decision is the old one.
        self.assertIn("return LinksOpenInLittle(browser->GetProfile());",
                      should)
        self.assertIn("IsOffTheRecord()", should)
        open_little = self._function(little, "void OpenLittle(Profile*", 500)
        self.assertIn("if (IdentitiesEnabled()) {", open_little)
        self.assertIn("OpenRoutedLink(", open_little)
        self.assertIn("OpenLittleWindow(profile, url);", open_little)
        # The patch still calls the same two functions.
        patch = (REPO / "linux/patches/"
                 "0016-ramosus-links-from-other-apps.patch").read_text()
        self.assertIn("mori::ShouldOpenInLittle(browser, tab.url)", patch)
        self.assertIn("mori::OpenLittle(profile_, tab.url);", patch)

    def test_route_is_gated_and_host_only(self):
        links = self.LINKS.read_text()
        route = self._function(links, "std::optional<routing::Destination> "
                               "RouteLinkFrom(", 900)
        self.assertIn("if (!IdentitiesEnabled() || !from || "
                      "!from->IsRegularProfile()) {", route)
        self.assertIn("if (!store.loaded()) {", route)
        # The sending app is not known: app rules never match.
        self.assertIn("/*source_app=*/std::string_view()", route)
        self.assertIn("ListedEntry(destination->profile_key)", route)

    def test_unloaded_profile_is_loaded_and_failures_fall_back(self):
        links = self.LINKS.read_text()
        open_routed = self._function(links, "void OpenRoutedLink(", 1700)
        self.assertIn("LoadProfileByPath(", open_routed)
        self.assertIn("/*incognito=*/false", open_routed)
        self.assertIn("OpenAsBefore(from_path, url);", open_routed)
        as_before = self._function(links, "void OpenAsBefore(", 700)
        self.assertIn("LinksOpenInLittle(from)", as_before)
        self.assertIn("OpenLittleWindow(from, url);", as_before)
        in_window = self._function(links, "void OpenInWindow(", 900)
        # A missing Space or unread Spaces: the shown Space.
        self.assertIn("SpacesReady(profile)", in_window)
        self.assertIn("HasSpace(profile, space_id)", in_window)

    def test_store_is_local_and_never_synced(self):
        links = self.LINKS.read_text()
        self.assertIn('"Ramosus Identities.json"', links)
        self.assertIn("user_data_dir()", links)
        sync = (RAMOSUS / "ramosus_sync_sources.cc").read_text()
        for key in ("Ramosus Identities", "link_rules", "favorites_sharing",
                    "shared_favorites"):
            self.assertNotIn(key, sync)
        includes = "\n".join(re.findall(r'#include "([^"]+)"', links))
        for banned in ("net/", "network", "url_loader", "cookie", "password",
                       "history", "extensions/"):
            self.assertNotIn(banned, includes.lower())
        for banned in ("CookieManager", "PasswordStore", "HistoryService",
                       "ExtensionRegistry", "SimpleURLLoader"):
            self.assertNotIn(banned, links)

    def test_writes_wait_for_the_file(self):
        links = self.LINKS.read_text()
        for start in ("  void SetRules(", "  void SetSharing(", "  void Save() {"):
            body = self._function(links, start, 160)
            self.assertIn("!loaded_", body, start)

    def test_favorites_move_only_address_and_title(self):
        links = self.LINKS.read_text()
        turn = self._function(links, "  bool TakeFavoritesTurn(", 4200)
        self.assertIn("routing::FavoritesSharing::kShared", turn)
        self.assertIn("SharedCount() < 2", turn)
        self.assertIn("SessionRestore::IsRestoring(profile)", turn)
        self.assertIn("routing::SyncProfileFavorites(", turn)
        self.assertIn("/*select=*/false, /*pin=*/true", turn)
        self.assertIn("set_virtual_url(GURL(entry.url))", turn)
        self.assertIn("set_title(base::UTF8ToUTF16(entry.title))", turn)
        # Nothing is ever removed from a profile.
        for banned in ("CloseWebContentsAt", "DetachTab", "CloseTab"):
            self.assertNotIn(banned, links)
        core = self.CORE.read_text()
        self.assertIn("inline ProfileFavoritesSync SyncProfileFavorites(",
                      core)
        test = (RAMOSUS / "tests/ramosus_link_routing_test.cc").read_text()
        self.assertIn("ProfileFavoritesSyncStep();", test)
        for needle in ("declined", "to_add", "ParseIdLists",
                       "SerializeFavorites"):
            self.assertIn(needle, test)

    def test_directory_feeds_turns(self):
        identities = self.IDENTITIES.read_text()
        self.assertIn("StartIdentityLinks();", identities)
        self.assertIn("NoteBrowserCreatedForFavorites(browser);", identities)
        self.assertIn("const std::string key = IdentityKeyOf(profile);\n"
                      "    ForgetFavoritesTurn(key);", identities)
        links = self.LINKS.read_text()
        start = self._function(links, "void StartIdentityLinks() {", 120)
        self.assertIn("if (IdentitiesEnabled()) {", start)
        created = self._function(links, "void NoteBrowserCreatedForFavorites(",
                                 200)
        self.assertIn("if (!IdentitiesEnabled() || !browser) {", created)

    def test_settings_section_behind_flag(self):
        settings = self.SETTINGS.read_text()
        profiles = self._function(settings, "  void BuildProfiles(", 2600)
        self.assertIn("if (IdentitiesEnabled()) {\n      BuildIdentities(column);",
                      profiles)
        save = self._function(settings, "  void SaveRule() {", 600)
        self.assertIn("routing::NormalizeHostPattern(", save)
        build = self._function(settings, "  void BuildIdentities(", 4000)
        for text in ('u"Favorites"', 'u"Links from other apps"', 'u"Own"',
                     'u"Shared"', "SetFavoritesSharing(", "LinkRules()",
                     'u"Add Rule…"'):
            self.assertIn(text, build)
        form = self._function(settings, "  void RuleForm(", 4000)
        for text in ('u"Site"', 'u"Open in profile"', 'u"Space"',
                     'u"Little window"', 'u"Current Space"'):
            self.assertIn(text, form)
        # No app field: rules by the sending app cannot work yet.
        self.assertNotIn("source_app = base::UTF16ToUTF8", settings)
        row = self._function(settings, "  void RuleRow(", 900)
        self.assertIn("SetMinimumCrossAxisSize(kSpaceRowMinHeight)", row)
        self.assertIn("SetBetweenChildSpacing(8)", row)
        # Label -> control 16 (SPACING.md): 8 margin + 8 spacing.
        self.assertIn("SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 8))",
                      row)


class DeveloperModeContractTest(unittest.TestCase):
    """PROFILES_SPEC 4: Developer Mode per Space (gated by RamosusStudio)."""

    CORE = RAMOSUS / "ramosus_spaces_core.h"
    SPACES = RAMOSUS / "ramosus_spaces.cc"
    SPACES_H = RAMOSUS / "ramosus_spaces.h"
    EDITOR = RAMOSUS / "ramosus_space_editor.cc"
    STUDIO = RAMOSUS / "ramosus_studio.cc"
    TEST = RAMOSUS / "tests/ramosus_spaces_test.cc"
    SPEC = REPO / "docs/ramosus/PROFILES_SPEC.md"

    def _function(self, text, signature, length=4000):
        start = text.index(signature)
        return text[start:start + length]

    def test_store_field_is_backward_compatible(self):
        core = self.CORE.read_text()
        self.assertIn("bool developer = false;", core)
        # Written only when on, read leniently (old files stay readable).
        self.assertIn('if (space.developer) {\n      dict.Set("developer", true);',
                      core)
        self.assertIn('dict->FindBool("developer").value_or(false)', core)
        # The format version does not move: older builds still read the file.
        self.assertIn("inline constexpr int kFormatVersion = 1;", core)
        for name in ("inline bool SetDeveloper(", "inline bool IsDeveloper("):
            self.assertIn(name, core)

    def test_store_change_is_unit_tested(self):
        test = self.TEST.read_text()
        self.assertIn("void DeveloperMode() {", test)
        self.assertIn("  DeveloperMode();", test)
        self.assertIn('"developer":"yes"', test)

    def test_runtime_api(self):
        header = self.SPACES_H.read_text()
        for decl in ("void SetSpaceDeveloper(", "bool ShownSpaceIsDeveloper(",
                     "bool developer = false);"):
            self.assertIn(decl, header)
        spaces = self.SPACES.read_text()
        setter = self._function(spaces, "void SetSpaceDeveloper(", 400)
        self.assertIn("spaces::SetDeveloper(", setter)
        self.assertIn("store->Changed();", setter)
        shown = self._function(spaces, "bool ShownSpaceIsDeveloper(", 300)
        self.assertIn("ShownSpaceIdFor(browser)", shown)
        create = self._function(spaces, "std::optional<std::string> CreateSpaceWith(", 1400)
        self.assertIn("space->developer = developer;", create)

    def test_switch_only_with_studio(self):
        editor = self.EDITOR.read_text()
        self.assertIn('u"Developer Mode"', editor)
        self.assertIn('u"Shows Ramosus Studio on every site in this Space"',
                      editor)
        # Both the Create Space sheet and Edit Space, each behind Studio and
        # kRamosusIdentities (PROFILES_SPEC 4.1).
        gate = "if (studio::StudioEnabled() && IdentitiesEnabled()) {"
        self.assertEqual(editor.count(gate), 2)
        self.assertNotIn("if (studio::StudioEnabled()) {", editor)
        sheet = self._function(editor, "  CreateSpaceSheet(BrowserWindowInterface* browser,", 9000)
        self.assertIn(gate, sheet)
        self.assertIn("std::make_unique<DeveloperModeRow>", sheet)
        popover = self._function(editor, "  SpaceEditorView(BrowserWindowInterface* browser,\n                  std::string id,", 4500)
        self.assertIn(gate, popover)
        # It edits the Space's own profile (another Identity's, from the
        # Space list or the merged bar).
        self.assertIn("SetSpaceDeveloper(profile_, id_, on)", editor)
        # Another profile's Space carries the choice too.
        self.assertIn("/*use_lone_space=*/new_profile_, developer_);", editor)

    def test_switch_follows_spacing(self):
        editor = self.EDITOR.read_text()
        self.assertIn("constexpr int kSwitchTarget = 44;", editor)
        self.assertIn("constexpr int kHintGap = 2;", editor)
        self.assertIn("constexpr int kLabelToControl = 16;", editor)
        self.assertIn("ax::mojom::Role::kSwitch", editor)

    def test_studio_honours_policy_and_schemes(self):
        studio = self.STUDIO.read_text()
        should = self._function(studio, "  bool ShouldBeOn(const GURL& url) {", 2400)
        # Feature, http(s) and the DevTools policy come before the Space mode.
        self.assertLess(should.index("!StudioEnabled() || !url.SchemeIsHTTPOrHTTPS()"),
                        should.index("routing::ShouldStudioRunFor("))
        self.assertLess(should.index("IsInspectionAllowed(profile, url)"),
                        should.index("routing::ShouldStudioRunFor("))
        self.assertLess(should.index("manual_off_"),
                        should.index("routing::ShouldStudioRunFor("))
        in_dev = self._function(studio, "  bool InDeveloperSpace() {", 600)
        self.assertIn("if (!IdentitiesEnabled()) {\n      return false;", in_dev)
        self.assertIn("IsRegularProfile()", in_dev)
        self.assertIn("TYPE_NORMAL", in_dev)
        self.assertIn("ShownSpaceIsDeveloper(browser)", in_dev)

    def test_studio_reevaluates_on_space_switch(self):
        studio = self.STUDIO.read_text()
        self.assertIn("spaces_changed_ = AddSpacesChangedCallback(", studio)
        self.assertIn("helper->RefreshSpaceMode();", studio)
        refresh = self._function(studio, "  void RefreshSpaceMode() {", 200)
        self.assertIn("InDeveloperSpace() != developer_space_", refresh)

    def test_spec_records_flags_and_deferral(self):
        spec = self.SPEC.read_text()
        self.assertIn("kRamosusStudio", spec)
        self.assertIn("P4", spec)
        self.assertIn("OTRProfileID::CreateUnique", spec)
        self.assertIn("ST4", spec)


class ReviewFixesContractTest(unittest.TestCase):
    """Fixes from the 2026-12-13 review of the Identities changes."""

    LINKS = RAMOSUS / "ramosus_identity_links.cc"
    LINKS_H = RAMOSUS / "ramosus_identity_links.h"
    RUNTIME = RAMOSUS / "ramosus_identities.cc"
    CORE = RAMOSUS / "ramosus_link_routing_core.h"
    TEST = RAMOSUS / "tests/ramosus_link_routing_test.cc"
    SPACES = RAMOSUS / "ramosus_spaces.cc"
    SETTINGS = RAMOSUS / "ramosus_settings.cc"
    STUDIO = RAMOSUS / "ramosus_studio.cc"
    EVENTS_H = RAMOSUS / "ramosus_window_events.h"
    EVENTS_MAC = RAMOSUS / "ramosus_window_events_mac.mm"
    SPEC = REPO / "docs/ramosus/PROFILES_SPEC.md"

    def _function(self, text, signature, length=3000):
        start = text.index(signature)
        return text[start:start + length]

    def test_locked_profile_never_gets_a_direct_window(self):
        links = self.LINKS.read_text()
        helper = self._function(links, "bool SigninRequired(", 300)
        self.assertIn("entry->IsSigninRequired()", helper)
        open_in = self._function(links, "void OpenInProfile(", 900)
        # The lock check comes before the Little branch.
        self.assertLess(open_in.index("SigninRequired(IdentityKeyOf(profile))"),
                        open_in.index("if (destination.little) {"))
        self.assertLess(open_in.index("SigninRequired("),
                        open_in.index("OpenLittleWindow(profile, url);"))
        routed = self._function(links, "void OpenRoutedLink(", 1500)
        self.assertLess(routed.index("SigninRequired(destination.profile_key)"),
                        routed.index("manager->LoadProfileByPath("))

    def test_opened_window_is_checked_before_use(self):
        links = self.LINKS.read_text()
        open_in = self._function(links, "void OpenInProfile(", 3000)
        self.assertIn("!IsTabWindowOf(opened, profile)", open_in)
        runtime = self.RUNTIME.read_text()
        switch = self._function(runtime, "void SwitchToIdentitySpace(", 6000)
        self.assertIn("IsHandoffWindow(opened) && opened->GetProfile() == profile",
                      switch)
        self.assertIn("FirstHandoffWindowOf(profile)", switch)
        finish = self._function(runtime, "void FinishHandoff(", 700)
        self.assertIn("!IsHandoffWindow(target)", finish)
        self.assertIn("IsRegularProfile()", finish)

    def test_one_window_by_default(self):
        # Owner (2026-12-15): the window swap makes the screen jump; one
        # profile. Other profiles' Spaces stay out of the bar unless the flag
        # is on, and an Arc import goes into the current profile.
        runtime = self.RUNTIME.read_text()
        bar = self._function(runtime, "IdentityBar IdentityBarFor(", 3000)
        self.assertLess(bar.index("if (OtherProfilesInBar()) {"),
                        bar.index("add(profile, /*is_current=*/false);"))
        importer = (RAMOSUS / "ramosus_import.cc").read_text()
        plan = self._function(importer, "std::vector<importer::ArcProfileImport> PlanFor(", 1500)
        self.assertLess(plan.index("kRamosusSpacesFromOtherProfiles"),
                        plan.index("PlanArcImportIntoOneProfile("))
        spaces = self.SPACES.read_text()
        copier = self._function(spaces, "class SpaceCopier {", 6000)
        # Only existing files are read (no starter file written into another
        # profile's folder), and what was copied is remembered.
        self.assertIn("base::PathExists(file)", copier)
        self.assertIn("MarkSpaceCopied(", copier)
        self.assertIn("spaces::CopySpacesFrom(", copier)
        self.assertNotIn("Remove(", copier)
        commands = (RAMOSUS / "ramosus_commands.cc").read_text()
        self.assertIn('u"Copy Spaces from Other Profiles"', commands)

    def test_new_window_opens_in_place(self):
        runtime = self.RUNTIME.read_text()
        switch = self._function(runtime, "void SwitchToIdentitySpace(", 6000)
        self.assertLess(switch.index("directory.ExpectWindow("),
                        switch.index("profiles::OpenBrowserWindowForProfile("))
        created = self._function(runtime, "  void OnBrowserCreated(", 1200)
        self.assertIn("expected_frames_.find(IdentityKeyOf(profile))", created)
        self.assertIn("SetBounds(frame)", created)

    def test_opening_wait_ends_by_itself(self):
        runtime = self.RUNTIME.read_text()
        self.assertIn("constexpr base::TimeDelta kOpeningTimeout", runtime)
        begin = self._function(runtime, "  int BeginOpening(", 700)
        self.assertIn("PostDelayedTask(", begin)
        self.assertIn("kOpeningTimeout", begin)
        end = self._function(runtime, "  void EndOpening(", 300)
        self.assertIn("it->second == token", end)

    def test_hidden_windows_come_back_on_quit(self):
        runtime = self.RUNTIME.read_text()
        self.assertIn("chrome::AddClosingAllBrowsersCallback(", runtime)
        closing = self._function(runtime, "  void OnClosingAllBrowsers(bool closing) {", 2500)
        # Only a window with a "Leave site?" prompt comes back on quit, and
        # the next launch opens only the profiles that were on screen.
        self.assertIn("ShowInactive()", closing)
        self.assertLess(closing.index("HasLeavePrompt(browser)"),
                        closing.index("ShowInactive()"))
        self.assertIn("prefs::kProfilesLastActive", closing)
        self.assertIn("!IsHidden(browser)", closing)
        reshow = self._function(runtime, "  void MaybeReshowHidden() {", 1500)
        self.assertIn("IsAppHidden()", reshow)
        self.assertIn("if (IsAppActive()) {", reshow)
        self.assertIn("ShowInactive()", reshow)
        self.assertIn("bool IsAppHidden();", self.EVENTS_H.read_text())
        mac = self.EVENTS_MAC.read_text()
        self.assertIn("NSApp.hidden", mac)
        self.assertIn("NSApp.active", mac)

    def test_favorite_addresses_are_normalized(self):
        core = self.CORE.read_text()
        share = self._function(core, "inline std::optional<std::string> ShareableFavoriteUrl(", 1800)
        for call in ("ClearUsername()", "ClearPassword()", "ClearRef()",
                     "LooksSecretParam("):
            self.assertIn(call, share)
        links = self.LINKS.read_text()
        self.assertIn("routing::ShareableFavoriteUrl(url)", links)
        self.assertNotIn("FavoriteIdFor(url)", links)
        self.assertNotIn("url.spec(), title", links)
        test = self.TEST.read_text()
        self.assertIn("  ShareableFavoriteUrls();", test)

    def test_leaving_or_deleting_withdraws_contributions(self):
        links = self.LINKS.read_text()
        set_sharing = self._function(links, "  void SetSharing(", 1200)
        self.assertIn("routing::WithoutSoleContributions(group_, published_, key)",
                      set_sharing)
        forget = self._function(links, "  void ForgetProfile(", 1000)
        for text in ("WithoutSoleContributions(", "sharing_.erase(key)",
                     "published_.erase(key)", "declined_.erase(key)",
                     "rule.destination.profile_key == key", "pending_forget_"):
            self.assertIn(text, forget)
        self.assertIn("void ForgetIdentityLinksFor(", self.LINKS_H.read_text())
        runtime = self.RUNTIME.read_text()
        deletion = self._function(runtime, "  void OnProfileMarkedForPermanentDeletion(", 400)
        self.assertIn("ForgetIdentityLinksFor(IdentityKeyOf(profile))", deletion)
        self.assertIn("  SoleContributionsLeave();", self.TEST.read_text())

    def test_own_chip_switches_after_the_click(self):
        spaces = self.SPACES.read_text()
        entry = self._function(spaces, "  void SwitchEntry(", 300)
        self.assertIn("SwitchToIdentitySpaceSoon(browser_, profile_key, id);", entry)
        self.assertNotIn("SwitchToIdentitySpace(browser_", entry)

    def test_rule_edits_check_the_rule_is_unchanged(self):
        settings = self.SETTINGS.read_text()
        save = self._function(settings, "  void SaveRule() {", 1800)
        self.assertIn("rules[rule_edit_index_] != *rule_edit_original_", save)
        remove = self._function(settings, "  void RemoveRule(", 400)
        self.assertIn("rules[index] != expected", remove)

    def test_developer_mode_needs_identities(self):
        studio = self.STUDIO.read_text()
        self.assertIn("if (IdentitiesEnabled()) {\n      spaces_changed_ = AddSpacesChangedCallback(",
                      studio)
        spec = self.SPEC.read_text()
        self.assertIn("kRamosusStudio` と `kRamosusIdentities` の両方", spec)


if __name__ == "__main__":
    unittest.main()
