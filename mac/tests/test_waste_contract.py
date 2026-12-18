"""Launch work Ramosus does not need stays off.

Each patch below was measured on release 4 with the matching Chromium switch
(docs/ramosus/PERFORMANCE.md); mac/tests/perf/waste_check.py checks a built app.
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class WasteContract(unittest.TestCase):
    """Chromium work that only serves Google's services, or UI Ramosus never
    shows, stays off."""

    def patch(self, name):
        found = sorted((ROOT / "mac/patches/after-linux").glob(f"[0-9][0-9][0-9][0-9]-{name}.patch"))
        self.assertEqual(len(found), 1, name)
        return found[0].read_text()

    def test_no_stack_sampling_profiler_without_an_uploader(self):
        text = self.patch("ramosus-no-stack-profiler")
        self.assertIn("+++ b/chrome/common/profiler/thread_profiler_configuration.cc", text)
        self.assertIn("+  if (!GetReleaseChannel().has_value() && !::IsBrowserTestModeEnabled()) {", text)
        self.assertIn("+    return {std::nullopt, std::nullopt};", text)

    def test_no_gemini_component_extension(self):
        text = self.patch("ramosus-no-gemini-extension")
        self.assertIn("+++ b/extensions/common/extension_features.cc", text)
        self.assertIn("-BASE_FEATURE(kApiGlicPrivate, base::FEATURE_ENABLED_BY_DEFAULT);", text)
        self.assertIn("+BASE_FEATURE(kApiGlicPrivate, base::FEATURE_DISABLED_BY_DEFAULT);", text)

    def test_omnibox_popup_made_only_on_focus(self):
        text = self.patch("ramosus-omnibox-popup-on-focus")
        self.assertIn("+BASE_FEATURE(kOmniboxWebUIPopupDeferCreation, base::FEATURE_ENABLED_BY_DEFAULT);", text)
        self.assertIn('+    &kOmniboxWebUIPopupDeferCreation, "create_on_focus", true};', text)

    def test_omnibox_is_never_focused_in_normal_windows(self):
        # The popup patch is only free because the command bar takes the
        # omnibox's place; if that changes, revisit it.
        bar = (ROOT / "linux/ramosus/ramosus_command_bar.cc").read_text()
        self.assertIn("bool OpensCommandBarFromAddressField(BrowserWindowInterface* browser) {\n"
                      "  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL;", bar)
        layout = (ROOT / "linux/patches/0004-ramosus-window-layout.patch").read_text()
        self.assertIn("+  if (mori::OpensCommandBarFromAddressField(browser_)) {", layout)

    def test_webui_preload_is_kept(self):
        # Smart preload only preloads a WebUI the profile uses, to open it
        # faster: a speed feature, not waste (2026-12-18).
        for p in (ROOT / "mac/patches/after-linux").glob("*.patch"):
            self.assertNotIn("kPreloadTopChromeWebUI", p.read_text(), p.name)


if __name__ == "__main__":
    unittest.main()
