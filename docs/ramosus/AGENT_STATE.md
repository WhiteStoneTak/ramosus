# Ramosus — Agent State / Durable Handoff

**This is an initial context snapshot, not evidence of completed milestones. The executing agent must update it as it works.**

## Last known context (2026-11-15, user-supplied)

- Workspace: `/Volumes/Development/Projects/ramosus` on external APFS SSD `/Volumes/Development`.
- Mac: arm64, macOS 27.3, Xcode 27.2. Mac mini M4 Pro, 48 GB RAM (previously reported).
- Tools: Python 3.12, Node 22.23.3, npm available, Ninja 1.13.2, esbuild 0.28.2, `git`, `brew`, `trash`.
- Git: `origin=https://github.com/WhiteStoneTak/ramosus.git`, `main` previously tracked `origin/main` at `7f66232`. Working branch created: `build/macos-157`.
- `ungoogled-chromium-mac` cloned from macOS wrapper tag `156.0.8078.79-1.1`, detached HEAD `31f01756a43d55b2c4211e73ca329bfab4ebfcb2`; nested `ungoogled-chromium` at `28a211ab4ab6b83d919966a4f58a6df23cf4fb29`.
- `git status --short` after clone printed nothing (clean in outer repo).
- Source manifest `windows/chromium.json` requires Chromium 157.0.8103.38, ungoogled release 157.0.8103.38-1. Vendor clone is 156, so build/version compatibility is not yet established.
- **No Chromium source tarball download, macOS `mac/fetch.sh`, build, launch, Ramosus branding or security validation has been reported.**

## Current verified milestone status

| Milestone | Status | Evidence |
| --- | --- | --- |
| M0 audit/bootstrap | IN PROGRESS | Local tool checks and clone transcript |
| M1 macOS engine build/launch | NOT RUN | No binary produced |
| M2 Ramosus brand/data isolation | NOT RUN | Existing scripts say Mori |
| M3 core UX | NOT RUN | Runtime not verified |
| M4 import/polish/a11y | NOT RUN | Runtime not verified |
| M5 package/regressions | NOT RUN | No package |
| M6 release/security | NOT RUN | Old pinned source may have security patch gap |

## Immediate next action for Claude Code

1. Verify actual current workspace/branches/clean state and read all repo instructions.
2. Inspect macOS wrapper's 156 tag, ungoogled 157 core, version manifest and Linux 157 port to design a **reproducible** macOS 157 adaptation; do not execute `mac/fetch.sh` against an incompatible 156 checkout.
3. Implement a tracked vendor-port preparation script/manifest with version checks and tests, then continue autonomously through build and full PRD acceptance work.

## Agent updates start here

### Checkpoint template

- UTC timestamp:
- Branch/commit:
- Current milestone:
- Files changed:
- Commands and test results:
- Exact next step:
- Blockers (technical vs external):
- Screenshots / local artifact paths:
- Security and release status:

## Checkpoint 1 — 2026-11-15 (Claude Code session)

- Branch/commit: `build/macos-157` @ `919a66a` (docs + `mac/vendor.json` + `mac/prepare-vendor.sh`). Vendor tree is local/ignored.
- Milestone: M0 done (audit in `FEATURE_GAP_AUDIT.md`), M1 in progress (build running).
- Findings: upstream has **no 157 macOS wrapper** (latest `156.0.8078.79-1.1`). Newer ungoogled core tags exist
  (`157.0.8103.50-1`, `.78-1`) — baseline `.38-1` is already stale (release blocker, see F-10).
- Path chosen (verified): wrapper 156 checkout + core moved to `157.0.8103.38-1` (`de09e0c`); Chromium tarball
  `chromium-157.0.8103.38-lite.tar.xz` downloaded, hash-verified by ungoogled's downloader, unpacked to
  `ungoogled-chromium-mac/build/src`; core patches (108/108) applied cleanly; domain substitution applied.
- Toolchain: **Chromium's own** clang `24-init-7747-g62397f8b-67` and rust `1edd55dc…-1125` for Mac_arm64 via
  `tools/clang/scripts/update.py` and `tools/rust/update_rust.py` (both ship bindgen + crubit) instead of the wrapper's iXOR
  LLVM 23.1.0 / rust nightly. Node v24.12.0 (sha512 verified against wrapper ini). TypeScript: Chromium pins TS 7.0.2 (tsgo);
  Homebrew `typescript` 7.0.2 provides it — symlinked `third_party/typescript/mac-arm64/src` -> brew
  `@typescript/typescript-darwin-arm64`. `brew install clang-format` (not yet wired into style_format.py path — it points at
  the llvm-build dir, which lacks clang-format; fix if the build needs it).
- Wrapper patches vs 157: of 27, these were **dropped** (obsolete with Chromium toolchain): build-bindgen*, bindgen-disable-static,
  set-rustc-nightly-capability, fix-build-with-rust, disable-clang-version-check, fix-build-without-crubit, fix-gn-compatibility*,
  fix-typescript, restore-typescript-js-compiler. **Hand-ported:** disable-crashpad-handler (StartHandler returns false),
  fix-clang-format-path, fix-disabling-safebrowsing / fix-disable-verification-token (remaining dep lines removed).
  Applied cleanly: the other 12. All 59 `linux/patches/*.patch` (Mori) apply cleanly to the macOS 157 tree.
- `gn gen` OK (36323 targets). args: ungoogled flags.gn + flags.macos.gn with dev overrides; `v8_use_metagen=false` (rename per Linux port).
- Build started (`ninja -C out/Default -j12 chrome`, log `.build-157.log`, ~57.8k steps).
- Local git inside `ungoogled-chromium-mac/build/src` (commits: baseline, wip) is used to derive the final reproducible delta.

### Next specific actions
1. Watch `.build-157.log`; fix real compile/link errors (log shows first failure with -k 20).
2. Convert the manual state into reproducible scripts: new `mac/fetch.sh`/`mac/build.sh` (Chromium toolchain, node, tsc symlink, args,
   curated wrapper series) and a generated `mac/patches/` delta. Not done yet — **the current tree is not reproducible from scripts**.
3. While compiling: Spaces design (see audit) — do not rebrand sources until first successful link, to keep the build valid.

## Checkpoint 2 — 2026-11-15 (later)

- Branches: `build/macos-157` (stable dev line, engine .38, last commit `6d36a4b`), `build/macos-157-78` (engine bump to
  **157.0.8103.78-1**; pins in `mac/vendor.json`, guard now reads it via `--manifest`). Nothing pushed.
- Milestones: M0 done; M1 done (build links, launches, sandbox flags, localhost nav); M2 mostly done (see A12 gaps);
  M3 Spaces/favorites/folders/command bar PASS via e2e (drag/drop untested); M4 import v2 PASS (synthetic fixtures), Peek PASS,
  light/dark/size screenshots in `docs/ramosus/evidence/ui/`; M5 package built + codesign verify; M6 report written
  (`RELEASE_READINESS.md`): public release BLOCKED.
- Tests: `mac/tests/e2e/run.py` — 28 tests (core 5, spaces 4, folders 3, persistence 2, privacy 4, import 2, peek 2, accessibility 2);
  last full run 19/20 (one timing flake in `test_keyboard_switching`, passed on 7/8 reruns), later additions pass individually.
  Unit: `out/Tests/ramosus_spaces_tests`, `ramosus_import_tests` pass.
- In progress: **fresh-tree full build on .78** in `/Volumes/Development/ramosus-verify/root78` (log `build78.log` there) via
  `RAMOSUS_VENDOR_ROOT=... mac/fetch.sh && mac/build.sh`. Fetch + all patches applied cleanly; compile was running.
- Exact next steps: (1) when root78 finishes, run `RAMOSUS_APP=<root78>/build/src/out/Default/Ramosus.app mac/tests/e2e/run.py`
  and the unit tests there; if green, merge `build/macos-157-78` into the dev line decision (owner), re-run `mac/package.sh`
  from that tree and record SHA-256; (2) update A01/A13 in the acceptance matrix; (3) remaining gaps listed in RELEASE_READINESS.md.
- Local-only artifacts: `dist/Ramosus.app` (engine .38, ad-hoc signed), `dist/Ramosus-dev-arm64.zip` (sha256 ae64d461…b1c1 — built
  before Spaces; stale), vendor trees under `ungoogled-chromium-mac/` and `/Volumes/Development/ramosus-verify/`.

## Checkpoint 3 — 2026-11-15 (owner decisions: bundle id, Apple Developer)

- Owner decisions: app `Ramosus`; canonical bundle id **`com.wovol.ramosus`** (domain `wovol.com`); Apple Developer Program (individual) enrolled;
  distribution outside the Mac App Store (Developer ID, e.g. GitHub Releases). Repo stays `WhiteStoneTak/ramosus`.
- Done (commit `62691b3` + follow-up): `mac/tools/rebrand.py` now sets `MAC_BUNDLE_ID=com.wovol.ramosus` (helpers/framework ids derive from it; it also
  upgrades trees that carry the provisional id, idempotent) and applied to the in-progress root78 tree; `mac/release/{sign,verify,notarize,make-dmg}.sh`,
  `mac/release/entitlements/`, `docs/ramosus/RELEASE_PROCESS.md`. Profile dir and Keychain item are keyed by product name "Ramosus" → no profile migration
  needed (documented). Verified locally: ad-hoc + Hardened Runtime signing of all nested bundles passes `codesign --verify --deep --strict`;
  `verify.sh` correctly FAILS the old-id `dist/Ramosus.app`; `notarize.sh` refuses non-Developer-ID apps; DMG/ZIP/SHA-256 produced from a scratch copy.
- **Blocker (owner):** no `Developer ID Application` identity in the Keychain (only "Apple Development"); notarytool keychain profile not created.
  Tools present: Xcode 27.2, `notarytool`, `stapler`. Nothing was submitted or uploaded.
- Not yet done: root78 build still compiling (note: it was started with the old id; BRANDING was changed mid-build, so plists regenerate — verify the
  final bundle ids with `mac/release/verify.sh`). `dist/Ramosus.app` is stale (old engine, old id, pre-Spaces).
- Next: when root78 links → `RAMOSUS_APP=<root78>/build/src/out/Default/Ramosus.app mac/tests/e2e/run.py` (test_core asserts the new id) →
  package with `RAMOSUS_VENDOR_ROOT` source path → `verify.sh` → update A01/A12/A13 → remaining gaps (drag/drop, nested folders, history UI, flake).

## Checkpoint 4 — 2026-11-15 (.78 built with new id)

- root78 (engine **157.0.8103.78**, fresh tree from scripts) linked with 0 failures; incremental rebuild applied `com.wovol.ramosus`
  (the first link still had the old id because BRANDING changed mid-build — fresh trees from `mac/fetch.sh && mac/build.sh` get it from the start).
- Package copy `/Volumes/Development/ramosus-verify/pkg78/Ramosus.app` (ad-hoc + Hardened Runtime via `mac/release/sign.sh`, ad-hoc test mode adds
  disable-library-validation): `verify.sh` → 0 FAIL (all bundles `com.wovol.ramosus*`, runtime on). Unit tests on .78: `ramosus_spaces_tests`, `ramosus_import_tests` pass.
- **E2E on .78 NOT run to completion — environmental blocker:** the Mac console is locked (`ioreg`: `IOConsoleLocked = Yes`), so System Events sees 0
  windows for *any* app (the old `dist/Ramosus.app` too) and all 24 GUI tests time out at "no window" (1/24 passes). This is not an app result.
  Resume point (after the owner unlocks the Mac and keeps it awake):
  `RAMOSUS_APP=/Volumes/Development/ramosus-verify/pkg78/Ramosus.app mac/tests/e2e/run.py`
- Then: copy pkg78 to `dist/` via `RAMOSUS_VENDOR_ROOT=/Volumes/Development/ramosus-verify/root78 mac/package.sh`, record SHA-256/code SHA, update A01/A12/A13.

## Checkpoint 5 — 2026-11-15 (.78 green)

- **E2E on engine 157.0.8103.78 + `com.wovol.ramosus`: 24/24 PASS** (log `/Volumes/Development/ramosus-verify/e2e78e.log`; the earlier "no window" failures were the Mac's locked console, then macOS 27 JXA returning data instead of specifiers, then Japanese-IME composition/dropped space — all test-harness fixes in `mac/tests/e2e/`, no app change). Total ≈ 33 min; keep the Mac unlocked and awake.
- `dist/Ramosus.app` rebuilt from root78 (`RAMOSUS_VENDOR_ROOT=/Volumes/Development/ramosus-verify/root78 mac/package.sh`), signed ad-hoc+runtime, `verify.sh` 0 FAIL; `dist/local/Ramosus-0.1.0-dev.78-arm64.{dmg,zip,sha256}`. Code SHA at packaging: see `git log` (branch `build/macos-157-78`).
- Not done: Developer ID signing/notarization (owner), whether .78 is current vs newer 157 stable (re-check `check_chromium_version.py` before any distribution), drag/drop & nested-folder runtime tests, history/bookmarks UI tests, Dock/Finder/About screenshots + Mori coexistence, VoiceOver walkthrough, Linux/Windows rebuilds, push (needs diff/secret review; nothing pushed).

## Checkpoint 6 — 2026-11-16 (Developer ID signing)

- Identity `Developer ID Application: Takumi Shiraishi (RLGU65PCTU)` present. `dist/signed/Ramosus.app` = copy of `dist/Ramosus.app` signed with `mac/release/sign.sh`
  (`RAMOSUS_SIGN_IDENTITY` set; private key never touched). Fixes: Aperitif GPU/Renderer helpers now get `allow-jit`; `verify.sh`/`notarize.sh` no longer give false FAILs from `grep -q` under `pipefail`.
- `verify.sh --expect-developer-id`: signature, hardened runtime on all bundles, ids `com.wovol.ramosus*`, Developer ID authority, timestamp PASS; Gatekeeper reject + no staple (not notarized) — expected.
- Signed DMG/ZIP: `dist/signed-out/Ramosus-0.1.0-dev.78-arm64.dmg` sha256 `70e2db70eb8e59691d4e7451dbb3d474343e265f29a2affcfea62302ed47f84e`; `.zip` sha256 `c337baef65568e27b78c6f4c35e2817d157b9a60ec2711a6dcf4fb95c4fccfbf` (will change if re-signed/re-packed).
- **E2E on the signed app was aborted by the owner** (changes since the 24/24 unsigned run are signing only). Observed before abort: PASS test_core x5 (identity, sandbox, nav, new window, close/reopen), test_folders duplicate-names; FAIL test_accessibility x2 (timeout waiting for the "new space" dialog) and test_folders.test_folder_create_rename_and_restart. Causes not investigated (could be signing, IME/focus or flake) — **not claimed as pass or as regression**.
- Next: owner creates notary profile + approves `RAMOSUS_NOTARY_PROFILE=… mac/release/notarize.sh dist/signed/Ramosus.app --submit`; then staple, re-run `verify.sh --expect-developer-id`, repackage.

## Checkpoint 7 — 2026-11-16 (signed build E2E green, notary preflight)

- The 3 Checkpoint-6 failures did **not** reproduce: both accessibility tests and `test_folder_create_rename_and_restart` PASS alone on `dist/signed/Ramosus.app`, and the **full suite on the signed app is 24/24 PASS**
  (log `/Volumes/Development/ramosus-verify/e2e-signed2.log`). Root cause of the earlier failures was not identified; the earlier run overlapped with my DMG build/verify work and a stray non-test Ramosus instance, so treat it as environmental/flaky-under-load (inferred, not proven). Run the suite with nothing else heavy running.
- No app code changed since the 24/24 unsigned run; `dist/signed/Ramosus.app` is the same build, Developer ID signed. DMG/ZIP unchanged (sha256 verified with `shasum -c`; DMG codesign Developer ID + timestamp OK).
- Notary preflight: profile `ramosus-notary` works (`notarytool history` returned prior submission history; nothing submitted by me). `RAMOSUS_NOTARY_PROFILE=ramosus-notary mac/release/notarize.sh dist/signed/Ramosus.app` dry run OK (192 MB zip prepared, **not uploaded**).
- Awaiting explicit owner approval to run `... notarize.sh dist/signed/Ramosus.app --submit`; then staple, re-run `verify.sh --expect-developer-id` (Gatekeeper/stapler must pass), re-make DMG/ZIP (stapled app changes checksums).

## Checkpoint 8 — 2026-11-16 (first notarization: Invalid → fixed, not resubmitted)

- Owner ran the first submission (`notarize.sh --submit`, id `79012646-abe6-4c31-ad8e-4900fea64376`): **Invalid** (statusCode 4000). `notarytool log`: 3 loose executables in `Ramosus Framework.framework/Versions/<v>/Helpers/`
  (`chrome_crashpad_handler`, `app_mode_loader`, `web_app_shortcut_copier`) were not signed with Developer ID, had no secure timestamp and no Hardened Runtime. (My earlier verify only checked `.app/.framework` bundles, so it missed them.)
- Fix: `sign.sh` step 2b signs every loose Mach-O in `Helpers/`; `verify.sh --expect-developer-id` now checks **every** Mach-O file for Developer ID + timestamp + runtime (PASS after the fix). `dist/signed/Ramosus.app` re-signed; `test_core` 5/5 PASS on it (full suite last run 24/24 before this signing-only change).
- DMG/ZIP in `dist/signed-out/` are now **stale** (made from the previous signature) — regenerate after notarization+stapling. **Not resubmitted**: needs owner approval again.

## Checkpoint 9 — 2026-11-18 (welcome remade: the welcome light)

- Branch `feat/material-welcome`, committed locally on 2026-11-18 together with the previously uncommitted material-welcome work (not pushed). Verification tree `root78` (Chromium 157.0.8103.78), `mac/build.sh` exit 0 after every change.
- New: `linux/ramosus/ramosus_welcome_shader.h` (SkSL), `ramosus_welcome_light.{h,cc}` (LightView, Tweened, films), `ramosus_welcome_mac.mm` (New York serif); `ramosus_onboarding.cc` rewritten (intro, five steps, appearance + theme ripples, Bring thread, card-to-window hand-over, compact window after intro, idle rest); `BUILD.gn` sources; `mac/tests/test_welcome_light_contract.py` (7 tests); `mac/tests/e2e/test_onboarding.py` updated to the new flow (not run).
- Results: source contracts 18/18 OK. Scripted AX journeys on isolated profiles (finish with Start fresh; Skip Intro → Skip; reduced-motion → Skip) PASS with correct `Ramosus Welcome.json` (v2). Frames in `docs/ramosus/evidence/welcome-light/`; local showcase video `dist/welcome-showcase/ramosus-welcome.mp4` (ignored by Git).
- Native E2E suite still paused at the owner's request; next step when resumed: `python3 mac/tests/e2e/run.py -k onboarding` against a fresh `mac/build.sh`.
- Not established: VoiceOver, keyboard-only walkthrough, small/multiple displays, lower-end GPU performance, Linux/Windows.

## Checkpoint 10 — 2026-11-18 (browser chrome remade: the film)

- Branch `feat/material-welcome`, **uncommitted** (the owner did not ask for a commit). Verification tree `root78`, `mac/build.sh` exit 0 after the last change (build 4 of this pass).
- New: `linux/ramosus/ramosus_film.{h,cc}` (silk ground, sheets, cross-fade, spectral rim); `mac/patches/after-linux/0005-ramosus-film-sidebar.patch` (resize area hook, drag never collapses, 240px default / 182–412px, favorites well); `mac/tools/append-after-linux-patches.py` (append-only, records a patch already in the tree after a reverse dry run); `mac/tests/test_film_chrome_contract.py` (15 tests); `docs/ramosus/FILM_CHROME.md`; evidence `docs/ramosus/evidence/film-chrome/`.
- Changed: glass materials, palette (13px UI text, Lucide stroke 1.75, `lucide-static` 1.75.0 table), sidebar rows/footer (Space header, Clear, New Tab, New… menu, gliding Space lens), Copy link, toast, command bar, new tab page, folder accent. Removed: the assistant and Codex client (sources deleted; `ramosus_assistant.h` stub for patch 0004; ⇧⌘K inert). Lucide ISC/Feather MIT notices added to `THIRD_PARTY_NOTICES.md`.
- Results: source contracts 33/33 OK; AX-driven runs on isolated profiles PASS (see FILM_CHROME.md table); reduced-motion run PASS; demo `dist/film-chrome/ramosus-film-chrome.mp4` (ignored).
- Not established: real mouse drag of the edge (synthetic presses ignored by the inactive window), VoiceOver, keyboard-only, multi-display, Linux/Windows. Native E2E still paused.
- Next: if the owner approves, commit; any further Chromium-side change goes in a new after-linux patch (0006+), never by editing 0005.

## Checkpoint 11 — 2026-11-18 (beyond Arc: Spaces, Library, drag and drop, Settings)

- Branch `feat/material-welcome`, **uncommitted** (no commit requested). Verification tree `root78`; `mac/build.sh` exit 0 after the last change (build 9 of this pass); after-linux patch **0006** (`0006-ramosus-sidebar-tab-drop.patch`, drag controller hooks only) recorded with `mac/tools/append-after-linux-patches.py` (previous manifest kept as `mori-patches.before-0006-ramosus-sidebar-tab-drop.sha256`).
- New: `linux/ramosus/ramosus_tab_drop.{h,cc}` (lights, ghost, frosted split halves, no tear-off inside the window), `linux/ramosus/ramosus_space_editor.cc` (Edit Space), `mac/tests/test_beyond_arc_contract.py` (16), `docs/ramosus/BEYOND_ARC.md` (brainstorm, design, verification), evidence `docs/ramosus/evidence/beyond-arc/` (15 JPGs). `ramosus_spaces_test.cc` covers icons and lights.
- Changed: Spaces carry a Lucide icon and a light (footer without frames, gliding bead); Library inside the sidebar (Spaces, Downloads, History, Bookmarks, Archive); Clear closes with history entries, toast Undo restores and drops the unused blank tab; Settings tab row sized to names; drop resolution shared (`ResolveSidebarDrop`), Space-name drop.
- Root cause found for "can't reorder / can't split": Chromium's vertical strip claims drags only inside its bounds, so straying past the sidebar tore the tab into a new window; the split target only existed for torn-off windows.
- Results: contracts 49/49; `out/Tests/ramosus_spaces_tests` PASS; UI runs PASS per BEYOND_ARC.md. Test harness: `--enable-ui-devtools=9555 --enable-features=ui-debug-tools-enable-synthetic-events`, events into BrowserRootView (a stale test instance holding 9555 silently swallowed drags once; the scratch harness now refuses a busy port and always kills its instance).
- Not established: real mouse, tear-off by dragging out of the window, Copy as… end to end (would write the owner's clipboard), VoiceOver, light appearance of the drag lights.
- Next: owner review; if approved, commit. Further Chromium-side changes go in 0007+.

## Checkpoint 12 — 2026-11-19 (next-gen design spec)

- Branch `feat/material-welcome`, **uncommitted** (no commit requested). Docs only; no source, patch or build change in this step.
- New: `docs/ramosus/NEXT_GEN_SPEC.md` (Japanese): the owner's 2026-11-18 brainstorm ("Ramosus 次世代ブラウザ構想") turned into an implementable design — Page/Session/Scene/Activity/Path model, SQLite workspace store (`Ramosus Workspace.db`), Move-to-Front for Today, Later, own Archive, Activities v1 (kept/loose, pause/resume with split restore), Gecko Docking (Peek ↔ split without reload), Rewind checkpoints, Paths/Evidence/Trails, Workspace Sync on Mori Sync, Share a Scene, Recipes, the 4 AI layers (LLM layers only after owner approval), base-quality track, budgets, tests, hypotheses H1–H7, step plan S0–S20.
- Chromium APIs the design relies on were checked in the root78 tree (157.0.8103.78); file:line list in the spec's appendix B. Open items are listed in its §20.2 (13 unverified points, e.g. which side `NEW_SPLIT_VIEW` opens on, `VACUUM INTO`, `DeletionInfo` accessors).
- Findings recorded there that matter beyond the spec: the Library Archive is capped at 25 entries (`TabRestoreServiceHelper::kMaxEntries`); Space switches drop back/forward history (one navigation entry per saved tab); Clear and the 24 h auto-archive close every tab that is neither a favorite nor in a folder.
- Acceptance: new section "P2 — Next-gen" (C01–C15, all NOT RUN) in `ACCEPTANCE_MATRIX.md`.
- Next: owner review of the spec (decisions D-01…D-18, especially D-06 local learning on by default and D-17 one window per Space). Implementation starts at S0 (record the Beyond Arc work once approved, take the performance baseline), then S1 `ramosus_workspace_core.h` + `ramosus_workspace_tests`. New Chromium-side changes go in after-linux 0007+ (append-only).

## Checkpoint 13 — 2026-12-11 (next-gen: design fixed, Phase 1 under way)

- Owner instruction (2026-12-11): "この方向性で、まず設計方針を固めて documenting し、その後自律して完成まで". Taken as approval of NEXT_GEN_SPEC 0.1. Spec is now **v1.0**, §0.3 records the fixed policy, the decisions, the definition of done for this run (**Phase 1–2 = S0–S14, C01–C10**; Phase 5b/LLM needs owner approval) and the model routing (Opus = design / Chromium boundary / unclear bugs; Sonnet subagents = clearly specified implementation, then verified here).
- Commits (local, not pushed): `5f12a9f` film chrome + beyond-Arc + tab drop (S0, the previously uncommitted work); `9471075` spec v1.0.
- S1 done: `linux/ramosus/ramosus_workspace_core.h` (header-only Ops/Apply/inverse/Validate, AssignContainer, MTF policy, checkpoints body/diff/retention, migration) + `tests/ramosus_workspace_test.cc` → `out/Tests/ramosus_workspace_tests` PASS.
- S2 (in progress): `ramosus_workspace_store.{h,cc}` (schema v1, no UPSERT in Chromium's SQLite → INSERT OR REPLACE, corrupt file kept as `.corrupt-<t>`, VACUUM INTO backup works) + `tests/ramosus_workspace_store_test.cc` → `out/Tests/ramosus_workspace_store_tests` PASS. `ramosus_workspace.{h,cc}` = `WorkspaceService` (flags `kRamosusWorkspace`, `kRamosusMoveToFront`, both default OFF), Undo stacks, 200 ms batched writes, navigation blobs (Pickle, no page state, no POST), checkpoints, history-deletion follow-up.
- S3: `ramosus_workspace_hooks.h` + after-linux **0007** (session hooks: tab `ramosus_page`, window `ramosus_space`/`ramosus_activities`, generic maps so no future patch) and **0008** (sql DatabaseTag `RamosusWorkspace`), both recorded in root78 with `append-after-linux-patches.py`. `ramosus_page_binding.{h,cc}`: PageTag, per-window `WindowTracker` (binds tabs → pages, archives closed tabs in one op per task, Later, reconcile container/url/title, dwell 1 s → Move-to-Front), `ScopedKeepPagesOnClose` used by Space switches, `OpenSavedPage`, `PagesIn`, `RemoveSavedPage`. Saved tabs in `Ramosus Spaces.json` now carry `page`.
- S6: `ramosus_recent_order.{h,cc}` + setting "Sort Today by" (`Ramosus Settings.json` key `sort_today`).
- Running: full `mac/build.sh` on root78 (log in session scratchpad `build1.log`); Sonnet subagent on Library Later/Archive sections + "Save for Later" command/menu (ramosus_library.cc, ramosus_commands.cc, ramosus_menu.cc).
- Next: fix build errors → run app with `--enable-features=RamosusWorkspace,RamosusMoveToFront` on an isolated profile, AX-check Clear→Archive→restore, Later, MTF; then patch 0009 (⌘⇧S), sidebar "Later · N" row, then S8 Activities.

## Checkpoint 14 — 2026-12-11 (Phase 1 working in the real app)

- Built on root78 (`mac/build.sh` exit 0, after-linux 0007/0008 recorded). New: `ramosus_activities.{h,cc}` (open list per window in `ramosus_activities`, header / Resume shelf / Later row views, New, Move to, Pause, Resume with split, Done, Rename, Delete), commands `kCommandSaveForLater … kCommandOpenLater` (app menu + footer New… “New Activity…”), Kept tabs rest on ⌘W, Clear/auto-archive/IndexForNewTab limited to Today, normaliser orders Folders → Activities (Kept, Loose) → Today. Library Later/Archive sections + command bar + tab menu (Sonnet subagent, reviewed and built here).
- Real-app check `mac/tests/workspace/check_phase1.py <out dir>` (isolated profile; AX on PID + DevTools; reads the DB): Later, New Activity, opener → Loose, Pause, Resume, Clear, relaunch all correct (run15). Evidence `docs/ramosus/evidence/next-gen/p1-*.jpg`.
- Bugs found and fixed by those runs: discard swaps WebContents (page tag carried over on kReplaced); Pause overwrote was_live; Resume row deleted inside its own click (shelf rebuild now posted); dangling raw_ptr in a posted cleanup (address-only key); Clear's blank tab inherited the Activity through the opener (NTP excluded).
- Environment: this Mac's proxy auto-detection stalls page loads >20 s; test runs pass `--no-proxy-server`. Debug switch `--ramosus-workspace-log` logs every model change (ids/places only).
- Next: patch 0009 (⌘⇧S), Library Later/Archive by AX, MTF check, split restore, Kept ⌘W, Done/Delete; then S9 checkpoint thinning check, S10–S14 (Scenes/Gecko Docking, Rewind UI, Focus/Signals); contract test `mac/tests/test_workspace_contract.py`; performance baseline.

## Checkpoint 15 — 2026-12-11 (Phase 2: Scenes, Gecko Docking, Rewind logic + UI)

- New: after-linux **0010** (Ctrl+Cmd+←/→/↓ dock, ↑ float); `ramosus_peek` Dock Left/Right/Bottom (buttons, grip drag with 22% edge zones, Esc cancels), `FloatTabIntoPeek` (DetachWebContentsAtForInsertion → Peek::Adopt, no reload); Scene recording on `OnSplitTabChanged` + same-container join (`RecordActivityScenes`); tab menu: Float into Peek, Keep in Activity / Let Loose, Move to Activity; `ramosus_rewind.{h,cc}` (list, preview diff, Open as New Activity, Restore Here with before_restore checkpoint, bring back gone pages, Keep) + Library Rewind section (Sonnet, compiled; not yet driven).
- Verified in the real app: `check_phase2_docking.py` run p2a — no-reload docking/floating, scene record, split restored by Resume.
- Next: drive Rewind via AX (Library → Rewind); S14 Focus + Peripheral Signals; contract test; MTF check; performance baseline; then decide default-on for flags whose rows pass.

## Checkpoint 16 — 2026-12-11 (end of this session's run)

- Commits on `feat/material-welcome` (local, not pushed): 5f12a9f, 9471075, 3ac984c, (0009), 1d14bc6, 8dfac0f, d5b4922, C01 commit, and this one.
- Flags `RamosusWorkspace`, `RamosusMoveToFront` stay **default OFF** (D-08); try with `--enable-features=RamosusWorkspace,RamosusMoveToFront`.
- Acceptance: C01 PASS (guest by contract only); C02, C03, C05, C06, C07, C08, C09 PARTIAL; C04, C10 built/not driven; C11–C15 not started (Phase 3–5, out of this run's scope per spec §0.3).
- Blocker for the remaining real-app checks (environmental): test windows open on another macOS Space, so AX (the only allowed way to press UI on the owner's Mac) sees no window; DevTools-only checks still work. Resume with any AX check, e.g.:
  `python3 mac/tests/workspace/check_phase1.py /tmp/ramosus-p1` (needs the test window on the current desktop).
- Next exact steps: drive C04 (MTF), C06 (Done/Delete/Kept ⌘W), C10 (Focus), C05 (Space switch keeps back/forward), C03 Undo/Library Later; then light mode/3 widths captures; then decide default-on per row.

## Checkpoint 17 — 2026-12-12 (checks resumed, then blocked again)

- C04 Move-to-Front verified in the real app (commit 5a9305f). Loopback page loads now stall on this Mac regardless of flags (network service opens no socket); checks use `data:` pages instead.
- Remaining checks (Focus C10, Kept close / Done / Delete+Undo C06, Space switch keeps back/forward C05) are scripted in `mac/tests/workspace/check_phase2_more.py`; 10 attempts over ~55 min all failed with "no window": the test window opens on a macOS Space AX cannot see (CGWindowList shows it).
- Resume: with a normal desktop active on the owner's Mac, run `python3 mac/tests/workspace/check_phase2_more.py /tmp/ramosus-more` (prints a RESULTS line), then update C05/C06/C10.

## Checkpoint 18 — 2026-12-12 (spec 1.1: features fire automatically)

- Owner: features should hook in and fire on their own, not wait for a menu button. Approved the design ("この案で書いて").
- `NEXT_GEN_SPEC.md` 1.1: D-02 and D-07 revised (automatic is allowed when the trigger is the user's own action or elapsed time, deterministic, undone in one step, visible, and never moves the tab being viewed; guesses stay suggestions; delete/purge never automatic). New §6.8 Auto Rules AU-01…AU-09, flag `RamosusAutoRules`, steps S14a–S14c, row C16; done-definition now includes S14a–c / C16.
- Next: implement S14a (AU-02 name, AU-05 Later, AU-03 pause, AU-04 resume, AU-09 resting) — pure decisions in `ramosus_workspace_core.h` with unit tests first, then `ramosus_auto_rules.{h,cc}`. Real-app checks still need the test window on the current macOS Space (Checkpoint 17).

## Checkpoint 19 — 2026-12-12 (automatic rules, stage 1)

- Built S14a behind `RamosusAutoRules` (off by default): `ramosus_auto_rules_core.h` (pure decisions + `tests/ramosus_auto_rules_test.cc`), `ramosus_auto_rules.{h,cc}` (per-window idle check, per-tab `PageWatcher`), AU-05 in `ArchiveIdleTabs`, `UnseenTag` in page binding, `ResumeActivity(keep_selection)` / `PauseActivity(show_toast)`, settings key `auto_rules` and Settings rows (Automatic / Off).
- Verified: unit tests, contract tests, `mac/build.sh`, real app AU-02 + AU-04 (C16 PARTIAL). AX could see the test window this time.
- Owner is researching APIs listed in `docs/ramosus/AUTO_RULES_RESEARCH.md` (Q1 window close vs quit, Q2 transition/URL normalisation, Q3 never-shown across restart, Q4 sleep time, Q5 drag in progress, Q6 search engine). Each has a conservative fallback already in code; swap in the answers when they arrive.
- Next: S14b (AU-01 group, AU-06 Keep, AU-07 Focus, "Why is this here?", schema v2 columns). Then C05/C06/C10 checks via `check_phase2_more.py` while AX works.

## Checkpoint 20 — 2026-12-12 (owner's API research applied)

- Applied Q1–Q6 from `AUTO_RULES_RESEARCH.md` (answers table there): window close (not quit) pauses open Activities and a cancelled close reopens them; revisit uses the switch-to-tab URL rule and skips history navigations; idle pause only with input in the last minute; tab drags make `SidebarBusy()` true; search terms from non-default registered engines.
- Verified: unit tests, Python tests (72), `mac/build.sh`. Real app with this build: AU-02 PASS again (/tmp/ramosus-auto1e); AU-04 not re-run — 2 of 3 runs lost the window to another macOS Space (AX "no AXButton 'New…'"). AU-04 passed every check on the previous build. Window-close pause not driven in the real app.
- Next: rerun `check_auto_stage1.py` when AX sees the window; then S14b.

## Checkpoint 21 — 2026-12-12 (automatic rules, stage 2)

- Built S14b: AU-01 group (GroupToMake/GroupOps/DissolveOps, provisional + declined openers), AU-06 Keep (schema v2 `use_days`/`last_use_day`, migration tested), AU-07 Focus (FocusRun, respects the user ending it), “Why Is This Here?” in the tab menu, Settings rows.
- Verified: unit, store, Python tests (75), `mac/build.sh`, real app 11/11 (`check_auto_stage1.py`, /tmp/ramosus-auto2b). AX still flaky (window on another Space, or tree incomplete just after New Activity); the check waits longer for the header button.
- Next: S14c (AU-08 side by side + Suggest chip + promotion/demotion, `suggestion` table), then C05/C06/C10 via `check_phase2_more.py`.

## Checkpoint 22 — 2026-12-12 (automatic rules, stage 3)

- Built S14c: AU-08 (Alternation, SplitNow, same-section only), `SuggestionChip` after the Later row, Offer/Accept/Dismiss, Ask First mode for AU-01/AU-04/AU-08 (CheckGroup→GroupNow, ResumeOnRevisit→ResumeNow), promotion/demotion with stats in the DB meta table (`WorkspaceService::Meta/SetMeta`, key `auto_rule_stats`), Settings "Automatic / Ask First / Off".
- Verified: unit tests, Python tests (78), `mac/build.sh`. Not run in the real app: owner is using this Mac and asked to skip real-app (e2e) runs. Ready: `python3 mac/tests/workspace/check_auto_stage3.py /tmp/ramosus-auto3` (and `check_auto_stage1.py` for stages 1–2, `check_phase2_more.py` for C05/C06/C10).
- All §6.8 rules are now built behind `RamosusAutoRules` (default off). Next: real-app runs when the owner allows, then decide default-on per rule (D-08).

## Checkpoint 23 — 2026-12-12 (download signal, one Space per window)

- Owner: go on without waiting for the real-app checks (those run in the background once the Mac is idle 15 min; `run_when_idle.sh` in the session scratchpad).
- Built: Peripheral Signals download dot (C10); per-window Space D-17 behind new flag `RamosusWorkspaceSpaces` (ChooseWindowSpace/FirstUnshown/NeighbourOf in `ramosus_spaces_core.h` with tests; Show refuses a Space shown elsewhere and offers Move Here; MoveSpaceHere moves live tabs without reload; EnsureWindowSpace in BindAll; SaveWindowSpaceOnClose on WillCloseAllTabs; ListSpaces/ShownSpaceLight per window).
- Verified: unit tests (spaces, auto rules, workspace, store), Python tests (83), `mac/build.sh`. Not run in the real app.
- Next: Phase 3 S15 Path (§9.1) — revise §9.1 numbering/requirements first, then core + tests.

## Checkpoint 24 — 2026-12-12 (Phase 3 S15: Path)

- Built Path (§9.1, NG-PTH-01–06): core ops CreatePath/SwitchPath/ClosePath + MainPathOf/OpenPathsOf/CopyIntoPath/KeepInMainCopy with unit tests; Activities: ExplorePath/ExplorePathOf/SwitchActivityPath/KeepTabInMain/CloseCurrentPath (reuse Pause/Resume), header "Activity · Path" title, ⋯ menu (Explore, Paths submenu, Close This Path), tab menu (Explore from Here, Keep in Main).
- Verified: unit tests, Python tests (87), `mac/build.sh`. Not run in the real app.
- Next: S16 Evidence (§9.2) — revise §9.2 numbering first; then Trail (experimental flag).

## Checkpoint 25 — 2026-12-12 (Phase 3 S16: Evidence)

- Built Evidence (§9.2, NG-EVD-01–06): `ramosus_evidence_core.h` (CleanQuote, TextFragmentFor, EvidenceLink, EvidenceMarkdown) + `ramosus_evidence_tests`; `evidence` table, WriteBatch.evidence, `WorkspaceStore::LoadEvidence` + store test; service EvidenceOf/PutEvidence/RemoveEvidence; page menu "Keep as Evidence in ‘X’" (after Copy); header "Evidence · N" submenu (open passage, Copy All as Markdown).
- Verified: unit tests (evidence, workspace, store, auto rules, spaces), Python tests (90), `mac/build.sh`. Not run in the real app.
- Remaining in S16: Conditions/Note editing, comparison table, ⌘⌥E, Trail (experimental). Then Phase 4 (S17 Sync) needs a local sync server for its checks.

## Checkpoint 26 — 2026-12-12 (S16 finished: Evidence editing, Trail, learning controls)

- Evidence: per-item Open / Conditions… / Note… / Remove (Undo).
- Trail (§9.3, flag `RamosusTrails` off): `ramosus_trails_core.h` + `ramosus_trails_tests`; `trail_edge` table + store test; service ReinforceTrail/TrailsFrom/ForgetTrails, weekly fade, history deletion; `ramosus_trails.{h,cc}` records on the 1 s dwell; command bar shows up to 3 "from here" rows.
- D-06 controls: Settings → Privacy → Learning (On by default), excluded sites, Forget Learned Routes and Suggestions; learning Off also stops suggestion counts and AU-06 day counting.
- Verified: six unit suites, Python tests (96), `mac/build.sh`. Not run in the real app.
- Next: Phase 4 (S17 Workspace Sync, §10.1) — needs the local Mori Sync server for checks; or the remaining Phase 3b items.

## Checkpoint 27 — 2026-12-12 (Phase 4 S17: Workspace Sync)

- Built: `ramosus_workspace_sync_core.h` (Items projections, Merge with live-tab rules, FillNavigation, SpacesToAdopt/RenameSpace) + `ramosus_workspace_sync_tests`; `ramosus_workspace_sync.{h,cc}` (Hub per profile: overlay of waiting changes, batched apply, retry, checkpoint before deleting an open Activity; one SyncSource per ws_* collection); `ApplyRemoteSpaces` in Spaces; `ReloadSyncSources` in the engine; Settings → Sync → Activities toggles (off); flag `RamosusWorkspaceSync`; `kReasonSyncDelete = 9`; Evidence changes notify.
- Verified: eight unit suites (incl. existing ramosus_sync_tests), Python tests (102), `mac/build.sh`. Not run with two browsers and a server.
- Next: S18 Share a Scene + Recipe (§10.2–10.3), or the two-browser sync check when real-app runs are allowed (build `sync/server`, two isolated profiles, `--enable-features=RamosusWorkspace,RamosusWorkspaceSync`).

## Checkpoint 28 — 2026-12-12 (Phase 4 S18: Share a Scene, Recipes)

- Built: `ramosus_share_core.h` (SanitizeForShare with all §10.2 rules, CleanShareTitle, ToJson/ParseShared, ShareMarkdown/ShareHtml) + `ramosus_share_tests`; `recipe` table + store test + service API; `ramosus_share.{h,cc}` (SceneOf, Copy as Markdown, Save File/HTML via SelectFileDialog, Open Scene File with FormatUrlForSecurityDisplay preview, Save as Recipe, From Recipe); menus in the Activity ⋯ and New….
- Verified: nine unit suites, Python tests (107), `mac/build.sh`. Not run in the real app.
- Phase 1–4 (S0–S18) now all built behind default-off flags; Phase 5a (S19 Ready/Reflex, Layer 2) is next if continuing; S20 needs owner approval (D-16). Real-app checks for everything since S14b are pending the owner's go-ahead.

## Checkpoint 29 — 2026-12-12 (Phase 5a S19: Ready and Reflex, no LLM)

- Built: `ramosus_ready_core.h` (Score, RankByScore/RankByPause, ReplayResumes for H5, CrowdedTodayIdle) + `ramosus_ready_tests`; `event` table + store test + service RecordEvent/Events/ForgetEvents (90 days); `ramosus_ready.{h,cc}` (ReflexOn, notes on pause/resume, OrderForShelf); Reflex R4 as suggest-only rule `kTidyToday` in the chip; flag `RamosusReflex`.
- Verified: ten unit suites, Python tests (112), `mac/build.sh`. Not run in the real app.
- S0–S19 built behind default-off flags. S20 (Layer 3–4, LLM) waits for the owner (D-16). Outstanding: real-app checks since S14b (owner using the Mac), the two-browser sync check, Phase 3b/4b items, default-on decisions per C row (D-08).

## Checkpoint 30 — 2026-12-12 (Phase 3b/4b leftovers)

- Built: Keep in Main carries Evidence; Compare Paths ("Compare With ▸", plain tab, not a Scene); "Keep as Evidence in New Activity"; share parameter warning; "Open Scene from Clipboard" (async clipboard → always offered, same untrusted reader + preview); recipe Export/Rename/Remove; sync-delete toast "Restore" via `OpenRewindPointAsActivity` (`Checkpoint()` now returns id/at/body hash); Trail rows reopen Later pages with history.
- Verified: ten unit suites, Python tests (118), `mac/build.sh`. Not run in the real app.
- Still open (need visual/real-app work or a Chromium patch/packaging): Path chips, Evidence comparison table, ⌘⇧E/⌘⌥E (after-linux patch), per-URL share preview dialog, file drop + UTI (packaging), Pinned/folder sync, Peripheral Signal for sync-unbound pages, Trail visualisation.

## Checkpoint 31 — 2026-12-12 (crash found by the idle-time run, fixed)

- The idle-time real-app run (13:01, three scripts) failed. Two test instances aborted with Chromium's `Detected dangling raw_ptr in unretained`: `AttachAutoRules`'s window-close handler posted a task binding the closed window's raw pointer. It happens whenever a window closes with `RamosusAutoRules` on. Fixed: the task carries the address as an integer key (as Activities does), and `WindowRules::Shutdown()` stops the 60 s tick and the tab-strip observation at close. Contract test added (no `[](BrowserWindowInterface* key)` posts; Shutdown before DeleteSoon).
- The third script (check_phase2_more) left no crash; its failure was not captured (the runner filtered output) — most likely the window-placement/AX problem.
- Re-armed the idle-time runner with unfiltered output: `run_when_idle.sh` (session scratchpad), logs under `/tmp/ramosus-run2-*`.
- Rerun with the fix (13:10–13:18): no crash in any instance; all three scripts stopped at "timed out waiting for: no window". `pmset -g log` shows the display turned off at 12:55, so idle-time runs cannot see the test window (display off / screen likely locked). Idle-triggered runs are not re-armed; real-app checks need the owner to leave the display on and unlocked (or to run the three commands themselves).

## Checkpoint 32 — 2026-12-12 (AU-08 passes in the real app)

- The owner ran `check_auto_stage3.py` themselves (display on, desktop Space). Fixes on the way, each from a real run:
  - The script started each pair on the tab already active (only 3 of 4 switches); now starts on the other tab (8ba019c).
  - A test window on another Space (behind a full-screen app) has no AX windows; the script now stops early saying so (8a5440d).
  - SplitNow found tabs by page id; with a page open in several tabs (a reused profile restored them) it split background copies. Now splits the handles of the tab selected and the one just left, and shows the split if accepted from a third tab; the script uses a fresh profile per run (5781309).
  - The automatic split ran inside OnTabStripModelChanged → `FATAL tab_strip_model.cc:143 Check failed: !*guard_flag`. Now posted as a task (6277961). Contract tests for both.
- Final run 14:56: RESULTS 10/10 (chips, splits ×3, promoted to auto, auto split, Undo unsplits), no FATAL. Evidence: `evidence/next-gen/s15-au08-*.jpg`.
- Still without real-app evidence: `check_phase2_more.py`, and the hour/day rules (AU-03/05/06/07/09). Next: owner runs `python3 mac/tests/workspace/check_phase2_more.py /tmp/ramosus-more` from a desktop Space.
- 15:03: the owner ran `check_phase2_more.py` (desktop Space): RESULTS 9/9 — MTF moves the 4th+ tab and keeps the head stable; Move to Activity → Kept; Focus hides Today and ends outside; Kept close stays; Done; Delete + Undo; Space round trip keeps history. No FATAL. C05/C06/C10 updated; `evidence/next-gen/c10-focus.jpg`.
- Real-app evidence still missing: hour/day rules (AU-03/05/06/07/09), split restore on Resume, peripheral signals, per-window Space (D-17), Phase 3–5a features (paths, evidence, trails, sync, share, Ready).

## Checkpoint 33 — 2026-12-12 (real-app check for Phase 3–5a, written, not run)

- `mac/tests/workspace/check_phase3_5.py`: one run, keyboard-free (AX on the test PID, CDP into its pages, DB reads), fresh profile, 127.0.0.1 pages. Steps, each recorded on its own (errors and AX names saved as `<step>.err.txt` / `<step>.ax.txt`): activity_ready; evidence_kept (context menu via CDP right-click on selected text, "Keep as Evidence in …"); evidence_opens_passage; path_explored; compare_splits (Compare With › Main); path_switch_to_main; path_close_undo (+ path_closed); recipe_new_activity; trail_edge; second_window_own_space and move_here_moves_space (D-17, flag RamosusWorkspaceSpaces). `--clipboard` adds share_markdown (saves/restores the clipboard's plain text).
- Not covered (and why): Workspace Sync (two browsers + sync server), Ready (20+ resumes), Reflex R4 (2 idle hours), Open Scene from Clipboard (needs typing).
- Unverified assumptions to watch in the first run: AXPress on an NSMenu item with a submenu opens it; CDP's right-click returns once the context menu closes (sent from a thread); 127.0.0.1 pages load with --no-proxy-server (earlier scripts used data: URLs because loopback stalled).
- Next: owner runs `python3 mac/tests/workspace/check_phase3_5.py /tmp/ramosus-p35` from a desktop Space.
- First owner run (15:30): activity_ready passed; from the Evidence step on, AX saw no window and the final capture found no on-screen window — the test window had left the current Space (activateTarget brings it forward; going back to the terminal's Space hides it). No FATAL. The script now waits up to 90 s per step for the window to be on screen and records `offscreen` instead of failing, saves the context menu's items when "Keep as Evidence" is missing (`context-menu.txt`, menu closed via AXCancel), and later steps no longer depend on a tab titled "source".
- Second owner run (15:33): pressing "Keep as Evidence in …" crashed the browser — `FATAL render_view_context_menu.cc:1689 NOTREACHED hit. Update UmaEnumForCommand(). Unhandled IDC: 56980`. SimpleMenuModel::ActivatedAt always calls the delegate's ExecuteCommand, whose RecordUsedItem has no UMA enum for Mori's page-menu ids (56980–57019). Affects every Mori page-menu item (Keep as Evidence, Open Link in Peek). Fixed in patch 0018: RecordUsedItem returns early for `mori::IsMoriMenuItem(id)`. The verify tree got the same edit by hand (round trip of the updated hunk set reproduces it exactly) and its `mori-patches.sha256` marker was updated to the new set; `mac/build.sh` PASS. Contract test added. The "offscreen" lines in that run were the dead browser; the script now reports `crashed` with the FATAL line instead.
- Third owner run (15:42, with the menu fix): evidence_kept, evidence_opens_passage (URL `…/source.html#:~:text=source`), path_explored, path_switch_to_main, path_close_undo (DB status), trail_edge, second_window_own_space, Move Here offered — all True; no FATAL. compare_splits False (script looked the tab up by title right after a resume), recipe_new_activity False ("Save as Recipe" not found in the menu; cause unknown, the Activity showed "0 open, 1 saved").
- The DB of that run showed real data loss: Main's loose pages were moved to the Archive each time Main was paused just before a resume (Explore 31505, switch away 31558, Close Path's Undo 31584). Cause: a live page's tab finishes closing after its unload handlers, i.e. after ScopedKeepPagesOnClose has ended and the Activity is open again, so OnRemoved took it as ⌘W. The Phase 2 check used data: pages and missed it. Fix: `ScopedKeepPagesOnClose::Close()` marks the WebContents (user data) and OnRemoved keeps any marked tab's page; all four keep-scope closes (pause ×2, Space switch, Move Here) go through it. Contract test added; objects + `mac/build.sh` PASS. Not yet run in the real app.
- Script: Activity tab found by URL; Explore/Switch/Undo now also check that the pages survive and their tabs are open (the old Undo check only read the path status); Move Here retries 3× (each AX walk over two windows takes ~25 s).
- Noted, not changed: trail keys drop the port (`http://127.0.0.1/…`, as specified: scheme://host/path), so two local servers on different ports share trails.
- Fourth owner run (15:58, with ac82197): Main's pages now survive Explore and switches; recipe_new_activity True (Save as Recipe → From Recipe → New Activity: 1 → 2 activities); trail_edge, second_window_own_space True. Still failing: compare_splits (no tab of the explored path) and path_close_undo (path restored, but its page has no tab). Same root cause one step later: the paused tabs, still closing, made TabsOf() see the Activity as open, so ResumeActivity took "already open, show its tab" and never opened the path's pages. Fix: TabsOf() and TabForPage() skip tabs marked by ScopedKeepPagesOnClose::Close (`IsClosingKeepingPage`). Contract test; objects + `mac/build.sh` PASS. Not yet run in the real app.
- Same run: move_here_moves_space False — "Move Here" was found, but the press came after the toast had gone (it shows ~6.2 s; one AX walk over two windows took ~25 s, mostly inside web content). ax_act.js / ax_rows.js now skip AXWebArea subtrees (no browser control lives there; no script reads web content through them), and the check presses Move Here at once.
- Fifth owner run (16:11, with 3d817e6 + c329502): RESULTS 13/13 — evidence kept/opens passage, path explored (Main keeps its pages), compare splits, switch to Main, close path + Undo (tabs back), recipe → new Activity, trail edge, second window own Space, Move Here offered and moves Home. C05/C11/C12/C13 updated; evidence `c11-compare.jpg`, `c05-second-window.jpg`.
- After RESULTS the instance crashed on quit (also in the 15:59 and 16:08 runs): `WindowTracker::SyncSpaces` ← `OnSpacesChanged` ← `SaveWindowSpaceOnClose` (second window closing), SEGV at 0xefefefefefeff027 (freed memory). The first window's tracker waited for DeleteSoon with live subscriptions. Fix: `WindowTracker::Shutdown()` (flush pending closed tabs, stop the dwell timer, drop subscriptions, invalidate weak pointers, stop observing, null the window) before DeleteSoon. Contract test; `mac/build.sh` PASS. Not yet rerun.
- Sixth owner run (16:30, with 37647d6): 13/13 again; the instance quit cleanly with two windows open (no FATAL/signal in its log, no crash report after 16:18). Phase 3–5a real-app check done.
- Still without real-app evidence: Workspace Sync, Share a Scene (clipboard; `--clipboard` exists), Ready / Reflex R4, hour/day auto rules (AU-03/05/06/07/09), peripheral signals, split restore on Resume.

## Checkpoint 34 — 2026-12-12 (desktop files renamed from mori to ramosus)

- Owner asked to remove "mori" from file names without breaking dependencies. Scope agreed: desktop + patches, file names and paths only (code identifiers such as `namespace mori`, `IsMoriMenuItem`, prefs keys, traffic annotation ids stay). 210 moves: `linux/mori/` → `linux/ramosus/` (`mori_*` → `ramosus_*`, GN target `ramosus`, tests `ramosus_*_tests`), `linux/patches/NNNN-mori-*` → `NNNN-ramosus-*` (order unchanged), `mac/patches/after-mori/` → `after-linux/`, `append-after-mori-patches.py` → `append-after-linux-patches.py`, `linux/tests/mori_*` → `ramosus_*`. References rewritten in 211 files (includes, GN labels incl. the relative `../views/ramosus/` in patch 0002, header guards, scripts, CI, docs). Kept: `mac/assets/mori-mark.svg` and `windows/assets/mori.ico` (Mori's own logo), `windows/patches/0013-mori-…`, iOS, sync server, `docs/archive/`, runtime names (Linux binary/profile `mori`, `build/mori-patches.sha256`).
- Verify tree: the 167 Chromium files the patches touch got the same path rewrite (backup tar in the session scratchpad); proof: reversing the renamed patch set on them and reversing the original set on the pre-rename backup give byte-identical results (the same 3 patches fail to reverse in both — 0023/0025/0051, rewritten later by rebrand.py). Marker updated; old symlink unlinked, `chrome/browser/ui/views/ramosus` → `linux/ramosus`. `mac/build.sh` PASS (51 objects under the new path), 12 unit tests PASS, Python (mac 126, windows) PASS, markdown test PASS, `ci/checks.py` PASS. A fresh `mac/fetch.sh` tree would get the new names directly.

## Checkpoint 35 — 2026-12-12 (in-app updater, Sparkle)

- Owner asked for in-app updates not via GitHub; chose: mechanism now, host later, Developer ID available. Approved downloading Sparkle 2.10.1 (sha256 1a856d2a…cf27, matches GitHub's digest) into `<vendor root>/../sparkle/2.10.1/` (not in Git); pinned in `mac/vendor.json`, `mac/fetch-sparkle.sh` re-fetches and checks it.
- Built: `ramosus_updater.{h,cc}` + `ramosus_updater_mac.mm` (Sparkle loaded at run time from Contents/Frameworks, not linked; on only with both `SUFeedURL` and `SUPublicEDKey`; app-menu item "Check for Updates…"; delegate refuses relaunch only with `--ramosus-updater-test-no-relaunch`), Settings › About › Updates (toggle + button), command-bar action, `mac/tools/embed_sparkle.py` (from `brand-app.sh`; https-only feed except loopback; ships Sparkle's license), release `sign.sh` signs Sparkle's XPC services/Autoupdate/Updater.app first, `mac/updates.json` (empty), `docs/ramosus/UPDATER.md`, THIRD_PARTY_NOTICES, `mac/tests/test_updater_contract.py` (8 tests). APIs taken from the release's own headers and tools' --help.
- Verified: compiles without warnings, `mac/build.sh` PASS (framework embedded, no feed → off, strict codesign verify OK), Python 134 PASS; `sign_update --ed-key-file` with an openssl test key signs/verifies (tamper rejected), and the derived public key verifies Sparkle's signature independently; `make_test_update.py` produced a signed 195 MB update + appcast whose signature verifies.
- Not yet run: the real-app update (`check_updater.py`), owner to run from a desktop Space.
- Owner runs (17:56–18:10): first launch used the build tree's app (check_phase2_docking overrides RAMOSUS_APP on import; fixed 903f838). Then: "Check for Updates…" found and chosen through AX, Sparkle's "Install Update" pressed, but no install. Sparkle's binary states the rule: the new version must be signed with exactly the same certificate as the old one; ad-hoc signatures never match, so the ad-hoc test update is refused by design. make_test_update.py now signs both copies with mac/release/sign.sh when RAMOSUS_SIGN_IDENTITY is set (the owner's Developer ID; codesign reads their Keychain, not us); check_updater.py saves Sparkle's window texts (`sparkle-windows.txt`). Next: owner reruns both with their identity.

## Checkpoint 36 — 2026-12-12 (owner's UX list)

- Search engines: `ramosus_search_engines.{h,cc}` — Google, Bing, DuckDuckGo, Brave, Perplexity (URLs from Chromium 157's prepopulated_engines.json; Google's plain search URL, no suggestions — its suggest URL needs Google-only parameters/API key), added if missing at each window; Google made default once per profile (`search_engines_set_up` in Ramosus Settings.json); Settings offers exactly these, in order.
- Wording: "mori-sync" in Sync hints/errors → "sync server"; command-bar keywords. `mori://` (internal scheme) kept.
- App icon: `ramosus_app_icon{.h,.cc,_mac.mm}` (NSApp.applicationIconImage) in Settings › About and the empty window.
- Empty window: its field now sits exactly where the command bar opens (`CommandBarInputBounds`, shared with the bar's UpdateBounds) and is not drawn while the bar is open (`IsCommandBarShowing` + visibility callbacks) — no second field.
- Last tab: after-linux 0011 — Chromium's own `close-window-with-last-tab` handling (model ExecuteCloseTabs and delegate CloseTab, both before the reentrancy guard) now keeps the window unless the switch says "always".
- Sidebar: edge drag released 70px past the 190px minimum hides it; from hidden (peeking) a 60px outward drag shows it; posted after release (0005's mid-drag teardown), width restored.
- Tab drag moving the window: after-linux 0012 — dragging every tab in a sidebar window stays a tab drag (Chromium's RunMoveLoop path).
- Favorite drag minimizing: after-linux 0013 — a title-bar double-click (AppleActionOnDoubleClick) only when the second press didn't move (>4pt = a drag's release).
- 0011–0013 applied to root78 with append-after-linux-patches.py; `mac/build.sh` PASS; Python 145 PASS (`test_ux_round_contract.py`). Real app not run (owner on the Mac): `mac/tests/workspace/check_ux_round.py` + a 3-step manual checklist for the mouse-only items.

## Checkpoint 37 — 2026-12-12 (owner's second UX list)

- Command bar ⇄ Settings: one layer at a time (Settings::Show hides the bar; ShowCommandBar closes Settings).
- Settings spacing by meaning (`docs/ramosus/SPACING.md`): sections 24 apart vs title→card 8, titles aligned with card text (16), 44pt rows, label→control 16, hints hug their row (2/10) with no hairline, button rows padded (4/12), column 24/32/24; FlowView now honours insets.
- Spaces bar: drag a chip past the system threshold to reorder (insertion line; drop posted → `MoveSpace` → `spaces::Move`); click still switches. Unit tests for Move/OrderFirst.
- Import order: imported Spaces now come first in the source's order (`OrderSpacesFirst` after commit) — before, a Space that already existed (Home) kept its place and new ones were appended. Arc's own order was already parsed correctly.
- Globe for sites without an icon (after-linux 0014, replaces 0022's rounded square). Low-contrast site icons recoloured for the theme on every site (0015; Chromium did it only for chrome:// pages). Sites' own `media=(prefers-color-scheme)` icons already switch (pages follow the browser color mode). Not handled: unloaded tabs keep their stored icon; SVG favicons with internal @media are decoded light (Chromium TODO).
- Note for the owner: an Explore subagent read the key structure of the owner's real Arc StorableSidebar.json (keys only, it reports) while investigating — against the no-real-profiles rule; nothing was copied. Future agent prompts must forbid reading real browser profiles explicitly.
- 0014–0015 applied to root78; `mac/build.sh` PASS; Spaces/import unit tests PASS; Python 151 PASS. Real app not run: `check_ux_round.py` (+ manual checklist items 1–6).

## Checkpoint 38 — 2026-12-12 (Ramosus Studio design, no code)

- Owner proposed a developer mode beyond Arc (Visual Inspector, Why Inspector, Agent collaboration, Responsive Canvas, Project Spaces, Timeline, State Simulator). Wrote `docs/ramosus/STUDIO_SPEC.md` v0.1 grounded in Chromium 157: in-process CDP via `DevToolsAgentHost::GetOrCreateFor` + `AttachClient` with a restricted `DevToolsAgentHostClient` (no remote port; IsTrusted/MayRead/WriteLocalFiles/AllowUnsafeOperations false), domains DOM/CSS/Overlay/Network/Fetch/Emulation/... present, `emulateNetworkConditions` deprecated → `ByRule`, `OTRProfileID::CreateUnique` for isolated panes, experimental `WebMCP` domain exists. Stages ST0–ST6; recommended first ST0→ST3. Four owner decisions listed in §9. Nothing built.

## Checkpoint 39 — 2026-12-12 (Create Space sheet + accounts)

- New Space no longer uses Chromium's stock NameDialog: a Ramosus glass sheet over the page card (`ShowCreateSpace` in `ramosus_space_editor.cc`) — name with a live chip preview, icon grid, light swatches, Accounts (same as this profile / accounts of another profile / separate accounts = new profile), Cancel / Create Space; Return/Esc; spacing on the SPACING.md scale.
- Other profile: `LoadProfileByPath` → `OpenBrowserWindowForProfile` → wait for Spaces → `CreateSpaceWith`; new profile: `CreateMultiProfileAsync` (named after the Space) → its first Space becomes this one. Chromium windows keep one profile for life, so another Identity's Space opens in that profile's window (P1); single-window handoff is P2 in `docs/ramosus/PROFILES_SPEC.md` (Identity / Context / Mode).
- `mac/build.sh` PASS; Python 155 PASS. Real app not run: `check_ux_round.py` now also checks the sheet (create_space_sheet, create_space_made) + manual item 7.

## Checkpoint 40 — 2026-12-12 (Ramosus Studio ST0–ST3, behind `kRamosusStudio`, default off)

- Built by a 10-agent workflow (4 pure cores in parallel → ST0 → ST1 → ST2 → ST3 → review → fix), then re-verified by the orchestrator.
- ST0 `ramosus_studio.{h,cc}`: dev-target detection (`ramosus_studio_core.h`: loopback auto, registered patterns, `*.test` opt-in, private IPv4/`*.local` suggest toast), in-process CDP via `DevToolsAgentHost::GetOrCreateFor` + `AttachClient`, client untrusted (no local files, no unsafe ops, no port/pipe), DeveloperToolsAvailability respected, Level-1 toolbar (issues · viewport · mode), command-bar action "Ramosus Studio".
- ST1 `ramosus_studio_inspector.{h,cc}` + `_inspector_core.h`: pick via Overlay inspect mode (invisible highlight; Ramosus draws box bands/gaps/measure), padding/margin handles snapping to the spacing scale + page tokens, overrides only in Studio's own via-inspector stylesheet (selector/property/value whitelist), undo/redo, Before/After, emptied when Studio turns off; source from `data-ramosus-src` (Vite plugin `tools/vite-plugin-ramosus/`, zero-dep, node test).
- ST2 `ramosus_studio_why.{h,cc}` + `_why_core.h`: five rule-based diagnoses (overflow, z-index, not centered, not clickable, CSS not applying) with contributing rule + "Try" applied as one undoable override; console error list; "No rule matched → Open DevTools". No AI (STUDIO-AI-1 deferred in `ISSUES.md`).
- ST3 `ramosus_studio_handoff.{h,cc}` + `_handoff_core.h`: Send to Agent sheet — Copy for Agent (Markdown on clipboard, PNG in $TMPDIR), Save to Project Folder (`<folder>/.ramosus/handoff/`, O_EXCL, no symlinks, realpath confined; folder per origin in Ramosus Settings.json, never synced), Keep in Activity; sanitising of URLs/params/password+hidden inputs/csrf meta/data-* tokens; Visual Diff (layout boxes before/after); Session Memory.
- Review found 1 high (sanitiser missed `&amp;`-separated params, relative URLs, hidden csrf inputs) + 3 medium (subframe schemes force-detached the session and left overrides; Keep/Save could land on another tab after a tab switch; ST1 had no unit tests) — all fixed; geometry helpers (Measure/GapBands) still not unit-tested (would need `//ui/gfx/geometry` in the test target).
- Verified: `mac/build.sh` EXIT 0; `ramosus_studio_tests`, `ramosus_studio_why_tests`, `ramosus_studio_handoff_tests` rebuilt and PASS; Python 200 PASS; vite plugin node test PASS. Real app not run: `mac/tests/workspace/check_studio.py` (owner-run).

## Checkpoint 41 — 2026-12-13 (PROFILES_SPEC P2/P3 + Developer Mode per Space, behind `kRamosusIdentities`, default off; passkey signing prep)

- 8-agent workflow (2 pure cores → P2a → P2b → P3 → Mode → review → fix), re-verified by the orchestrator.
- Cores: `ramosus_identity_core.h` (MergeBarOrder, IdentityMark, PlanHandoff, SearchSpaces, Space list helpers) and `ramosus_link_routing_core.h` (Route rules, favorites merge/ShareableFavoriteUrl, SpaceMode); tests `ramosus_identity_tests`, `ramosus_link_routing_tests`.
- P2a `ramosus_identities.{h,cc}`: Spaces bar shows every *loaded* regular Identity's Spaces (no profile is loaded for it) with a coloured mark; picking another Identity's Space hands off the window (target shown at the same frame, current one `Hide()`→orderOut; no hide when fullscreen/minimized/sheet open); hidden windows come back when their Space is chosen, when the last visible window closes, and with ShowInactive at quit (so beforeunload prompts are visible). Order in the current profile's Ramosus Settings.json (`identity_bar_order`), never synced.
- P2b `ramosus_space_list.cc` + command bar: "Go to <Space> — <Identity>" rows and an "All Spaces" sheet with search and keyboard navigation.
- P3 `ramosus_identity_links.{h,cc}`: links from other apps routed by host rules to Identity/Space/Little (patch 0016 path unchanged; source-app rules disabled — openURLs: carries no sender); locked (sign-in required) profiles never opened; Settings › Profiles (Favorites Own/Shared, rules editor); store `Ramosus Identities.json` next to Local State. Shared favorites carry only id/url/title (URL stripped of userinfo, fragment, secret-like params).
- Mode: per-Space `developer` flag (Spaces file, old files read as off), Developer Mode switch in Create Space and Edit Space (needs kRamosusStudio and kRamosusIdentities), Studio runs on any http(s) tab of a developer Space, still honouring DeveloperToolsAvailability.
- Review: 1 high (Little rule bypassed the profile lock) + 5 medium (callback window type, stuck "opening", hidden-window prompts, full URL shared, opted-out favorites lingering) — fixed; JS alert/permission prompt inside a hidden window (outside quit) still doesn't surface it (PROFILES_SPEC §5).
- P4 deferred (tabs must belong to their window's profile; isolated sessions → Studio ST4; work state → Activity/Rewind).
- Passkeys: `mac/release/provision.py` + `sign.sh` `RAMOSUS_PROVISION_PROFILE` embed a Developer ID profile and add `com.apple.developer.web-browser.public-key-credential`; owner submitted the Apple request 2026-12-13 (pending).
- Verified: `mac/build.sh` EXIT 0 (full link); identity, link_routing, spaces, studio, studio_why, studio_handoff unit tests PASS; Python 264 PASS. Real app not run: `mac/tests/workspace/check_identities.py` (owner-run).

## Checkpoint 42 — 2026-12-13 (in-app updates: release tooling)

- Why the owner's Ramosus never updates: `mac/updates.json` has no feed/key (updater off by design), and the copy in use is the ad-hoc-signed build-tree app (`root78/.../out/Default/Ramosus.app`), which Sparkle can never update.
- Fixed a latent blocker: CFBundleVersion was Chromium's `8103.78`, identical for every Ramosus release on one Chromium. `mac/version.json` + `mac/tools/set_bundle_version.py` (run by `brand-app.sh` before `embed_sparkle.py`) make it `<build>.<patch>.<release>`; the visible version stays `157.0.8103.78`. Chromium reads only CFBundleShortVersionString of the outer bundle (`browser_updater_client_util_mac.mm`); the framework path is compiled in.
- `mac/release/updater_setup.py` (owner: `key` → `generate_keys --account ramosus`, `feed <https URL>`, `status`) and `mac/release/publish_update.py` (checks feed/key in app, Developer ID, stapled ticket, Keychain key, version newer than appcast; zips, `generate_appcast`, verifies the entry's EdDSA signature, lists uploads incl. deltas). Nothing uploads.
- Verified: Python 273 PASS, incl. a real `generate_appcast`/`sign_update` run with a throwaway openssl key (two signed entries + delta, repeat version refused, ad-hoc app refused). Not run: a build with the new version step; owner key generation; hosting (owner's choice, pending).
- 2026-12-13 14:53: first updater-enabled release candidate. Owner packaged (`mac/package.sh`, Developer ID RLGU65PCTU) and notarized `dist/Ramosus.app` (submission 14fb8f1f-f73b-4a46-8ebe-b57316e822bb, Accepted, stapled). `verify.sh --expect-developer-id` all PASS (exit 0) at code 4ecce41; CFBundleVersion 8103.78.1, feed https://updates.wovol.com/ramosus/appcast.xml. Next (owner, uses the Keychain key): `python3 mac/release/publish_update.py dist/Ramosus.app ~/ramosus-releases`, set up R2 + `updates.wovol.com`, upload, install in /Applications.

## Checkpoint 43 — 2026-12-13 (Identities closer to Arc, still behind `kRamosusIdentities`, default off)

- Owner asked for Arc's profile model (Space first, profile behind it). P2/P3 already did most of it; three Chrome-isms remained.
- Every listed profile is loaded at launch with no window (`IdentityDirectory::LoadEveryIdentity`; skips omitted, sign-in-required, ephemeral) and kept loaded (`ScopedProfileKeepAlive`, `kBackgroundMode`) so its Spaces stay in the bar after its last window closes; released on deletion (notified before `DeleteProfileHelper` lets go) and teardown. Cost: memory and background extensions of every profile (as in Arc).
- `mac/patches/after-linux/0016-ramosus-identities-no-startup-profile-picker.patch`: `ProfilePicker::GetStartupMode` returns kBrowserWindow when the flag is on (after the forced-picker policy). Recorded in root78 with `append-after-linux-patches.py`. Not the same as `linux/patches/0016` (Little hook).
- Settings › Profiles: Arc-style hint and an "All Spaces…" button with the flag on; "Manage Profiles…" (rename/delete) is still Chromium's picker.
- Verified: `mac/build.sh` EXIT 0; Python 274 PASS. Not run: real app (owner on the Mac). Next: owner-free window → `python3 mac/tests/workspace/check_identities.py /tmp/ramosus-identities`, then make the flag default on, raise `mac/version.json` release to 2, package, notarize, publish as the first auto-update.

## Checkpoint 44 — 2026-12-13 (Arc import keeps one window, behind `kRamosusIdentities`)

- Owner: the installed app (8103.78.1, built before debfd2c, flag off) still feels like Chrome profiles; importing from Arc opened 3–4 windows, one per profile.
- `ArcMultiProfileImport` (ramosus_import.cc) now orders each imported profile's window out after its Spaces are committed, via new `mori::TuckAwayIdentityWindow(browser, keep_visible)` (ramosus_identities.cc; flag-gated; shows the origin first, never hides with a sheet or without a visible origin; `RememberHidden`, so the existing reshow-on-last-close rule applies). The final dialog goes to the origin window; preview/result texts say the Spaces join this window's bar. Flag off: unchanged.
- Build EXIT 0 (root78), Python 275 PASS (new `test_arc_import_keeps_one_window_with_flag`).
- Not verified in the real app. Still to do before release 2: run `check_identities.py` plus an Arc-import run with a synthetic Arc fixture (never the real Arc profile), then flip `kRamosusIdentities` to enabled-by-default and `mac/version.json` release → 2.

## Checkpoint 45 — 2026-12-13 (Settings › Import lists only installed browsers)

- Owner: the Import section should offer only browsers the user actually has.
- `BuildImport` (ramosus_settings.cc) now starts the Arc/Zen/Firefox buttons hidden and shows each once `ProbeImportSources` (the onboarding probe: LaunchServices on macOS; a leftover profile folder does not count; blocked = installed) reports it. `views::ViewTracker` guards against the page being rebuilt before the probe answers. "Chrome and Others…" (Chromium's importer, which lists only what it finds) stays. `FlowView` now skips hidden children and relayouts on child visibility changes.
- Build EXIT 0, Python 276 PASS. Not checked in the real app.

## Checkpoint 46 — 2026-12-13 (real-app check attempted, blocked: screen locked)

- `check_identities.py` (RAMOSUS_APP=root78 out/Default) → `RESULTS {"clean_quit": false}`: "no window" after 140 s. Same without any flag (probe). Cause is not the build: the session's screen was locked (`CGSSessionScreenIsLocked = 1`); no window of any app was on screen, so System Events counted 0 windows. No test processes left.
- Resume: with the Mac unlocked and the desktop in front, `RAMOSUS_APP=/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app python3 mac/tests/workspace/check_identities.py /tmp/ramosus-identities`, then Settings › Import and Arc import (synthetic `--ramosus-import-arc-file`).

## Checkpoint 47 — 2026-12-13 (real-app check, partial)

- Unlocked run of `check_identities.py`: `two_windows` true, `other_identity_chip` true (chip "Home · Your Ramosus"; bar.png shows the other profile's Home with its badge in the Space bar). `handoff_hides_current`, `handoff_back`, `settings_profiles`, `clean_quit` false — but `window_names` returned [] even before the handoff and `profiles-ax.txt` is empty, i.e. the System Events queries returned nothing; the screen was found locked again right after (`CGSSessionScreenIsLocked = 1`), so these four are inconclusive, not failures. "Teardown watchdog expired" also appeared in a flag-less probe while locked, so the quit result needs an unlocked rerun too.
- Resume: same command as checkpoint 46 with the screen kept unlocked (idle lock interrupts AX).

## Checkpoint 48 — 2026-12-13 (real-app checks, unlocked runs)

- check scripts fixed: on macOS 27 a JXA window's `name()` throws, so `window_names` read "no windows"; now AppleScript (window names, Settings menu click). Handoff expectations now follow the chip pressed (both windows are on screen at first, so the AX tree has both windows' chips).
- `check_identities.py` (root78 build, isolated profile, mock keychain), two consecutive runs: two_windows, other_identity_chip, handoff_hides_current, handoff_back, settings_profiles all **true**. clean_quit false ("Teardown watchdog expired", exit 2) — **pre-existing**: the shipped notarized 8103.78.1 dist build exits 2 the same way with no flags (2/2 runs). Separate follow-up.
- New `mac/tests/workspace/check_arc_import_identities.py` (synthetic export: Arc profiles Default + Personal via `--ramosus-import-arc-file`). Run 1: chooser, preview, **one_window true** (only the origin window on screen after importing two profiles), chips "Work · Arc — Personal", "Default Work · Arc — Default" present (the script's expected name was wrong, fixed since), clean_quit true. Settings > Import screenshot (import.png): only **Arc** (export given) and **Chrome and Others…**; Zen/Firefox not installed on this Mac and not shown. The script's AX read of those buttons came back empty (fixed to read any role; not yet rerun). Run 2 hit a locked screen (all false, inconclusive).
- Profile chooser text now Arc-style when Identities are on.
- Next: flip `kRamosusIdentities` to enabled by default, `mac/version.json` release 2, package/notarize/publish (owner).

## Checkpoint 49 — 2026-12-14 (Identities on by default, release 2 built)

- Owner approved ("Turn it on"). `kRamosusIdentities` → `FEATURE_ENABLED_BY_DEFAULT` (ramosus_workspace.cc); contract tests updated in the same commit (`test_flags_off_by_default` list, `test_flag_declared_default_on`). PROFILES_SPEC says "release 2 から既定でオン". Studio stays off (only Developer Mode needs it; the bar and handoff do not).
- `mac/version.json` release 2. Release notes: `docs/ramosus/release-notes/r2.md`.
- Verified: Python 276 PASS; `mac/build.sh` (root78) EXIT 0, `CFBundleVersion 8103.78.2`, Sparkle feed embedded. Not re-run in the real app after the flip (owner on the Mac); the flag-on behaviour was checked in checkpoint 48 with `--enable-features`.
- Known: quit "Teardown watchdog expired" (exit 2) is pre-existing in 8103.78.1 too.
- Next (owner, one at a time): `RAMOSUS_SIGN_IDENTITY="Developer ID Application: …" mac/package.sh` → `mac/release/notarize.sh` → `python3 mac/release/publish_update.py dist/Ramosus.app ~/ramosus-releases --notes docs/ramosus/release-notes/r2.md` → upload the listed files to R2 `ramosus/`, `appcast.xml` last.
- 2026-12-14: owner approved signing and notarization. `mac/package.sh` with Developer ID RLGU65PCTU (root78, code 5707ed1) → `dist/Ramosus.app` CFBundleVersion 8103.78.2; previous r1 app moved to Trash (r1 zip stays in ~/ramosus-releases). `notarize.sh --submit` (profile ramosus-notary): submission 09afd4d4-8e62-4ef4-80f7-95c46c462dc4 **Accepted**, stapled; `verify.sh --expect-developer-id` 0 FAIL (Gatekeeper accepts, ticket stapled). Main executable sha256 prefix 1c486162c708f04c.
- Next (owner, uses the Keychain EdDSA key): `python3 mac/release/publish_update.py dist/Ramosus.app ~/ramosus-releases --notes docs/ramosus/release-notes/r2.md`, then upload the listed files to R2 `ramosus/`, `appcast.xml` last.
- 2026-12-14 16:55: owner ran `publish_update.py` → r2.zip (186M), r2.md, delta 8103.78.2-8103.78.1 (8.7M), appcast with 8103.78.2 (EdDSA-signed zip + delta). Server check: live appcast still lists only 8103.78.1; r1.zip 200, r2.zip 404. Next (owner): upload r2.zip, r2.md, delta to R2 `ramosus/`, then appcast.xml; then I re-check the URLs.
- 2026-12-14 17:xx: owner uploaded r2 (appcast re-uploaded after the first try left the old one). `ship_release.py --only verify`: r1.zip, r2.zip, r2.md, delta sizes match; live appcast == local; **live offers 8103.78.2**. Release 2 is published.

## Checkpoint 50 — 2026-12-14 (one-command release script)

- New `mac/release/ship_release.py`: build → package (Developer ID auto-picked from `security find-identity`) → notarize (+ verify.sh) → publish_update → upload to R2 via `aws s3 cp` (S3 API, endpoint/bucket/profile from `~/.config/ramosus/release.json`, appcast last, `no-cache`, skips files already served with the same size) → verify (served sizes + live appcast bytes). `--check`, `--from`, `--only`. Preflight blocks a new release while the live appcast differs from the local one or the release isn't newer.
- Found: Cloudflare answers 403 to Python's default User-Agent; the script sends `ramosus-release/1`.
- `publish_update.appcast_items_from_bytes` added. Tests: `mac/tests/test_ship_release.py` (8); Python 284 PASS. Upload stage not exercised yet (owner has no R2 API token / `ramosus-r2` profile); `~/.config/ramosus/release.json` created with vendor_root, endpoint/bucket empty.
- Owner setup: R2 API token (Object Read & Write) → `aws configure --profile ramosus-r2` (region auto) → fill endpoint + bucket → `ship_release.py --only upload --check`.

## Checkpoint 51 — 2026-12-15 (Arc import fix, stable bar, import sheet, Space gallery)

- Owner report: Arc import made several profiles; the Spaces bar reordered on every click; the import UI and the Space list were ugly. Research via Codex (public sources only, no Arc data read): Arc profile refs carry machineID (synced Spaces from other Macs), names live in `User Data/Local State`, the main sidebar is the payload after `{"global":{}}`, order in `orderedSpaceIDs`, icon/colour in `customInfo`.
- Causes fixed: (1) profile identity was the whole JSON incl. machineID → now `directoryBasename`; (2) every import created new profiles incl. Default, re-import suffixed "2" → Default goes into the current profile, others reuse remembered/same-named profiles (`ArcDestination`); (3) `MergeBarOrder` put the current Identity first, so a handoff flipped the bar → groups by `ProfileKeyLess`; stored order written to all loaded profiles; (4) with >5 Spaces the active chip replaced the last one → fixed pages (`ChipPage`).
- New: `ramosus_import_sheet.{h,cc}` (choose → progress → done, film/glass, Reduce Motion respected), Space list rewritten as a gallery of tiles in each Space's light, Arc icons/colours/names/order imported, starter Home removed from new profiles.
- Verified: unit `ramosus_import_tests`, `ramosus_identity_tests`, `ramosus_spaces_tests` PASS; Python 285 PASS; `mac/build.sh` EXIT 0 (8103.78.2). Real app `mac/tests/workspace/check_import_sheet.py` (synthetic export + Local State, isolated profile): sheet_choose, sheet_done, one_window, one_new_profile, no_starter_space, reimport_same, bar_stable, gallery, clean_quit all true. Evidence `docs/ramosus/evidence/import-sheet/`. A crash found on the way (kAlert on a dialog role → CHECK) fixed with AnnouncePolitely.
- Not checked: VoiceOver reading of the sheet cards, real mouse hover, a real Arc profile (by rule).
- 2026-12-15: R2 upload set up by the owner (R2 API token: Object Read & Write, bucket `ramosus-updates` only; `aws configure --profile ramosus-r2`, region auto; endpoint and bucket in `~/.config/ramosus/release.json`). `ship_release.py --only upload --check` → preflight OK; read-only `s3 ls s3://ramosus-updates/ramosus/` matches ~/ramosus-releases (5 files, same sizes). Next release: raise release, write release notes, `python3 mac/release/ship_release.py`.

## Checkpoint 52 — 2026-12-15 (owner trial with real Arc: follow-ups)

- Owner trial (their own run, isolated --user-data-dir; I did not read it): two extra empty "Home" Spaces after the import, one of them (another profile's chip) impossible to delete; Spaces only manageable by right-clicking own chips; import sheet looked "AI-made", not like the app (the stream animation is liked).
- Fixes: starter-Space cleanup is now snapshot-based (`SpaceIds` before the commit, `RemoveStarterSpaces(candidates, keep)`), runs for new profiles and for a profile that had only its starter Space (kCurrent included), and treats any non-web page as blank; Arc profiles without Spaces are skipped (parser). Spaces of any loaded profile can be edited/deleted: merged-bar chips of other Identities get Edit/Delete (`PromptDeleteSpaceIn`, editor with a target profile, profile-level Rename/SetIcon/SetLight/SetDeveloper), the Space list has right-click / "…" / ⌘⌫. Import sheet redrawn in the Settings/Create Space language (left title, grouped rows, hairlines, monochrome check boxes and buttons; Space colours and the stream stay).
- Verified: build EXIT 0; unit import/identity/spaces PASS; Python 285 PASS. Not yet run: `mac/tests/workspace/check_import_sheet.py` (now also delete_other, gallery options, no starter Home in either profile) — owner was using the Mac.

## Checkpoint 53 — 2026-12-15 (one window: owner chose "one profile")

- Owner: switching Spaces makes the screen jump (window swap between profiles); the earlier close/quit/placement fixes (60d89be) did not change that. Asked; owner chose "One profile".
- Done: `kRamosusSpacesFromOtherProfiles` (off by default) gates other profiles' Spaces in `IdentityBarFor` (bar, Space list, ⌘K) and `LoadEveryIdentity`; Arc import plans everything into the current profile (`PlanArcImportIntoOneProfile`, name clashes → "Name (Arc profile)"); ⌘K "Copy Spaces from Other Profiles" (`SpaceCopier`, pure `spaces::CopySpacesFrom`, copied ids remembered in the local Little settings map, other profiles untouched, missing Spaces files not read). Real-app check updated: no_new_profile, switch_in_place, delete_space.
- Verified: unit spaces/import/identity PASS; Python 288 PASS; object builds. Not run: real-app check (owner on the Mac).
- Next: `RAMOSUS_APP=/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app caffeinate -d -i python3 mac/tests/workspace/check_import_sheet.py <scratch>/import-sheet7` when the owner allows.

## Checkpoint 54 — 2026-12-15 (other browsers into one profile, Ramosus surfaces, iCloud Passwords)

- Owner: imports from other browsers must also suit one profile; the default-browser prompt and the extensions settings look like official Chromium; the store should be reachable from Extensions; iCloud Passwords shows "couldn't connect to a helper application".
- Imports: Firefox/Zen read every profiles.ini profile with something to bring (`ProfilesFromIni`, `MozillaRoots`, `ReadMozillaProfile`) and use the shared profile sheet (`ShowProfilesSheet`, `ArcMultiProfileImport` now takes its source) into this profile; Chrome reads every profile with bookmarks (`ReadChromeProfiles`), uses the import sheet (bookmark counts on cards), merges with `MergeChromeProfiles` (first keeps the bar, others in a folder of their name). Unit tests `ChromeProfilesIntoOne`.
- Default browser: patch `mac/patches/after-linux/0017-ramosus-default-browser-card.patch` hands `DefaultBrowserPromptManager::MaybeShowPrompt` (after Chromium's own checks) to `ramosus_default_browser.cc`: a glass card (toast glass, spectral rim, app icon, Not Now / Make Default) bottom-right of the page; dismissal counted with `UpdatePrefsForDismissedPrompt`.
- Extensions: Settings › Extensions (`BuildExtensions`: icon, name, description, Options, Remove with confirm, on/off toggle; policy-locked ones not switchable; Get Extensions → Chrome Web Store; Advanced → chrome://extensions). Patch `0018-ramosus-extensions-in-settings.patch` makes `chrome::ShowExtensions` ("Manage extensions") open it. Both patches recorded in root78 with `append-after-linux-patches.py`.
- iCloud Passwords: research (subagent, public sources only): since macOS 15.5 Apple's helper answers only browsers on `apple/password-manager-resources` quirks list (bundle id, signing id, team id via launch constraints). Ramosus writes the host manifest into its own NativeMessagingHosts (`ramosus_native_hosts.cc`, never overwrites); it works only after Apple lists `com.wovol.ramosus` / `RLGU65PCTU`. Tracked as ICLOUD-1 in ISSUES.md (owner action).
- Verified: unit import/spaces PASS; Python 291 PASS; objects build; full app build running. Not run: real app (owner on the Mac); the card and the Extensions page have not been seen on screen yet.

## Checkpoint 55 — 2026-12-15 (iCloud Passwords: asked Apple)

- Owner approved posting. Opened https://github.com/apple/password-manager-resources/pull/1977 adding Ramosus to `web-browser-extension-distribution-information.json` (18 lines, appended; ajv schema valid; the repo's template check passed). Signing verified on the public r2 zip from updates.wovol.com (Identifier com.wovol.ramosus, Team RLGU65PCTU, notarized, spctl accepted).
- Next: watch the PR for reviewer questions; after merge, a macOS update is needed (ISSUES ICLOUD-1 has the check command).

## Checkpoint 56 — 2026-12-15 (real-app check, release 3)

- Owner: "go ahead, then real-app tests, then release".
- Real app (root78 out/Default, isolated profiles, synthetic data):
  - `check_import_sheet.py` → sheet_choose, sheet_done, one_window, no_new_profile, reimport_same, **switch_in_place** (one window through four Space switches), gallery, delete_space, clean_quit all true. `no_starter_space` was false only because the test expected the existing Home to vanish; it holds the open "alpha" page, and `RemoveStarterSpaces` keeps non-blank Spaces by design → expectation corrected.
  - New `check_surfaces.py`: default_card true, card_dismissed true. Found and fixed: the card stayed where it first appeared after a window resize (now a ViewObserver on the page area); Chromium's "Continue where you left off" info bar (patch 0019 turns off `kSessionRestoreInfobar`). Evidence `docs/ramosus/evidence/release-3/`.
  - **Not verified in the real app:** Settings › Extensions. Opening Settings needs the test window active; while the owner works in another app, macOS keeps focus there (System Events' frontmost by pid even brought the owner's own /Applications/Ramosus forward — same bundle id). The test now activates by pid via NSRunningApplication; still not active. Resume when the owner is away: `RAMOSUS_APP=/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app python3 mac/tests/workspace/check_surfaces.py /tmp/ramosus-surfaces`.
- Settings switches now expose role switch, checked state and the row's name (VoiceOver).
- Python 294 PASS; `mac/build.sh` EXIT 0. `mac/version.json` release 3; notes `release-notes/r3.md`.
- 2026-12-15 20:35: **release 3 is live** (`ship_release.py`, owner-approved). Built from code ae9ba7a, CFBundleVersion 8103.78.3, Developer ID RLGU65PCTU, notarization 313dac33-6d65-4df8-8c3a-90b27785d22d Accepted, `verify.sh --expect-developer-id` PASS. Uploaded r3.zip (SHA-256 f384c697…f5545), r3.md, deltas from .1 and .2; verify: every served size matches, live appcast == local, offers 8103.78.3. Commits not pushed.

## Checkpoint 57 — 2026-12-15 (Settings › Extensions checked in the real app)

- New test aid `--ramosus-open-settings=<category>` (`MaybeOpenSettingsFromCommandLine`, called from `CreateSidebarBar`, first window only, 2 s after it is built): the app menu needs an active window, which macOS won't give the test window while the owner works in another app.
- `check_surfaces.py` (root78 out/Default, synthetic extension via --load-extension, isolated profile) → default_card, card_dismissed, **extensions_page** (name, description, Options, Remove, switch, Get Extensions, Advanced), **toggle_off** (AXSwitch "Ramosus Test Helper" 1 → 0; Options hidden and icon dimmed when off) all true. Evidence `docs/ramosus/evidence/release-3/settings-extensions*.png`.
- Found and fixed in the same run: the category rail cut "General"/"About" short with 11 categories (tighter padding, no gaps); Chromium's "Set Ramosus as your default PDF viewer" bar (patch 0020 turns off `kPdfInfoBar`).
- Python 296 PASS; build EXIT 0. These fixes are after release 3 (not shipped yet).

## Checkpoint 58 — 2026-12-16 (acceptance matrix brought up to date)

- Owner asked what is still unbuilt; the matrix had not been updated since 2026-12-12. Statuses now follow recorded runs (no new runs): 13 PASS (new: A11, A16, B01, B02, R04), 31 PARTIAL, 8 NOT RUN (A15, B05, B07, B09, C15, R02, R05, R07), 1 FAIL (R01), 1 BLOCKED (R08).
- R01 FAIL: engine 157.0.8103.78; Chrome Stable 159 since 2026-12-08 (secondary reports). An engine update is the main release-safety gap.
- Not built yet: Ramosus versions of permission bubbles, chrome://settings pages and the puzzle menu; ⌘⇧E, ⌘⌥E, Evidence comparison table, per-URL Share preview, Today download glow; written update rollback strategy (R06).
- 1a3a1fc (Settings rail, patch 0020) still local, unreleased.

## Checkpoint 59 — 2026-12-16 (engine 159 started; security, licence, rollback reviews)

- Owner approved the order: engine update first, safety checks while it builds.
- **Engine 159** on branch `build/chromium-159` (worktree `/Volumes/Development/Projects/ramosus-159`, vendor tree `/Volumes/Development/ramosus-verify/root159`, commit 229d895): pins ungoogled 159.0.8154.58-1 + wrapper 159.0.8154.58-1.1; 157 hand-port replaced by the 159 wrapper's crashpad/clang-format/Safe Browsing patches; all 79 Ramosus patches rebased with `mac/tools/rebase_patches.py` (state in `/Volumes/Development/ramosus-verify/rebase159/`); `gn gen` OK. Full compile running: `/Volumes/Development/ramosus-verify/build159.log` (`ninja -k 0`).
- Resume 159: when the build ends, `grep -E "^FAILED|error:" /Volumes/Development/ramosus-verify/build159.log`, fix in the worktree (Ramosus code in `linux/ramosus`, patch fixes in the tree then regenerate that patch), rebuild with `cd /Volumes/Development/ramosus-verify/root159/build/src && ninja -C out/Default -j 10 -k 0 chrome`, then `mac/brand-app.sh`, unit tests, real-app checks.
- **Licence gap (A14/R03):** releases 1–3 carry Chromium's placeholder chrome://credits page. Fixed in build scripts (`generate_about_credits=true`; LICENSE + THIRD_PARTY_NOTICES copied into the app; test_licence_contract). Not yet verified on a built app.
- Reviews: `docs/ramosus/SECURITY_PRIVACY_REVIEW.md` (A15 PASS, R02/R07 PARTIAL), `docs/ramosus/ROLLBACK.md` (R06). New issue STORE-DOWNGRADE-1.
- Python 299 PASS (main branch), 296 PASS (159 branch).

## Checkpoint 60 — 2026-12-16 (Chromium 159 compiles, unit tests pass)

- Branch `build/chromium-159`, worktree `/Volumes/Development/Projects/ramosus-159`, vendor `/Volumes/Development/ramosus-verify/root159`.
- First full compile: 4 failures, all fixed — `0007`/`0028` (folder rows read the container through `UnpinnedTabContainerView()`; `collection_node()` moved to public), `ramosus_window_events` (`ui::EventTypeSet`), `ramosus_peek.cc` (159 removed `TabHelpers`/`PreviewTab`; Peek pages get helpers only when promoted — ISSUES PEEK-159-HELPERS). Edited patches round-trip against the tree; marker `root159/build/mori-patches.sha256` updated.
- Rebuild: `ninja chrome` EXIT 0 (`build159b.log`). `brand-app.sh`: CFBundleVersion 8154.58.3, licence files in `Contents/Resources`, chrome://credits real (`gen/components/resources/about_credits.html`, 475 entries, no placeholder).
- Unit tests: `out/Tests` (`gn gen --root-target=//chrome/browser/ui/views/ramosus/tests`, build the 17 executables by name — `tests:all` pulls base_unittests data and fails). 17/17 PASS. Python 299 PASS.
- Not done: real-app run of the 159 app (paused while the owner uses the Mac), Sparkle (`mac/fetch-sparkle.sh` not run in this tree), release.
- Next: when the Mac is free, launch `root159/build/src/out/Default/Ramosus.app` with a fresh `--user-data-dir` and run the e2e set + PEEK-159-HELPERS checks; then owner decides on release 4 on 159.

## Checkpoint 61 — 2026-12-17 (159 build checked in the real app: e2e 31/31)

- First real-app run of the 159 build: 16/30. The same failing test passed on the 157 build, so it was a regression: the browser crashed on opening any page sheet — `FATAL:ui/views/controls/label.cc:1009` (a 157 DCHECK became `CHECK(..., NotFatalUntil::M163)`, fatal in non-official builds).
- Fixes: `mac/patches/after-linux/0021-ramosus-not-fatal-checks-as-official.patch` (DUMP_WILL_BE_CHECK / NotFatalUntil log like official builds when DCHECKs are off; ISSUES CHECK-SEVERITY-1 — releases 1–3 have the fatal behaviour); `mac/tests/e2e/run.py` fails any test whose browser log has `Check failed`; `ramosus_overlay.cc` `SheetHost` turns off subpixel text in page sheets; `FolderNameLabel` the same; patch 0029 accepts smooth-corner focus-ring paths (`CHECK(!path.isEmpty())`).
- Stale tests (failed on 157 too): import sheet redesign (text in AX names/descriptions, `·` summary, Done button, imported Spaces before Home in Arc's order) and two onboarding screenshots made best-effort. Import sheet now exposes its subtitle and the Space names to VoiceOver.
- New e2e: `test_peek_page_gets_no_permission_until_promoted`, `test_licence.test_credits_page_is_the_real_one`.
- Results: e2e 31/31 PASS (`/Volumes/Development/ramosus-verify/e2e159d.log`) + `test_licence` PASS; Python 302 PASS; C++ unit tests 17/17 (checkpoint 60, no change to their code).
- Not done: Sparkle in the 159 build (`mac/fetch-sparkle.sh`), notarized release 4 (owner decision), merging `build/chromium-159` into the release branch, invalid-certificate page check.

## Checkpoint 62 — 2026-12-17 (release 4 built, signed, notarized; paused)

- `release` 4 (d3522bf), notes `docs/ramosus/release-notes/r4.md`. Built from root159 via `RAMOSUS_RELEASE_SETTINGS=<copy of ~/.config/ramosus/release.json with vendor_root=root159>`; stages build, package, notarize done: `dist/Ramosus.app` CFBundleVersion 8154.58.4, Sparkle feed set, Developer ID, notarized + stapled, `verify.sh --expect-developer-id` all PASS.
- e2e on the signed app was started and stopped by the owner (they are using the Mac); no result recorded.
- Next when the Mac is free: `RAMOSUS_APP=$PWD/dist/Ramosus.app python3 mac/tests/e2e/run.py`; then back up `~/ramosus-releases/appcast.xml` and run `--only publish` (local only); `upload` only with the owner's explicit go-ahead.

## Checkpoint 63 — 2026-12-17 (release 4 live; engine-update cost work started)

- 2026-12-17 ~19:15: **release 4 is live** (owner asked "リリース4をアップロードして"). `--only publish` (appcast backed up as `~/ramosus-releases/appcast.xml.before-r4`), `--only upload`, `--only verify`: every served size matches, live appcast == local, offers 8154.58.4. r4.zip SHA-256 5caabeac…6d76f837 (201,393,076 bytes); deltas from 8103.78.1/.2/.3 (~65 MB each, ~20 min to generate). The signed-app e2e was **not** run (owner paused real-app tests); the unsigned 159 build passed 31/31 + licence. Commits not pushed.
- Owner's Mac mini: installed app replaced by release 3 from the update server (signature + notarization checked), old data moved to Trash and Trash emptied at the owner's request; owner re-imported from Arc themselves.
- Chromium Stable is **160.0.8195.45**, Beta 161.0.8219.4 (chromiumdash, 2026-12-17); ungoogled-chromium newest tag 159.0.8154.58-1 (PR #4095 → 159.0.8154.107). Release 4 is one major behind Stable until ungoogled ships 160.
- Engine-update work (`docs/ramosus/ENGINE_UPDATES.md`): patch 0023 replaced by `linux/tools/product_strings.py` (+ JSON, 1,029 messages, 2 hand texts), byte-identical on the 159 tree except the STRINGS-MORI-1 fix; `mac/tools/patch_set.py` is the one manifest list; root159 re-recorded (`mori-patches.before-product-strings.sha256` kept). Nightly trial `mac/tools/next_engine_trial.py` + LaunchAgent template/installer (not installed; owner decision). Python suite 312 PASS.
- Not yet: incremental build of root159 with the new strings (release 5 material), first `--build` trial night.

## Checkpoint 64 — 2026-12-18 (performance: official build, waste patches, measurement tools)

- Owner request 2026-12-18: "Make Ramosus 100x faster and 100x lighter." Told the owner (Japanese) that 100x is not physically possible for a Chromium browser; the work maximises measured gains. Owner decisions (AskUserQuestion): **PGO profile download approved**; real-app (windowed) measurements may start automatically **only after 10 min without keyboard/mouse input** (headless any time).
- Findings and plan: `docs/ramosus/PERFORMANCE.md` (draft; results section pending). Releases 1–4 shipped the *development* build (no ThinLTO/PGO, 1.3 M local symbols = 178 MB of the 453 MB framework).
- Changes (branch `build/chromium-159`, worktree `/Volumes/Development/Projects/ramosus-159`):
  - `mac/build.sh` / `mac/package.sh`: `RAMOSUS_BUILD=release` → `out/Release`, official build, ThinLTO, `chrome_pgo_phase=2`, stripped, unstripped copies kept; dev kind unchanged. `ship_release.py` builds/packages the release kind and keeps `out/Release/*.unstripped` (LC_UUID-matched) in `~/ramosus-symbols/<version>`.
  - `mac/tools/fetch_pgo_profile.py`: profile `chrome-mac-arm-8154-1796161650-f790ab6a…profdata` fetched (88.5 MB stored gzip, MD5 + SHA-1 checked) into root159 `chrome/build/pgo_profiles/`.
  - Patch `0024-ramosus-omnibox-popup-on-focus`: `kOmniboxWebUIPopupDeferCreation` on + `create_on_focus` true — Ramosus never focuses the omnibox in normal windows (command bar), so the WebUI popup renderer made at launch is never used.
  - Attribution on release 4 with the matching Chromium switches (tables in PERFORMANCE.md): profiler idle CPU 0.73% → 0.04%, wakeups 38 → 2.8/s (20–40 s window); Gemini −1 process, −17 MB for ~30 s; omnibox popup −1 process, −24 MB for the session. Raw: `/private/tmp/claude-501/s/756085021927/scratchpad/attr1`, `attr2` (scratch).
  - e2e safety: `driver.send_keys` refuses unless the test browser is frontmost (System Events types into the frontmost app); `run.py --wait-idle 600` (first test after 10 quiet minutes, later ones after a 3 s quiet check). `mac/tests/test_e2e_safety.py`.
  - Patches: `0022-ramosus-no-stack-profiler` (UMA call-stack profiler runs 100% of sessions in non-Google builds, no uploader; owner's running app shows 4 helpers with `--start-stack-profiler`), `0023-ramosus-no-gemini-extension` (`kApiGlicPrivate` off: Gemini component extension SW renderer at launch). A first `0023-ramosus-no-preloaded-webui` was dropped: smart preload only preloads a WebUI the profile engages with, so it is a speed feature (contract test `test_webui_preload_is_kept`).
  - `mac/tests/perf/waste_check.py` (headless; fails release 4 on all three, passes it with the three switches); `launch.py` records Chromium's startup histograms. Contract tests split: `test_release_build_contract.py` (build kinds) and `test_waste_contract.py` (patches).
  - `launch.py` also times tab switches (Chromium's `Browser.Tabs.TotalSwitchDuration3` after switching through the tabs with DevTools' activate = `TabStripModel::ActivateTabAt`); recorded headless too (verified: 6 switches, mean 8.5 ms on release 4).
  - Plane: owner decisions added as RAMOS-10 (UI languages to ship) and RAMOS-11 (Memory Saver default), label 要判断. B07 belongs to RAMOS-6 (comment there with the evidence; B05/B09/C15 remain).
  - Commits (not pushed; the branch has no upstream): 8fc625a, b40376e, cd17b18, ec26996 (perf tools), 9cfb20f (e2e safety), 054a53b (release build kind, PGO fetch, symbols, docs), 5f037d5 (patches 0022–0024, `test_waste_contract.py`, PERFORMANCE.md).
  - Fixed `mac/tools/append-after-linux-patches.py` (NameError `rebrand` → `rewriters`, commit 8fc625a). Perf tools `mac/tests/perf/` (commit b40376e; `APP::FLAGS` variants added after).
- root159 state (09:45): build stopped at 9,659/58,129 to avoid a second ThinLTO link; preload patch reversed in the tree (`drop0023-root159.py`, previous manifest kept as `mori-patches.before-dropping-0023-ramosus-no-preloaded-webui.sha256`) and trashed from the repo; Gemini patch renumbered 0023 and omnibox patch 0024, both recorded with `append-after-linux-patches.py` (manifest `03d82667…` = `patch_set.py --digest`; previous `mori-patches.before-0023-ramosus-no-gemini-extension.sha256`).
- Release build **done**: `build159-release-b.log` 09:43:43–14:36:29 `EXIT 0`, no FAILED (command: `RAMOSUS_VENDOR_ROOT=/Volumes/Development/ramosus-verify/root159 RAMOSUS_BUILD=release JOBS=10 bash mac/build.sh`). Verified 14:37–14:50: packaged to `perf/official/Ramosus.app` (CFBundleVersion 8154.58.4, same as release 4: a measurement build, not a release); 0 local symbols, framework UUID 4C4C44E6-5555-3144-A170-1D97CAB9C30E = `out/Release/Ramosus Framework.unstripped`; `codesign --verify --deep --strict` OK; 17 unit tests pass; `symbol_plan` pairs all 16 shipped binaries; `waste_check.py` OK; size app 604.0 → 394.8 MB, zip 201.4 → 173.7 MB (PERFORMANCE.md). Dev kind checked with `--setup-only` on root159: `out/Default/args.gn` byte-identical (sha256 0f7c96fc…), gn gen OK.
- Locale numbers corrected: 82 UI languages (76.9 MB); release 4's 84/79.3 MB included the dev-only pseudo-locales ar_XB/en_XA (comment on RAMOS-10).
- Armed after the build (scripts outside the repo, in `/Volumes/Development/ramosus-verify/perf/`):
  - `after_build.sh` (log `after_build.log`): waits for the build's `EXIT` line; packages to `perf/official/Ramosus.app` (never over `dist/Ramosus.app` = release 4 baseline); local-symbol count and UUIDs; codesign verify; `app_size.py` both apps with zips; builds and runs the 17 unit-test executables (out/Tests, under the build lock); profiler A/B on a quiet machine; `launch.py --headless` release 4 vs official (5 runs, 10 tabs); Speedometer 3.1 headless (5 runs × 10 iterations).
  - `chain_windowed.sh` → `windowed.sh` (log `windowed.log`): after the above, windowed `launch.py --min-idle 600` and `RAMOSUS_APP=perf/official/Ramosus.app mac/tests/e2e/run.py --wait-idle 600` (owner idle ≥ 10 min only).
  - If the session ended: re-run whichever step has no output, the same way.
- Headless A/B **done** (each run only at 1-min load < 3; 15:56–21:53): profiler on a quiet Mac 1.42% → 0.27% CPU, 58.8 → 2.7 wakeups/s; release build vs release 4 with 10 tabs: Speedometer 3.1 41.5 → 57.2 (1.38×), 16 → 15 processes, 318.0 → 292.9 MB, CPU 0.67% → 0.32%, wakeups 14.3 → 7.3/s, tab switch mean 16.6 → 13.8 ms, launch unchanged. PERFORMANCE.md filled, ACCEPTANCE_MATRIX B07 **PASS (headless)** + test log entry (commit abf71dc). Plane: RAMOS-6 (B07), RAMOS-3 (19 unpushed commits), RAMOS-10 (82 languages) commented.
- 21:53–22:33 windowed runs **ran on a locked screen** (owner left ~21:32, display off from 21:32:31, `CGSSessionScreenIsLocked=Yes`): windowed launch recorded (release build launch 15–20% quicker to the first window, main loop 493 → 393 ms; −24.7 MB; CPU 0.62% → 0.36%) but no tab switches (nothing presented); e2e 1/32 with 31 "no window" (System Events sees no windows behind the lock screen; browser started in every test, no crash/CHECK) — not a product result. Tools fixed (a0e896c): windowed runs and `--wait-idle` also wait for an unlocked screen and an awake display. Docs 6f2d986. Python suite 363 PASS.
- Conflict for the owner: display sleep (10 min) = the idle wait (10 min), and the owner locks the Mac when leaving, so idle-only windowed runs cannot happen automatically. Plane **RAMOS-12** (検証): e2e on the release build + windowed tab switches, ~40 min on an unlocked screen, required before release 5.
- 2026-12-19 owner decision: the official build's e2e runs before release 5, not now ("リリース前に回す"). Made part of the release so it cannot be skipped by accident (f72924b, 6072e15): `ship_release.py` stage `e2e` between package and notarize runs `caffeinate -d python3 mac/tests/e2e/run.py` on the signed `dist/Ramosus.app` (about 50 min; 31/31 took 50.7 min on 2026-12-17); a failure stops before anything goes to Apple, resume `--from e2e`. Why `caffeinate -d`: the display sleeps after 10 min without input and the screen then locks; the 12-17 pass had a display-sleep assertion from another `caffeinate` (PID 33278, `pmset -g log`), so the tests' own input is not known to keep the display on. `run.py` without `--wait-idle` now exits 2 before the first test on a locked screen or sleeping display. Python 366 PASS. RAMOS-12 commented.
- Windowed tab switches (B07, RAMOS-12) cannot run on this Mac as the tool stands: windowed `launch.py` waits for ≥ 600 s without input before every launch and also for an awake display, and the display sleeps at 600 s. At release prep, decide with the owner (an attended mode for `launch.py`, or keep the headless numbers). Command once possible: `python3 mac/tests/perf/launch.py --app <release 4> --app <release 5> --root <scratch> --runs 5 --tabs 10`.
- Next: release 5 = owner (raise `release` in `mac/version.json`, write `docs/ramosus/release-notes/r5.md`, `python3 mac/release/ship_release.py`; tell the owner first that the e2e stage needs ~50 min with the Mac unlocked and left alone).

## Checkpoint 65 — 2026-12-19 (release 5 built and signed; e2e waits for the owner)

- 13:15 owner: "リリースしてください". Plane **RAMOS-13** (release 5). RAMOS-2 (release 4 publish/upload) closed as already done on 12-17.
- `release` 5 + `docs/ramosus/release-notes/r5.md` (17c658d). Settings: `RAMOSUS_RELEASE_SETTINGS=/Volumes/Development/ramosus-verify/release159.json` (copy of `~/.config/ramosus/release.json` with vendor_root = root159, as for release 4). `ship_release.py --check` → preflight OK (Developer ID, notary profile, R2, live appcast == local, 5 > live 8154.58.4).
- build (`r5-build.log`, EXIT 0): patch digest 03d82667…fab matched the tree; ninja re-ran only about_credits/verify_libraries; framework UUID 4C4C44E6-5555-3144-A170-1D97CAB9C30E = the measured release build, so PERFORMANCE.md's numbers are this binary's. CFBundleVersion 8154.58.5, Sparkle feed embedded.
- package (`r5-package.log`, EXIT 0): `dist/Ramosus.app` signed `Developer ID Application: Takumi Shiraishi (RLGU65PCTU)`, hardened runtime; 16 unstripped binaries in `~/ramosus-symbols/8154.58.5`. `verify.sh --expect-developer-id`: all PASS except Gatekeeper and stapled ticket (expected before notarizing). `app_size.py`: 395.2 MB app, 173.8 MB zip. `waste_check.py` (headless) on the signed app: OK.
- e2e: owner chose to start it later (needs ~50 min, Mac unlocked and untouched). Resume when the owner says so:
  `cd /Volumes/Development/Projects/ramosus-159 && RAMOSUS_RELEASE_SETTINGS=/Volumes/Development/ramosus-verify/release159.json python3 mac/release/ship_release.py --from e2e > /Volumes/Development/ramosus-verify/r5-e2e.log 2>&1`
  (e2e → notarize → publish → upload → verify). The test app shares the `com.wovol.ramosus` defaults with the installed copy, so Sparkle's last-check time may move.
- 19:02 owner: "今から始めて". e2e stage (`r5-e2e.log`): **32/32 PASS** on the signed `dist/Ramosus.app` 8154.58.5, 19:02:11–20:04:51 (62.7 min), run dir `/var/folders/9x/k_q448_d391_mqnzhbt9wl5m0000gn/T/ramosus-e2e-20261219-190211`; no caffeinate/run.py left afterwards.
- notarize stage (`r5-notarize.log`, 20:05:24–20:06:45): notarytool **Accepted**, submission 9f254081-fe0c-4cc3-99ea-28ec71815d9f; stapled; `verify.sh --expect-developer-id` all PASS (Gatekeeper "Notarized Developer ID", ticket stapled).
- publish stage started 20:07 (`r5-publish.log`); appcast backed up first: `~/ramosus-releases/appcast.xml.before-r5` (5190 bytes, sha256 e6796e60…6891611). Then `--only upload`, `--only verify`.
- publish (`r5-publish.log`, 20:07–20:35): appcast item 8154.58.5 + deltas from 8154.58.4 (90.2 MB) and 8103.78.1/.2/.3 (~104 MB each); release 2's item dropped from the appcast (its delta moved to `old_updates/`; r2 users still get release 5 through its delta); notes identical to `r5.md`. upload (`r5-upload.log`, 20:35:59–20:36:22): 9 files already there skipped, 6 new files, appcast last. verify (`r5-verify.log`): all 15 served sizes match, live appcast == local. **2026-12-19 20:36 JST: release 5 is live** (appcast offers 8154.58.5). zip 173,790,020 bytes sha256 be50725a…f480af1afdc; appcast sha256 06ec8a6f…aeb2af3a.
- Docs: e2e takes about an hour (32 tests, 63 min), not 50 minutes (ship_release.py, UPDATER.md, RELEASE_PROCESS.md, e2e README); ACCEPTANCE_MATRIX R01/R04/R06 + test log entry.
- Next: owner decisions only — merging 159 into a release branch (RAMOS-3), windowed tab switches (RAMOS-12: attended `launch.py` mode or keep the headless numbers), RAMOS-10, RAMOS-11. Engine: watch for ungoogled-chromium 160 (Chrome Stable 160 since mid-December; R01 FAIL until then).
- 2026-12-21 owner: "push して". `build/chromium-159` pushed to origin (WhiteStoneTak/ramosus) as a new branch with `-u`, this commit last: the 32 commits after origin/feat/material-welcome (a104de1), with the sources of releases 4 and 5. Checked first: added lines have no key/token/private-key patterns, R2 account endpoint, NDA terms or owner e-mail (the one `aws_secret_access_key` and one `/Users/takumi` are sentences in SECURITY_PRIVACY_REVIEW.md about scans); the two added PNGs (`evidence/release-3/settings-extensions*.png`) show only the test window with a synthetic extension; all 32 by the same author as the 109 already on origin; Python 366 PASS. origin/feat/material-welcome stays at a104de1 (its 4 newer commits are in this branch); nothing merged, no release or settings changed on GitHub.

## Checkpoint 66 — 2026-12-21 (two-finger swipe switches Spaces)

- Owner: "スペースの切り替えが、二本指の左右スライドでできない。できるようにして。"
- 3209d46: `ramosus_space_swipe_core.h` (`SpaceSwipeTracker`, pure logic) + `ramosus_space_swipe.{h,cc}` (pre-target scroll handler on `VerticalTabStripRegionView`, attached from `CreateSidebarBar`; `SwitchSpaceBy` posted with a WeakPtr, RTL flips the direction). Swipe left → next Space, right → previous; axis lock 15, switch at 75, reset after 0.3 s (Chromium's `VerticalTabStripFocusSwipeController` values); once per swipe; the coast after a swipe is eaten, after a vertical scroll it is left alone; wheel ticks never switch; nothing while `TabDragController::IsActive()` (the region's `IsDragging()` is protected, so the first dev build failed on it).
- Tests: `out/Tests/ramosus_space_swipe_tests` 10 cases all passed; `mac/tests/test_space_swipe_contract.py` 4 OK; Python suite 370 PASS. Dev build `mac/build.sh` (root159, `swipe-build.log`) EXIT 0 → `out/Default/Ramosus.app`.
- Not verified in the real app: the screen was locked (HID idle ~146,800 s). Plane **RAMOS-14**. Not pushed (the push approval of 12-21 covered that push only).
- Next: RAMOS-14 when the owner is at the Mac (owner tries it, or a windowed AX run on the test PID with their go-ahead); otherwise as checkpoint 65.

## Checkpoint 67 — 2026-12-21 (Shields: built-in ad and tracker blocking)

- Owner: "https://github.com/morluto/rea reverse engineer Brave. Plan first and integrate to this browser." Brave Shields is open source (MPL-2.0), so its source was read instead of reverse engineering the binary; plan `docs/ramosus/SHIELDS_PLAN.md` (6748b9f). Owner: "計画どおり始めて" — approves the downloads, GPL lists and scriptlets in the app, default on, Brave's default lists.
- 57e7d8e S0: adblock-rust 0.13.11 + 14 crates vendored in `linux/shields` (linked as `//third_party/rust/ramosus_shields`), cxx bridge, `ramosus_shields_engine_tests`.
- 3b4012d S1–S2: proxying URLLoaderFactory (block / uBO stand-in / removeparam), cosmetic rules over a channel-associated mojo interface (`linux/shields_page`, linked as `//components/ramosus_shields`), scriptlets at document start, per-site off (tab menu, command bar), Settings › Privacy › Shields, lists tooling (`mac/shields_lists.json`, `fetch_shields_lists.py`, `assemble_resources.mjs`, `embed_shields_lists.py` in brand-app). Patches **0025** (hooks) and **0026** (document start) appended to root159 with `append-after-linux-patches.py` (manifests `mori-patches.before-0025…`, `…before-0026…`). Found and fixed on the way: rule text like `tikimall.*` reached `HostIsRegistryIdentifier`'s CHECK (a crash on the first real list load); `ExecuteScript` in `DidCreateDocumentElement` silently did nothing (`ScriptForbiddenScope`).
- f509f49 S3: daily updates with checks, trial engine and rollback; releases fetch the day's lists and refuse an app without them.
- Evidence: `RAMOSUS_SHIELDS_SNAPSHOT=/Volumes/Development/ramosus-verify/shields/current out/Tests/ramosus_shields_engine_tests` (177,037 rules in 8 lists, compile 76 ms, cache 8.9 MB loads in 1 ms, ~4 µs per check, youtube.com 17 selectors + 88 KB scriptlets); `ramosus_shields_core_tests`; `python3 mac/tests/shields/shields_check.py out/Default/Ramosus.app` **26/26** headless with a synthetic local HTTPS server (nothing leaves the machine); Python **378 OK**; memory (headless, 2 runs) browser +13 MB with Shields on, renderer unchanged.
- Lists snapshot: `/Volumes/Development/ramosus-verify/shields/2026-12-21` (`current` links to it); uBO 1.78.0 source tarball sha256 32473701…d562c.
- Not done / not verified: real sites (YouTube etc.) — owner; Speedometer with Shields on; Release build and signed package; procedural cosmetic filters; list signing; blocked-count badge. Gaps listed in SHIELDS_PLAN.md › Status. Nothing pushed.
- Next: owner's real-site check (dev build `root159/build/src/out/Default/Ramosus.app`, own profile), then a release decision (RAMOS-3 merge of 159).
- 2026-12-21 owner: "main へのマージなど branches の処理を行なって". main (1ff9ec5) was an ancestor of `build/chromium-159`, so main was fast-forwarded to 243bad0 (no merge commit) and pushed; Python 378 OK beforehand. Deleted, all already contained in main: local `build/macos-157`, `build/macos-157-78`, `feat/material-welcome` and `origin/feat/material-welcome`. Kept `build/chromium-159` (worktree `../ramosus-159`, where work continues); the main checkout `/Volumes/Development/Projects/ramosus` is now on `main`. Branches on origin: `main`, `build/chromium-159`. No GitHub Release or repository setting changed.

## Checkpoint 68 — 2026-12-21 (release 6 built and signed; waits for the owner)

- Owner: "今回の変更（ads）は反映された？releaseに出して欲しい。" The installed `/Applications/Ramosus.app` is 8103.78.3 (release 3, no Shields). Release 6 = Shields + Space swipe: `release` 6, notes `r6.md` (1c6737c). Owner's rule: release notes carry only "Ramosus <Chromium version>", no internal release numbers (a9d3a57, UPDATER.md).
- `ship_release.py --check`: one problem — **notary profile `ramosus-notary` is no longer in the Keychain** ("No Keychain password item found"); Developer ID and the Sparkle key item are present.
- build (`r6-build.log`, EXIT 0): out/Release 8154.58.6, Shields code in the framework, lists 2026-12-21 (8 lists, 177,037 rules) embedded. package (`r6-package.log`, EXIT 0): `dist/Ramosus.app` signed Developer ID (RLGU65PCTU), symbols in `~/ramosus-symbols/8154.58.6`; `verify.sh --expect-developer-id` all PASS except Gatekeeper/staple (before notarizing). `shields_check.py dist/Ramosus.app` all passed (headless, signed official build).
- Real sites (dev build, headless, throwaway profiles, Shields on vs off, 6 sites): no crash, page text identical; CNN 218 → 122 requests (1734 → 1086 KB), Yahoo! JAPAN 68 → 50, Nikkei 1191 → 980 KB, Guardian 17 blocked (ophan analytics), YouTube 5, Wikipedia 2.
- Owner actions before it can go on: (1) `xcrun notarytool store-credentials ramosus-notary --apple-id <Apple ID> --team-id RLGU65PCTU` (asks for an app-specific password); (2) choose when the e2e stage runs (~1 h, Mac unlocked and untouched). Then:
  `cd /Volumes/Development/Projects/ramosus-159 && RAMOSUS_RELEASE_SETTINGS=/Volumes/Development/ramosus-verify/release159.json python3 mac/release/ship_release.py --from e2e > /Volumes/Development/ramosus-verify/r6-e2e.log 2>&1`
- Swipe (RAMOS-14) is in the notes but not yet tried in the real app.
- 17:12 owner re-registered the `ramosus-notary` profile ("Credentials saved to Keychain"); `ship_release.py --check` → preflight OK. Owner: "start now". `--from e2e` (`r6-e2e.log`, 17:12:37–18:42:32, EXIT 0): **e2e 32/32 PASS** on the signed `dist/Ramosus.app` 8154.58.6 (run dir `ramosus-e2e-20261221-171240`); notarytool **Accepted** (5b98b8a4-787d-44a5-a1c1-b3d73d0c19b5), stapled, `verify.sh --expect-developer-id` all PASS incl. Gatekeeper; publish: new item 8154.58.6 + deltas from 8154.58.5 (12.2 MB), 8154.58.4 and 8103.78.1/.2/.3, release 3's item dropped from the appcast (its users still get deltas); upload; verify: all 19 served sizes match, live appcast == local. **2026-12-21 18:42 JST: release 6 is live** (appcast offers 8154.58.6). zip `Ramosus-159.0.8154.58-r6.zip` 176,711,110 bytes sha256 3d24577b…a346383d; appcast sha256 16a1c0c1…2e41715f.

## Checkpoint 69 — 2026-12-23 (release 7 built and signed: component and extension updates; waits for the owner)

- Owner: chrome://components shows 17 components on "Checking"; "これを解消して欲しい。新しいversionの配布まで行って。"
- Cause: ungoogled-chromium's `block-requests.patch` puts `return;` at the top of `UpdateCheckerImpl::CheckForUpdates`, so the callback never runs. The same code updates Web Store extensions: **no released Ramosus ever updated them**. Its domain substitution also broke the update-manifest XML namespace (extensions with their own update URL).
- Fix: `after-linux/0027` (checks work; HTTPS only; no install id, install date, pings, result reports or management state; 9 components without a use here not registered; `component_updates.component_updates_enabled` off → no request), `0028` (namespace), `0029` + `mac/release/sign.sh` (`Ramosus Helper (CDM)`, the only helper signed with `disable-library-validation`: the first signed build listed Widevine as Updated but could not load it, since Google signs it). Settings › Privacy › Browser components switch. ac88d8e and the next commit.
- Evidence: `python3 mac/tests/components/components_check.py dist/Ramosus.app` on the signed 8154.58.7: all passed (8 components Updated with versions, Widevine writes a license request, uBlock Origin Lite installed from the store and its check finishes, recorded request has no identifiers, off sends nothing). Against 8154.58.6 the `request` part fails with all 17 stuck (reproduced). `shields_check.py dist/Ramosus.app` all passed; Python 384 OK.
- Not verified: an old extension version really being replaced; playback on a paid streaming site (some also demand a verified browser, which Ramosus is not); the new Settings switch on screen.
- `ship_release.py --check`: only `ramosus-notary` missing from the Keychain; the screen was locked at the time, which may be why.
- Next, when the owner says go (Mac unlocked, untouched ~1 h):
  `cd /Volumes/Development/Projects/ramosus-159 && RAMOSUS_RELEASE_SETTINGS=/Volumes/Development/ramosus-verify/release159.json python3 mac/release/ship_release.py --from e2e > /Volumes/Development/ramosus-verify/r7-e2e.log 2>&1`
- 21:37 owner: "今から始めて". `ramosus-notary` works once the Mac is unlocked (the locked Keychain was the cause; no re-registration). e2e (`r7-e2e.log`, 21:37:42–22:12:56, run dir `ramosus-e2e-20261223-213742`): **19/32, not a product result for the rest** — the screen locked at 22:08:25 (`CGSSessionScreenLockedTime`), and the 13 tests from 22:08:29 on (peek 3, persistence 2, privacy 4, spaces 4) all ended with "timed out waiting for: no window". All 19 before that PASS on the signed 8154.58.7. Nothing sent to Apple or published.
- To finish: unlocked Mac, then `python3 mac/tests/e2e/run.py -k test_peek -k test_persistence -k test_privacy -k test_spaces`; only on 13/13, `ship_release.py --from notarize`.
- iCloud Passwords (another release): commit 74f52e6 on `claude/icloud-passwords-native-host-6f766a`, not merged — Apple's helper is killed by its parent launch constraint until Ramosus has the passkey entitlement.
- 2026-12-24 11:11 owner: "解除した、始めて". The other 13 tests (`r7-e2e-rest.log`, 11:11–11:35): **13/13 PASS**, same signed app, so 32/32 over two runs. `--from notarize` (`r7-ship.log`, EXIT 0): **Accepted** (a38d16f4-8829-48c6-bf24-faa969ab91f6), stapled, `verify.sh` all PASS incl. Gatekeeper; publish (deltas from 8154.58.6 8.7 MB, .5 12.4 MB, .4 92 MB, 8103.78.2/.3 106 MB); upload; verify: all 20 served sizes match, live appcast == local. **2026-12-24 12:00 JST: release 7 is live** (appcast offers 8154.58.7). zip 176,743,848 bytes sha256 3b19ccd5…92263927; appcast sha256 5ef4b092…50463443.
- Not pushed: ac88d8e and later on `build/chromium-159`; main is still at ed3b5c1. Next: the owner's OK to push and fast-forward main; RAMOS-14, 15, 18, 19.
- 2026-12-24 owner: "push して main も". `build/chromium-159` pushed and main fast-forwarded to it (this commit last). No GitHub Release or repository setting changed; `claude/icloud-passwords-native-host-6f766a` stays local.

## Checkpoint 70 — 2026-12-24 (Netflix signs the owner out on reload: under investigation)

- Owner's console: many `ERR_BLOCKED_BY_CLIENT` for `netflix.com/log/`, `logs.netflix.com`, `cookies-data.onetrust.io` (telemetry; rules of these lists are in uBlock's and EasyPrivacy's lists), one service-worker `Failed to fetch`, a `/signup?serverState=` page. The installed and running app is 8103.78.3, which has neither Shields nor a working Widevine, so another blocker (probably an extension) did this.
- New `mac/tests/components/cookies_check.py` (synthetic HTTPS site, throwaway profile): all cookie kinds are sent again on reloads and lasting ones survive a restart, on 8103.78.3 and 8154.58.7. Real netflix.com without signing in, headless: `NetflixId`, `SecureNetflixId` unchanged over reloads on both, Shields on or off.
- So a general loss of cookies is ruled out; the signed-in case is not reproduced (needs the owner's sign-in). Reports of Netflix signing out on playback in Chromium browsers point at a refused Widevine licence (guess, not shown here).
- Owner: the blocks come from Ramosus itself, also in 8103.78.3. Checked: the installed 8103.78.3 is byte-for-byte release 3 (same CDHash, app and framework), has no Shields code or lists (Shields dates from 2026-12-21) and blocks nothing on netflix.com (/, /login twice, /signup; headless, signed out). 8154.58.7 with Shields on blocks exactly the URLs of the owner's console and nothing else: `{logs,www}.netflix.com/log/…` and `cookies-data.onetrust.io/cfw/cmp/v1/session`; Shields off: nothing fails. So the console came from a copy with Shields (8154.58.6/.7 or a dev build) or from an extension with the same lists; not known which. No sign-in, account or token URL is blocked while signed out; signed in is untested. No rule changed.
- Owner: it happens on 159.0.8154.58 (Shields on by default there; this Mac's /Applications copy is still 8103.78.3, so it is another copy or another Mac). New `mac/tests/shields/session_check.py`: a synthetic site named www.netflix.com (real rules and scriptlets apply) that renews its token on every page and signs out who returns with an old one, with a service worker relaying page loads and blocked telemetry from page and worker: six reloads stay signed in on 8154.58.7 with Shields on, off, and on 8103.78.3. Shields' request proxy therefore does not lose cookies. Left: Netflix itself ending the session (missing telemetry, or a refused Widevine licence); needs the owner's signed-in test with Shields off for netflix.com.
- Owner, with Shields off for netflix.com: the blocked-telemetry errors are gone and the profile chooser is reached, but choosing a profile fails: Netflix's own server answers `/nq/website/memberapi/release/profiles/switch` with HTTP 500, seven times. The request reaches Netflix, so nothing in the browser blocks it. Whether the reload sign-out stopped is not yet answered. No tokens or ids from the console are recorded here.
- Owner, after netflix.com/clearcookies, Shields off: sign-in and profile work; **starting a video** leads to Netflix's "Leaving So Soon?" sign-out page. Matches reports from other Chromium browsers. The signed 8154.58.7 has no Widevine host signature (no `.sig` files; `enable_cdm_host_verification` is for Chrome-branded builds and needs a certificate from Google's Widevine programme). Most likely cause: Netflix refuses a licence to an unverified browser (inferred; Netflix's response was not inspected). Not fixable in code, and not to be worked around by posing as another browser. The first report ("on every reload") was probably the same, a `/watch` page playing at load (guess). Owner decision: obtain a VMP signature or state the limit (NOT yet in Plane: localhost:8090 refused connections on 2026-12-24; add it, and comment on RAMOS-19). The r7 notes say Widevine is received but not that Netflix refuses to play.
- Compared with Zen (source at 601f117, 2026-12-24): before 1.28b a Zen user on a Mac reported the same Netflix sign-out on starting a film (zen-browser/desktop#16405). Zen 1.28b (2026-12-23) fixed DRM by signing its Widevine host binaries with castLabs EVS before Apple signing (zen-browser/desktop@da186406); terms not public. castLabs' EVS wiki: free only for its own Electron builds; other builds need a commercial audit (3PL). Its VMP Lab page reports the VMP status without a Netflix account (not run here). Another route, used by crabrowser/cra (MIT, Swift): open DRM sites in a WKWebView, where FairPlay needs no licence of the browser's; its docs list Disney+ and Prime Video as confirmed, Netflix only as covered. Not tried in Ramosus.
- iCloud Passwords in Zen: `firefox-browser-xml.patch` requests `com.apple.developer.web-browser.public-key-credential` with an embedded provisioning profile, the same thing Ramosus awaits from Apple (74f52e6). Their 1.21.15b breakage was a separate Firefox bug (fcntl on Apple silicon), not ours.

## Checkpoint 71 — 2026-12-25 (release 8, a security update: live)

- Owner: "安全更新を始める". Approved: the update, the build and the tests that need no screen. Not approved yet: the e2e run (~1 h), Apple, the upload, a push.
- Engine 159.0.8154.58 → **159.0.8154.112** (8f96dd1: `mac/vendor.json`, `mac/version.json` release 8, notes `r8.md`), in a new tree `/Volumes/Development/ramosus-verify/root159-112`; `root159` is untouched. ungoogled-chromium's newest tag is 159.0.8154.112-1 (checked 2026-12-25); chromiumdash lists 159.0.8154.112 and .113 as Stable for Mac on 2026-12-18, and 160.0.8195.45 since 2026-12-17, so one major behind still stands (R01).
- All patches applied unchanged; 0 of the product strings missing. One build fix: `mac/build.sh` creates `out/Default` before the gn bootstrap, which a release build in a fresh tree needs.
- Build (`r8-build.log`, 20:46–00:32, JOBS=12, 58,187 steps): EXIT 0. Package (`r8-package.log`): `dist/Ramosus.app` **8154.112.8**, signed with the Developer ID, 17 symbol files in `~/ramosus-symbols/8154.112.8`. Shields lists of 2026-12-24.
- Headless, on that signed app: `components_check.py`, `cookies_check.py`, `shields_check.py`, `session_check.py` all passed (`r8-{components,cookies,shields,session}.log`); chrome://version says 159.0.8154.112, revision 320e043c. `verify.sh --expect-developer-id`: all PASS except Gatekeeper and the stapled ticket, which need the notarization. Python 384 OK.
- C++ unit tests in the new tree (`out/Tests`, `r8-unit.log`): **20/20** programs pass, the Shields engine with the real lists.
- Not run: the e2e suite on this app, so nothing with a window has been seen on 8154.112.8; playback on a paid streaming site.
- Next, when the owner says go (Mac unlocked, untouched ~1 h; this command also notarizes, publishes and uploads):
  `cd /Volumes/Development/Projects/ramosus-159 && RAMOSUS_RELEASE_SETTINGS=/Volumes/Development/ramosus-verify/release159-112.json python3 mac/release/ship_release.py --from e2e > /Volumes/Development/ramosus-verify/r8-ship.log 2>&1`
- 2026-12-25 09:34 owner: "今から始めて". `ship_release.py --from e2e` (`r8-ship.log`, 09:34:40–10:25:55, EXIT 0): **e2e 32/32 PASS** on the signed 8154.112.8 (run dir `ramosus-e2e-20261225-093441`); notarytool **Accepted** (f724ca4c-a8a8-4ba1-a0e4-cd2438d6d6d5), stapled, `verify.sh --expect-developer-id` all PASS incl. Gatekeeper; publish (deltas from 8154.58.7 17.5 MB, .6 17.5 MB, .5 20.1 MB, .4 92.7 MB, 8103.78.3 106.5 MB); upload; verify: all 21 served sizes match, live appcast == local. **2026-12-25 10:25 JST: release 8 is live** (appcast offers 8154.112.8). zip 176,858,391 bytes sha256 8af92ba6…eaf0ddc7; appcast sha256 770b95af…e81d8bb.
- Not verified: an installed copy taking this update by itself; playback on a paid streaming site.
- 2026-12-25 owner: "push して main も". `build/chromium-159` pushed and main fast-forwarded to it (this commit last). No GitHub Release or repository setting changed. Next: the download page (`docs/public-page`, local: link, screenshots), which goes public only on the owner's word.
