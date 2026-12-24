# Keeping up with Chromium (engine updates)

Started 2026-12-17, after the 157 → 159 port. That port cost:

- 2 Ramosus patches that no longer applied (0007, 0028);
- 4 compile errors from Chromium API changes (TabHelpers removed,
  `ui::EventTypeSet`, `METADATA_HEADER`, …);
- one change found only in the running app: Chromium 159 made a `Label` check
  fatal-until-M163, and every Ramosus sheet crashed the browser (e2e 16/30)
  until CHECK-SEVERITY-1 was fixed;
- hours of fetch, full build, signing and notarizing, plus about 20 minutes
  for Sparkle to make three 65 MB deltas from 157 releases.

On 2026-12-17 Chromium Stable was already 160 (160.0.8195.45) and Beta 161
(161.0.8219.4), while ungoogled-chromium's newest tag was 159.0.8154.58-1. Its
open update PR then moved only to 159.0.8154.107.

A minor update is far cheaper. 159.0.8154.58 → .112 (2026-12-24): every patch
applied unchanged, no compile error, no code change except one build-script fix
for fresh trees. The cost was a new tree (fetch and patches) and a full release
build of 3 h 46 min.

## Where the cost comes from (measured 2026-12-17)

| | |
| --- | --- |
| Ramosus patches | 77 (was 78), touching 175 Chromium files before this change; 123 of them in `chrome/browser/ui` |
| Largest patch | `0023-ramosus-name-in-strings`: 2,302 changed lines, 45% of all patch lines; now replaced (below) |
| Ramosus C++ code | about 76,600 lines in `linux/ramosus`, calling Chromium internals directly |

## What is done

### 1. Product name by rule, not by diff hunks

`linux/tools/product_strings.py` + `product_strings.json` replace patch 0023.

- **The list:** 1,029 message ids in 42 `.grd` and `.grdp` files.
- **The rule:** in those messages, "Chrome" and "Chromium" become the product
  name. The exceptions are names of other things: Google Chrome (text used
  only in Google-branded builds), Chrome Web Store, Chrome Apps, Chrome for
  Testing, Chrome extension(s), and the "Chromium" link to the open-source
  project.
- **Hand-written text:** only two messages need it, both "Toggle Sidebar".
- **When Chromium changes a listed message:** the rule still applies; nothing
  breaks.
- **When Chromium removes or renames one:** it is reported as "not found", not
  a build failure.
- **Same result as before (verified):** the patch-0023 state of the 159 tree
  was rebuilt (rebrand undone, 0023 reversed), and the generator was run on
  it. All 42 files are byte-identical to the patched and rebranded tree,
  except for the intended fix below.
- **Fix that came with it (STRINGS-MORI-1):** `rebrand.py` only renamed
  `chrome/app`. Releases 1–4 therefore still say "Mori" in 29 `components/`
  string files (autofill, passwords, page info, security pages and others).
  The generator writes the product name directly, and `rebrand.py` now
  renames `components/` too, for trees patched the old way.
- **Running it:** `mac/tools/rebrand.py` calls it on macOS (name "Ramosus");
  `linux/build.sh` calls it with `--name Mori`. The Linux build was not run
  here.
- **Patch manifest:** `mac/tools/patch_set.py` is now the one list of what
  changes a tree (patches, `rebrand.py`, `product_strings.py`, and the JSON)
  and its digest. `mac/build.sh` and the two append tools use it.

### 2. Nightly next-engine trial

`mac/tools/next_engine_trial.py` tries Ramosus on Chromium Beta (or `--version`)
in its own tree under `/Volumes/Development/ramosus-verify/next/<version>`:

1. **Fetch:** Google's `chromium-<version>-lite.tar.xz`, checked against the
   sha256 in Google's `.hashes` file. The version comes from
   chromiumdash's Beta channel for Mac.
2. **Patch:** every patch in the order `mac/fetch.sh` and `mac/build.sh` use:
   ungoogled, then the wrapper, then domain substitution, then Ramosus. A
   patch that does not apply is skipped and named, with its failing files.
   ungoogled and wrapper failures are expected until ungoogled-chromium
   updates; Ramosus failures are ours to fix.
3. **Strings:** listed messages that no longer exist.
4. **Build (`--build`):** Chromium's clang and Rust, `mac/fetch.sh`'s host
   tools (Node, TypeScript lib, Go for Dawn), `mac/build.sh`'s gn arguments,
   then `ninja -k 50 chrome`. The first compiler errors go into the report.
5. **Report:** `report.md` and `report.json` in the trial tree, plus
   `next/latest.md`. Older trees beyond `--keep 2` go to the Trash.

**Running it every night:** `mac/tools/install-next-engine-trial.sh <vendor root>`
installs a LaunchAgent for 02:30 (nice 15, background I/O). Its log is
`~/Library/Logs/Ramosus/next-engine-trial.log`, and `--remove` uninstalls it.
**Installed only by the owner.**

**Not yet verified:** the build stage on a Beta tree. Its first real run is
the first `--build` night.

## Next ideas (not started)

- **Fewer, thinner patches:** move logic from the largest patches (0051 crash
  restore, 0004 window layout, 0049 session) into Ramosus files, leaving
  one-line hooks in Chromium. Track the "Chromium files touched" count.
- **One seam for Chromium internals:** route `linux/ramosus` calls to
  Chromium internals through a thin compatibility layer, so API changes are
  fixed in one place.
- **Cadence:** treat minor updates within one major (security fixes) as a fast
  path. Consider following Extended Stable for majors, without delaying
  security fixes.
- **Release speed:** for an engine major, pass `generate_appcast
  --maximum-deltas` (default 5) with a lower value, or use a faster
  `--delta-compression` (`lzfse`). Both options were checked in `--help` for
  Sparkle 2.10.1. Keep a git index in the vendor tree so a changed patch
  needs no fresh fetch.

## First trial: Chromium 161.0.8219.4 (Beta), 2026-12-17, no build

| Group | Apply | Note |
| --- | --- | --- |
| ungoogled (159 patches) | 54 of 107 | expected: they target 159 |
| wrapper | 13 of 15 | `fix-disabling-safebrowsing`, `use-system-python` fail |
| Ramosus | 50 of 77 | the 27 failures are in `chrome/browser/ui/views` (frame layout, omnibox, tabs, drag), sessions, profiles and favicon |
| product strings | 91 of 1,029 messages not found | spot-checked: `IDS_INSTALLING_UPDATE`, `IDS_HATS_BUBBLE_TITLE` and `IDS_APP_MENU_YOUR_CHROME_HEADER` are gone from every `.grd*` file in 161, so these are removals, not misses |

Limit: with half of ungoogled's patches missing, some Ramosus failures may only
be the context those patches would have set. Which of the 27 are real can't be
told from this run. It gets clearer when ungoogled-chromium publishes a newer
tag. A useful next step would be a second pass of the Ramosus patches on an
ungoogled-free tree, to separate the two.

The tree is about 8.4 GB, at `/Volumes/Development/ramosus-verify/next/161.0.8219.4`.
