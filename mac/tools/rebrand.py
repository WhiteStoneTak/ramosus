#!/usr/bin/env python3
"""Ramosus identity for the macOS tree, applied after Mori's patches.

Puts the product name into Chromium's strings (linux/tools/product_strings.py),
replaces the word "Mori" in the Chromium-side strings/plists the Mori patches
set, switches the profile directory and bundle identifier, and leaves
copyright/licence notices untouched (they live in LICENSE and
THIRD_PARTY_NOTICES.md, not in these files). Idempotent.

usage: rebrand.py <chromium src dir>
"""
import re
import sys
from pathlib import Path

src = Path(sys.argv[1])
NAME = "Ramosus"
BUNDLE_ID = "com.wovol.ramosus"
word = re.compile(r"\bMori\b")


def rewrite(path, fn):
    text = path.read_text(encoding="utf-8")
    new = fn(text)
    if new != text:
        path.write_text(new, encoding="utf-8")
        return 1
    return 0


sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "linux/tools"))
import product_strings  # noqa: E402

# The product name in Chromium's own strings, by rule (was patch 0023).
report = product_strings.apply(src, NAME)
print("rebrand: product strings in %d files; %d listed messages not found"
      % (report["files_changed"], len(report["missing_messages"])))
for item in report["missing_files"] + report["missing_messages"]:
    print("  not found: " + item)

changed = 0
# User-visible strings (grd/grdp messages, crash bubble) and the app plist.
# components/ is included for trees patched before product_strings.py, whose
# patch 0023 wrote "Mori" there (releases 1-4 showed it: STRINGS-MORI-1).
for pattern in ("chrome/app/*.grd", "chrome/app/*.grdp", "chrome/app/app-Info.plist",
                "components/*.grd", "components/*.grdp"):
    for p in sorted(src.glob(pattern)):
        changed += rewrite(p, lambda t: word.sub(NAME, t))
changed += rewrite(src / "chrome/browser/ui/views/session_crashed_bubble_view.cc",
                   lambda t: word.sub(NAME, t))

# Profile directory: ~/Library/Application Support/Ramosus.
changed += rewrite(src / "chrome/common/chrome_paths_mac.mm",
                   lambda t: t.replace('product_dir_name = "Mori";',
                                       'product_dir_name = "%s";' % NAME)
                              .replace("// Mori: its own profile", "// Ramosus: its own profile"))

# Bundle identifier; Chromium's plist tweaker only adds the `chromium` scheme
# for known identifiers, so teach it ours as well.
def bundle(t):
    # PRODUCT_FULLNAME drives the bundle, executable, framework and helper names.
    t = re.sub(r"^(PRODUCT_(?:FULL|SHORT)NAME)=.*", r"\1=" + NAME, t, flags=re.M)
    t = re.sub(r"^(PRODUCT_INSTALLER_(?:FULL|SHORT)NAME)=.*", r"\1=" + NAME + " Installer", t, flags=re.M)
    return re.sub(r"MAC_BUNDLE_ID=.*", "MAC_BUNDLE_ID=" + BUNDLE_ID, t)
changed += rewrite(src / "chrome/app/theme/chromium/BRANDING", bundle)


def tweak(t):
    # Trees patched while the provisional id was in use carry the old literal.
    t = t.replace("io.github.whitestonetak.ramosus", BUNDLE_ID)
    if BUNDLE_ID in t:
        return t
    return t.replace("'io.ungoogled-software.ungoogled-chromium')",
                     "'io.ungoogled-software.ungoogled-chromium',\n"
                     "                               '%s')" % BUNDLE_ID)
changed += rewrite(src / "build/apple/tweak_info_plist.py", tweak)
print("rebrand: %d files changed" % changed)
