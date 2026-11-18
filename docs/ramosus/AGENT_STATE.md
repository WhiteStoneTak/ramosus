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
  Unit: `out/Tests/mori_spaces_tests`, `mori_import_tests` pass.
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
  disable-library-validation): `verify.sh` → 0 FAIL (all bundles `com.wovol.ramosus*`, runtime on). Unit tests on .78: `mori_spaces_tests`, `mori_import_tests` pass.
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
- New: `linux/mori/mori_welcome_shader.h` (SkSL), `mori_welcome_light.{h,cc}` (LightView, Tweened, films), `mori_welcome_mac.mm` (New York serif); `mori_onboarding.cc` rewritten (intro, five steps, appearance + theme ripples, Bring thread, card-to-window hand-over, compact window after intro, idle rest); `BUILD.gn` sources; `mac/tests/test_welcome_light_contract.py` (7 tests); `mac/tests/e2e/test_onboarding.py` updated to the new flow (not run).
- Results: source contracts 18/18 OK. Scripted AX journeys on isolated profiles (finish with Start fresh; Skip Intro → Skip; reduced-motion → Skip) PASS with correct `Ramosus Welcome.json` (v2). Frames in `docs/ramosus/evidence/welcome-light/`; local showcase video `dist/welcome-showcase/ramosus-welcome.mp4` (ignored by Git).
- Native E2E suite still paused at the owner's request; next step when resumed: `python3 mac/tests/e2e/run.py -k onboarding` against a fresh `mac/build.sh`.
- Not established: VoiceOver, keyboard-only walkthrough, small/multiple displays, lower-end GPU performance, Linux/Windows.
