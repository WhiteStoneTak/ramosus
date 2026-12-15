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


class CommandBarHoverTest(unittest.TestCase):
    def test_rows_answer_the_pointer(self):
        # Owner: hovering the ⌘T suggestions showed nothing until clicked.
        bar = read("ramosus_command_bar.cc")
        row = bar[bar.index("class ResultRow : public views::Button {"):]
        row = row[:row.index("BEGIN_METADATA(ResultRow)")]
        self.assertIn("void StateChanged(ButtonState old_state) override", row)
        self.assertIn("GetState() == STATE_HOVERED", row)
        paint = row[row.index("void OnPaintBackground("):]
        self.assertIn("if (Hovered()) {", paint[:900])
        self.assertIn("SetTooltipText(address);", row)
        self.assertIn("match.destination_url.spec()", bar)


class RamosusSurfacesTest(unittest.TestCase):
    """Owner, 2026-12-15: the default-browser prompt and the extensions page
    looked like official Chromium; the store should be one click away."""

    def test_default_browser_card_follows_the_page(self):
        card = read("ramosus_default_browser.cc")
        self.assertIn("class DefaultBrowserCard : public views::ViewObserver", card)
        self.assertIn("void OnViewBoundsChanged(views::View* observed_view) override {", card)

    def test_no_session_restore_infobar(self):
        # Chromium's "Continue where you left off" bar points at Chromium's
        # settings; Ramosus restores Spaces itself.
        patch = (AFTER / "0019-ramosus-no-session-restore-infobar.patch").read_text()
        self.assertIn("+BASE_FEATURE(kSessionRestoreInfobar, base::FEATURE_DISABLED_BY_DEFAULT);", patch)

    def test_no_pdf_viewer_infobar(self):
        patch = (AFTER / "0020-ramosus-no-pdf-viewer-infobar.patch").read_text()
        self.assertIn("+BASE_FEATURE(kPdfInfoBar, base::FEATURE_DISABLED_BY_DEFAULT);", patch)

    def test_settings_open_switch_for_tests(self):
        settings = read("ramosus_settings.cc")
        self.assertIn('HasSwitch("ramosus-open-settings")', settings)
        self.assertIn("MaybeOpenSettingsFromCommandLine(browser);", read("ramosus_tab_list.cc"))

    def test_settings_switches_are_named_switches(self):
        settings = read("ramosus_settings.cc")
        self.assertIn("SetRole(ax::mojom::Role::kSwitch)", settings)
        self.assertIn("SetCheckedState(", settings)
        # Field names its switch after the row; an extension's switch carries
        # the extension's name.
        self.assertIn("ax::mojom::Role::kSwitch) {\n      added->GetViewAccessibility().SetName(label);", settings)
        self.assertIn("base::UTF8ToUTF16(extension.name())));", settings)

    def test_default_browser_card_replaces_the_info_bar(self):
        patch = (AFTER / "0017-ramosus-default-browser-card.patch").read_text()
        self.assertIn("+++ b/chrome/browser/ui/startup/default_browser_prompt/"
                      "default_browser_prompt_manager.cc", patch)
        # After Chromium's own "should we ask" check, before its surfaces.
        self.assertIn("     return false;\n   }\n \n+  // Ramosus", patch)
        self.assertIn("+  if (mori::ShowDefaultBrowserCard()) {", patch)
        card = read("ramosus_default_browser.cc")
        self.assertIn("UpdatePrefsForDismissedPrompt(profile_)", card)
        self.assertIn("StartSetAsDefault(", card)
        self.assertIn("CloseReason::kDismiss", card)
        self.assertIn("film::PaintSpectralRim(", card)

    def test_extensions_page_in_settings(self):
        patch = (AFTER / "0018-ramosus-extensions-in-settings.patch").read_text()
        self.assertIn("+++ b/chrome/browser/ui/chrome_pages.cc", patch)
        self.assertIn("+  if (mori::ShowExtensionsSettings(browser)) {", patch)
        settings = read("ramosus_settings.cc")
        build = settings[settings.index("  void BuildExtensions("):]
        build = build[:build.index("  void BuildPasswords(")]
        self.assertIn("ShouldDisplayInExtensionSettings(", build)
        self.assertIn('"https://chromewebstore.google.com/category/extensions"', build)
        self.assertIn('Open("chrome://extensions")', build)
        # Removing asks first; policy-installed ones can't be switched off.
        self.assertLess(build.index("ShowConfirmDialog("),
                        build.index("UninstallExtension("))
        self.assertIn("MustRemainEnabled(", build)

    def test_icloud_passwords_host_never_overwritten(self):
        hosts = read("ramosus_native_hosts.cc")
        self.assertIn('"com.apple.passwordmanager"', hosts)
        self.assertIn("chrome::DIR_USER_NATIVE_MESSAGING", hosts)
        self.assertIn("|| base::PathExists(manifest)", hosts)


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


class SecondRoundTest(unittest.TestCase):
    """The owner's second list (2026-12-12)."""

    def test_settings_and_command_bar_are_one_layer(self):
        settings = read("ramosus_settings.cc")
        show = settings[settings.index("  void Show(Category open_on) {"):]
        self.assertIn("HideCommandBar(browser_view_->browser());", show[:300])
        bar = read("ramosus_command_bar.cc")
        show_bar = bar[bar.index("bool ShowCommandBar(BrowserWindowInterface* browser"):]
        self.assertLess(show_bar.index("CloseSettings(browser);"),
                        show_bar.index("host->bar()->Show("))

    def test_settings_spacing_by_meaning(self):
        s = read("ramosus_settings.cc")
        value = lambda name: int(re.search(rf"constexpr int {name} = (\d+);", s).group(1))
        # Between groups clearly more than inside one; 44pt rows.
        self.assertGreaterEqual(value("kSpaceBetweenSections"),
                                3 * value("kSpaceTitleToCard"))
        self.assertGreaterEqual(value("kSpaceRowMinHeight"), 44)
        self.assertEqual(value("kSpaceCardInset") % 4, 0)
        # The section title lines up with the card's text.
        self.assertIn("gfx::Insets::VH(0, kSpaceCardInset)", s)
        # No hairline cutting a hint or buttons off the row they explain.
        self.assertIn("rows[i]->GetID() == kAttachedToRowAbove", s)

    def test_spaces_reorder_by_drag(self):
        spaces = read("ramosus_spaces.cc")
        self.assertIn("ExceededDragThreshold", spaces)
        drop = spaces[spaces.index("void OnChipDrag("):]
        drop = drop[:drop.index("\n  }\n")]
        self.assertIn("PostTask", drop)  # Moving rebuilds the chips.
        self.assertIn("MoveSpace(browser, id, before)", drop)
        self.assertIn("inline bool Move(Store& store", read("ramosus_spaces_core.h"))

    def test_import_keeps_the_source_order(self):
        imp = read("ramosus_import.cc")
        self.assertIn("OrderSpacesFirst(browser, imported_names);", imp)
        self.assertIn("inline void OrderFirst(Store& store", read("ramosus_spaces_core.h"))

    def test_globe_for_sites_without_icon(self):
        self.assertIn('mori::LucideIcon("globe")',
                      added("0014-ramosus-globe-for-sites-without-icon.patch"))

    def test_low_contrast_site_icons_follow_the_theme(self):
        patch = added("0015-ramosus-favicons-follow-theme.patch")
        self.assertIn("!is_monochrome_favicon_", patch)


class CreateSpaceTest(unittest.TestCase):
    """The Create Space sheet and accounts (docs/ramosus/PROFILES_SPEC.md)."""

    def test_new_space_opens_the_sheet_not_a_stock_dialog(self):
        spaces = read("ramosus_spaces.cc")
        prompt = spaces[spaces.index("void PromptNewSpace(BrowserWindowInterface* browser) {"):]
        prompt = prompt[:prompt.index("\n}\n")]
        self.assertIn("ShowCreateSpace(browser);", prompt)
        self.assertNotIn("NameDialog", prompt)

    def test_accounts_choices(self):
        editor = read("ramosus_space_editor.cc")
        for kind in ("kThisProfile", "kOtherProfile", "kNewProfile"):
            self.assertIn(f"AccountsChoice::Kind::{kind}", editor)
        self.assertIn("LoadProfileByPath", editor)
        self.assertIn("CreateMultiProfileAsync", editor)
        self.assertIn("OpenBrowserWindowForProfile", editor)
        # The word the user sees is "accounts", not "profile", first.
        self.assertIn('u"Separate accounts"', editor)

    def test_new_profile_reuses_its_first_space(self):
        editor = read("ramosus_space_editor.cc")
        self.assertIn("/*use_lone_space=*/new_profile_", editor)
        spaces = read("ramosus_spaces.cc")
        create = spaces[spaces.index("std::optional<std::string> CreateSpaceWith("):]
        self.assertIn("use_lone_space && store.spaces.size() == 1", create[:900])

    def test_sheet_spacing_on_the_scale(self):
        editor = read("ramosus_space_editor.cc")
        for name, value in (("kSheetPadding", 24), ("kSheetCaptionGap", 8),
                            ("kSheetGroupGap", 24)):
            self.assertIn(f"constexpr int {name} = {value};", editor)
