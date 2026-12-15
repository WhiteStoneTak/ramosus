"""Source-level welcome integration contracts; no browser or build checkout needed.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v

These checks catch wiring/security/asset regressions, not rendered behavior. In
particular the patch checks do NOT prove an absence of a one-frame startup flash;
that needs a built app and observation from process launch. Native journeys live
in e2e/test_onboarding.py. Keep these tests independent of generated vendor trees.
"""
import hashlib
from pathlib import Path
import re
import unittest


REPO = Path(__file__).resolve().parents[2]
WELCOME = REPO / "linux/ramosus/ramosus_onboarding.cc"
HEADER = REPO / "linux/ramosus/ramosus_onboarding.h"
PATCH = REPO / "mac/patches/after-linux/0004-ramosus-welcome-before-browser.patch"


def without_comments(source):
    # Keep strings intact (URLs in strings matter); remove actual C++ comments.
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|//[^\n]*|/\*[\s\S]*?\*/',
                  lambda m: " " if m[0].startswith(("//", "/*")) else m[0], source)


def patch_hunks(patch):
    """Return new-side hunk text, excluding removed lines and diff metadata."""
    hunks = []
    current = None
    for line in patch.splitlines():
        if line.startswith("@@ "):
            current = []
            hunks.append(current)
        elif current is not None and line.startswith((" ", "+")):
            current.append(line[1:])
    return ["\n".join(lines) for lines in hunks]


class WelcomeContractTest(unittest.TestCase):
    def test_pre_show_patch_returns_when_welcome_owns_presentation(self):
        patch = PATCH.read_text()
        self.assertIn("+++ b/chrome/browser/ui/views/frame/browser_view.cc", patch)
        hunks = patch_hunks(patch)
        guard = r"if\s*\(mori::MaybeShowOnboarding\(browser\(\)\)\)\s*\{\s*return;\s*\}"
        # Both entry points need the early return. A bare call would still flash
        # browser chrome; a late hook after RequestDeferShow is also insufficient.
        active = [h for h in hunks if "InitialWebUIManager::From(browser())" in h]
        inactive = [h for h in hunks if "void BrowserView::ShowInactive()" in h]
        self.assertEqual(len(active), 1)
        self.assertEqual(len(inactive), 1)
        self.assertRegex(without_comments(active[0]), guard +
                         r"\s*if \(auto\* manager = InitialWebUIManager::From\(browser\(\)\)\)")
        self.assertRegex(without_comments(inactive[0]),
                         r"void BrowserView::ShowInactive\(\)\s*\{\s*" + guard +
                         r"\s*if \(!browser_widget_->IsVisible\(\)\)")
        self.assertIn('#include "chrome/browser/ui/views/ramosus/ramosus_onboarding.h"',
                      "\n".join(hunks))

    def test_presentation_ownership_is_a_boolean_api(self):
        declaration = r"bool\s+MaybeShowOnboarding\(BrowserWindowInterface\*\s+browser\)"
        self.assertRegex(without_comments(HEADER.read_text()), declaration + r"\s*;")
        self.assertRegex(without_comments(WELCOME.read_text()), declaration + r"\s*\{")

    def test_welcome_is_native_and_has_no_remote_asset_or_script_bridge(self):
        source = without_comments(WELCOME.read_text())
        self.assertNotRegex(source, r"https?://|wss?://|data:text/html|javascript:")
        # A native stage must not quietly become embedded HTML or an executable
        # bridge. This is deliberately scoped to the welcome, not import code.
        self.assertNotRegex(source, r"\b(?:WebContents|WebView|WebUI|WebUIMessageHandler|"
                            r"ExecuteJavaScript|ExecuteJavaScriptForTests|"
                            r"SimpleURLLoader|URLLoaderFactory)\b")
        self.assertNotIn("constrained_window::CreateBrowserModalDialogViews", source)
        self.assertNotRegex(source, r"SetModalType\(ui::mojom::ModalType::kWindow\)")

    def test_installed_browser_choices_are_independent(self):
        source = without_comments(WELCOME.read_text())
        importer = without_comments(
            (REPO / "linux/ramosus/ramosus_import.cc").read_text())
        mac_importer = (REPO / "linux/ramosus/ramosus_import_mac.mm").read_text()
        self.assertNotIn("kOthers", source)
        for choice in ("kArc", "kChrome", "kSafari", "kZen", "kFirefox"):
            self.assertIn(f"Choice::{choice}", source)
        self.assertIn("StatusFor(choice, statuses) != SourceStatus::kNotFound",
                      source)
        self.assertIn("ImportSourceIcon", source)
        self.assertIn("ImportSource::kChrome", source)
        self.assertIn("ImportSource::kSafari", source)
        self.assertNotIn("IDC_IMPORT_SETTINGS", source)
        # Every Chrome profile (one window, 2026-12-15), in the import sheet.
        self.assertIn("base::BindOnce(&ReadChromeProfiles)", importer)
        self.assertIn("ImportSafari(browser->GetWeakPtr())", importer)
        self.assertIn('@"com.google.Chrome"', mac_importer)
        self.assertIn('@"com.apple.Safari"', mac_importer)
        self.assertIn("URLForApplicationWithBundleIdentifier", mac_importer)

    def test_arc_multi_import_creates_separate_ready_ramosus_profiles(self):
        importer_source = (REPO / "linux/ramosus/ramosus_import.cc").read_text()
        importer = without_comments(importer_source)
        parser = without_comments(
            (REPO / "linux/ramosus/ramosus_import_parser.h").read_text())
        spaces = without_comments(
            (REPO / "linux/ramosus/ramosus_spaces.cc").read_text())
        # The import sheet replaced the chain of system dialogs: profiles are
        # chosen as cards, then each card shows its progress.
        self.assertIn("ShowImportSheet(", importer)
        self.assertNotIn("ShowMultiSelectionDialog", importer)
        self.assertIn("sheet_->SetCardState(", importer)
        self.assertIn("sheet_->ShowFinished(", importer)
        self.assertIn("PlanArcProfileImports", parser)
        self.assertIn("ProfileManager::CreateMultiProfileAsync", importer)
        # Arc's Default profile goes into this window's profile; an Arc
        # profile imported before goes back to the same Ramosus profile.
        self.assertIn("case importer::ArcDestination::kCurrent:", importer)
        self.assertIn("LoadProfileByPath(", importer)
        self.assertIn("SetArcImportTarget(origin_profile_, plan.source.id", importer)
        self.assertIn("profiles::OpenBrowserWindowForProfile", importer)
        # Opening an ordinary window avoids restarting first-run onboarding for
        # every destination. Each target must be ready before its own commit.
        self.assertIn("/*is_new_profile=*/false", importer_source)
        self.assertIn("SpacesReady(browser->GetProfile())", importer)
        self.assertIn("AddSpacesChangedCallback", importer)
        self.assertIn("imported.favorites = std::move(plan.source.favorites)",
                      importer)
        self.assertIn("imported.spaces = std::move(plan.source.spaces)", importer)
        # The same runner imports several Firefox or Zen profiles too.
        self.assertIn("CommitToBrowser(browser.get(), source_", importer)
        self.assertIn("failed_profiles_", importer)
        # The result lands in the window left on screen: the last imported
        # one, or (Arc-style Identities) the origin, whose bar shows them all.
        self.assertIn("browser->GetWindow()->Activate()", importer)
        self.assertIn("TuckAwayIdentityWindow(browser.get(), origin_.get())", importer)

    def test_arc_icons_map_only_to_icons_ramosus_has(self):
        parser = (REPO / "linux/ramosus/ramosus_import_parser.h").read_text()
        table = parser[parser.index("inline std::string ArcIconToLucide("):]
        table = table[:table.index("};")]
        targets = re.findall(r'\{"[\w-]+", "([\w-]+)"\}', table)
        self.assertGreater(len(targets), 10)
        lucide = (REPO / "linux/ramosus/ramosus_lucide_icons.inc").read_text()
        for name in targets:
            self.assertIn(f'"{name}"', lucide, name)

    def test_settings_import_lists_only_installed_browsers(self):
        settings = (REPO / "linux/ramosus/ramosus_settings.cc").read_text()
        body = settings[settings.index("  void BuildImport(views::View* column) {"):]
        body = body[:body.index("  void BuildAbout(")]
        self.assertIn("ProbeImportSources(", body)
        self.assertIn("button->SetVisible(false);", body)
        self.assertIn("status != SourceStatus::kNotFound", body)
        self.assertIn("views::ViewTracker", body)  # page may be gone by then
        flow = settings[settings.index("class FlowView"):]
        flow = flow[:flow.index("int gap_;")]
        self.assertEqual(flow.count("if (!child->GetVisible())"), 2)
        self.assertIn("void ChildVisibilityChanged(", flow)

    def test_welcome_consumes_defined_shared_material_tokens(self):
        source = without_comments(WELCOME.read_text())
        material = without_comments((REPO / "linux/ramosus/ramosus_material.h").read_text())
        definitions = set(re.findall(r"\b(k\w+)\s*=", material))
        references = set(re.findall(r"\bmaterial::(k\w+)\b", source))
        self.assertTrue(references, "Welcome must consume the shared material palette")
        self.assertFalse(references - definitions, f"Undefined tokens: {references - definitions}")
        self.assertTrue({"kInk", "kText"} <= references,
                        "Welcome surface/text must use the shared palette")
        self.assertTrue(any(name.startswith("kMotion") for name in references),
                        "Welcome motion must consume a shared duration token")

    def test_original_brand_artwork_is_preserved_byte_for_byte(self):
        # Capture original artwork, not generated .car/.icns build products.
        # Deliberate rebranding requires an explicit review of these baselines.
        originals = {
            "AppIcon.png": "9b401ccd1f53ef53219d83501c75e33783d8c8e90bf70921f51471782cc83dd2",
            "AppIcon.svg": "1bd416ff2ac603d4d43757194bca5c84b8bb05ddb23e286c11065288fe2be48d",
            "Ramosus.png": "1c91c31a3cf54a0356d48921c2c7153d87ea98526b9d1a84da782ad95c9f47e9",
            "Ramosus.svg": "30f7dd48c37d8c45ec15737cf44f54d34459e5231772c73365663ed4cc456b4b",
            "mori-mark.svg": "c63aafd817c637b5dde6151e9b29bb5722cfefe01888001dd1f3e946929cfa97",
        }
        for name, expected in originals.items():
            with self.subTest(asset=name):
                self.assertEqual(hashlib.sha256((REPO / "mac/assets" / name).read_bytes()).hexdigest(),
                                 expected)


if __name__ == "__main__":
    unittest.main()
