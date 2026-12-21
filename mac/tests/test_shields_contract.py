"""Shields (docs/ramosus/SHIELDS_PLAN.md): how its pieces are wired into the
build, the app and the release, and its list tooling."""
import importlib.util
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MAC = ROOT / "mac"


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


class ShieldsContract(unittest.TestCase):
    def test_build_links_the_engine_and_the_page_code(self):
        build = (MAC / "build.sh").read_text()
        self.assertIn('"${_mori}/linux/shields" "${_src}/third_party/rust/ramosus_shields"', build)
        self.assertIn('"${_mori}/linux/shields_page" "${_src}/components/ramosus_shields"', build)

    def test_hooks_are_patches(self):
        patches = MAC / "patches/after-linux"
        hooks = (patches / "0025-ramosus-shields.patch").read_text()
        for hook in ("mori::MaybeProxyForShields(", "mori::RegisterShieldsPrefs(registry)",
                     "mori::AttachShields(", "new ramosus_shields::ShieldsFrame(render_frame)",
                     '"//components/ramosus_shields/renderer"'):
            self.assertIn(hook, hooks)
        start = (patches / "0026-ramosus-shields-document-start.patch").read_text()
        self.assertIn("ShieldsFrame::RunScriptsAtDocumentStart(render_frame)", start)

    def test_scriptlets_run_at_document_start_not_document_element(self):
        # Blink runs DidCreateDocumentElement under ScriptForbiddenScope.
        frame = (ROOT / "linux/shields_page/renderer/shields_frame.cc").read_text()
        start = frame.index("void ShieldsFrame::DocumentStart()")
        self.assertIn("ExecuteScript", frame[start:])
        self.assertNotIn("void ShieldsFrame::DidCreateDocumentElement", frame)

    def test_app_ships_lists_and_notices(self):
        brand = (MAC / "brand-app.sh").read_text()
        self.assertIn("tools/embed_shields_lists.py", brand)
        notices = (ROOT / "THIRD_PARTY_NOTICES.md").read_text()
        for name in ("adblock-rust", "EasyList", "uBlock Origin", "URLhaus",
                     "Mozilla Public License 2.0", "GPL-3.0-or-later"):
            self.assertIn(name, notices)

    def test_release_fetches_and_requires_lists(self):
        ship = (MAC / "release/ship_release.py").read_text()
        self.assertIn("tools/fetch_shields_lists.py", ship)
        self.assertIn("require_shields_lists(APP)", ship)

    def test_lists_are_https_with_floors(self):
        config = json.loads((MAC / "shields_lists.json").read_text())
        self.assertTrue(config["ublock_origin"]["url"].startswith("https://"))
        self.assertEqual(len(config["ublock_origin"]["sha256"]), 64)
        ids = set()
        for entry in config["lists"]:
            self.assertTrue(entry["url"].startswith("https://"), entry["id"])
            self.assertGreater(entry["min_rules"], 0)
            ids.add(entry["id"])
        # Brave's defaults (owner's decision, 2026-12-21).
        self.assertTrue({"easylist", "easyprivacy", "ublock-filters", "urlhaus"} <= ids)

    def test_embed_refuses_a_snapshot_that_does_not_match_its_manifest(self):
        import tempfile
        embed = load(MAC / "tools/embed_shields_lists.py", "embed_shields_lists")
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            snap = tmp / "snap"
            snap.mkdir()
            (snap / "a.txt").write_text("||ads.test^\n")
            (snap / "resources.json").write_text("[]")
            (snap / "shields.json").write_text(json.dumps({
                "version": "2026-12-21", "resources": "resources.json",
                "lists": [{"file": "a.txt", "rules": 1, "sha256": "0" * 64}]}))
            app = tmp / "Ramosus.app"
            (app / "Contents/Resources").mkdir(parents=True)
            old = sys.argv
            import os
            os.environ["RAMOSUS_SHIELDS_LISTS"] = str(snap)
            try:
                sys.argv = ["embed", str(app)]
                with self.assertRaises(SystemExit):
                    embed.main()
            finally:
                sys.argv = old
                del os.environ["RAMOSUS_SHIELDS_LISTS"]
            self.assertFalse((app / "Contents/Resources/shields").exists())

    def test_release_snapshot_path(self):
        ship = load(MAC / "release/ship_release.py", "ship_release_for_shields")
        self.assertEqual(ship.shields_snapshot("/v/root", "2026-12-21"),
                         Path("/v").resolve() / "shields" / "2026-12-21")


if __name__ == "__main__":
    unittest.main()
