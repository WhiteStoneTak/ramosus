"""The product name goes into Chromium's strings by rule, not by diff hunks.

linux/tools/product_strings.py replaced patch 0023 (1,151 changed lines). On the
Chromium 159 tree it reproduces that patch's result exactly (checked
2026-12-17), and also renames the components/ strings that releases 1-4 still
showed as "Mori" (STRINGS-MORI-1).
"""
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "linux/tools"))
sys.path.insert(0, str(REPO / "mac/tools"))
import patch_set  # noqa: E402
import product_strings  # noqa: E402

GRD = """<grit-part>
  <message name="IDS_A" desc="Uses Chrome -> Chromium in desc">
    Open in Chrome browser. Chromium is fast.
  </message>
  <message name ="IDS_B" desc="Keeps">
    Get it from the Chrome Web Store; Chrome Apps; Chrome for Testing; a Chrome extension. Google Chrome.
  </message>
  <message name="IDS_C" desc="Link">
    Made possible by the <ph name="BEGIN_LINK_CHROMIUM">&lt;a&gt;</ph>Chromium<ph name="END_LINK_CHROMIUM">&lt;/a&gt;</ph> project. Chrome <ex>Chrome</ex>
  </message>
  <message name="IDS_D" desc="Whole text">
      Toggle Vertical Tabs
    </message>
  <message name="IDS_UNLISTED" desc="Not listed">
    Chrome stays.
  </message>
</grit-part>
"""


class ProductStrings(unittest.TestCase):
    def run_on(self, text, ids, texts=None, name="Ramosus"):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "chrome/app").mkdir(parents=True)
            (root / "chrome/app/x.grdp").write_text(text)
            manifest = root / "m.json"
            manifest.write_text(json.dumps(
                {"messages": {"chrome/app/x.grdp": ids, "chrome/app/gone.grdp": ["IDS_Z"]},
                 "texts": texts or {}}))
            report = product_strings.apply(root, name, manifest)
            out = (root / "chrome/app/x.grdp").read_text()
            again = product_strings.apply(root, name, manifest)
            self.assertEqual(again["files_changed"], 0, "must be idempotent")
            return out, report

    def test_rule_and_its_exceptions(self):
        out, report = self.run_on(GRD, ["IDS_A", "IDS_B", "IDS_C", "IDS_D", "IDS_GONE"],
                                  {"IDS_D": "Toggle Sidebar"})
        self.assertIn("Open in Ramosus browser. Ramosus is fast.", out)
        self.assertIn('desc="Uses Chrome -> Chromium in desc"', out)  # attributes untouched
        self.assertIn("Chrome Web Store; Chrome Apps; Chrome for Testing; "
                      "a Chrome extension. Google Chrome.", out)
        self.assertIn("</ph>Chromium<ph", out)
        self.assertIn("project. Ramosus <ex>Ramosus</ex>", out)
        self.assertIn('desc="Whole text">\n      Toggle Sidebar\n    </message>', out)
        self.assertIn("Chrome stays.", out)
        self.assertEqual(report["missing_messages"], ["chrome/app/x.grdp IDS_GONE"])
        self.assertEqual(report["missing_files"], ["chrome/app/gone.grdp"])

    def test_other_name_for_linux(self):
        out, _ = self.run_on(GRD, ["IDS_A"], name="Mori")
        self.assertIn("Open in Mori browser. Mori is fast.", out)


class ProductStringsContract(unittest.TestCase):
    def test_patch_is_gone_and_list_is_sound(self):
        self.assertFalse(list((REPO / "linux/patches").glob("0023-*")))
        data = json.loads((REPO / "linux/tools/product_strings.json").read_text())
        ids = [i for v in data["messages"].values() for i in v]
        self.assertGreater(len(ids), 1000)
        for rel, v in data["messages"].items():
            self.assertEqual(v, sorted(set(v)), rel)
            self.assertTrue(rel.endswith((".grd", ".grdp")), rel)
        self.assertLessEqual(set(data["texts"]), set(ids))

    def test_build_runs_it_and_tracks_it(self):
        rebrand = (REPO / "mac/tools/rebrand.py").read_text()
        self.assertIn("product_strings.apply(src, NAME)", rebrand)
        self.assertIn("patch_set.py\" --digest", (REPO / "mac/build.sh").read_text())
        self.assertIn("product_strings.py", (REPO / "linux/build.sh").read_text())
        names = [p.name for p in patch_set.rewriters()]
        self.assertEqual(names, ["rebrand.py", "product_strings.py", "product_strings.json"])
        for p in patch_set.rewriters():
            self.assertTrue(p.is_file(), p)


if __name__ == "__main__":
    unittest.main()
