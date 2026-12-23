"""Component and Web Store extension updates (after-linux/0027): checks go out,
end, and carry nothing that identifies the user."""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCH = (ROOT / "mac/patches/after-linux/0027-ramosus-component-updates.patch").read_text()
ADDED = "\n".join(l[1:] for l in PATCH.splitlines() if l.startswith("+") and l[1:3] != "++")
REMOVED = "\n".join(l[1:] for l in PATCH.splitlines() if l.startswith("-") and l[1:3] != "--")


class ComponentUpdates(unittest.TestCase):
    def test_checks_are_not_dropped(self):
        # ungoogled-chromium returned here without running the callback.
        self.assertIn("  return;\n", REMOVED + "\n")
        self.assertIn('"https://update.googleapis.com/service/update2/json"', ADDED)

    def test_https_only_and_no_identifiers(self):
        self.assertIn("/*require_encryption=*/true", ADDED)
        self.assertIn('/*install_id=*/""', ADDED)
        self.assertIn("/*ping=*/std::nullopt", ADDED)
        self.assertIn("MakeProtocolPing(", REMOVED)
        self.assertEqual(REMOVED.count("PingUrl();"), 2)  # components and extensions
        self.assertIn("UpdaterState::GetState", REMOVED)

    def test_unused_components_are_not_registered(self):
        for name in ("SubresourceFilter", "OnDeviceHeadSuggest", "OptimizationHints",
                     "ActorSafetyLists", "MediaEngagementPreload", "CaptchaProvider",
                     "WasmTtsEngine", "AmountExtractionHeuristicRegexes"):
            self.assertIn(f"Register{name}Component(", REMOVED)
        for name in ("CRLSet", "WidevineCdm", "SSLErrorAssistant", "SafetyTips"):
            self.assertNotIn(f"Register{name}Component(", REMOVED)

    def test_settings_turns_component_updates_off(self):
        self.assertIn("GetBoolean(prefs::kComponentUpdatesEnabled)", ADDED)
        settings = (ROOT / "linux/ramosus/ramosus_settings.cc").read_text()
        self.assertIn("SetBoolean(::prefs::kComponentUpdatesEnabled, on)", settings)

    def test_update_manifests_are_read(self):
        patch = (ROOT / "mac/patches/after-linux/0028-ramosus-extension-update-manifests.patch").read_text()
        self.assertIn('+    "http://www.google.com/update2/response";', patch)

    def test_only_the_cdm_helper_loads_foreign_libraries(self):
        sign = (ROOT / "mac/release/sign.sh").read_text()
        self.assertIn('*"(CDM).app") sign --entitlements "$ent/helper-cdm.plist"', sign)
        folder = ROOT / "mac/release/entitlements"
        having = [p.name for p in folder.glob("*.plist")
                  if "disable-library-validation" in p.read_text()]
        self.assertEqual(having, ["helper-cdm.plist"])
        patch = (ROOT / "mac/patches/after-linux/0029-ramosus-cdm-helper.patch").read_text()
        self.assertIn('+    " (CDM)",', patch)
        self.assertIn("+    options.WithChildFlags(ChildProcessHost::CHILD_EMBEDDER_FIRST + 2);", patch)


if __name__ == "__main__":
    unittest.main()
