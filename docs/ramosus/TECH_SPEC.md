# Ramosus — Architecture & Technical Design

**Companion documents:** `PRD.md`, `EXECUTION_PLAN.md`, `ACCEPTANCE_MATRIX.md`, `AGENT_STATE.md`  
**Read before modifying code:** repository-root `AGENTS.md`, `BUILDING.md`, `docs/ARCHITECTURE.md`, `docs/SOURCE_LAYOUT.md`, `THIRD_PARTY_NOTICES.md`.

## 0. Verified baseline (as of 2026-11-15)

The local machine and repository state below were reported by the owner. Re-run the checks at session start; do not assume the state has remained unchanged.

| Property | Baseline |
| --- | --- |
| Host | Apple Silicon arm64; macOS 27.3; Xcode 27.2; Mac mini M4 Pro 48 GB |
| Workspace | `/Volumes/Development/Projects/ramosus` |
| SSD | `/Volumes/Development`, approximately 1.8 TiB available at check time |
| Repo | `WhiteStoneTak/ramosus` (Mori fork), `origin` tracking `main` |
| Base commit | `7f6623292b753c585cd64dcddd47c7d6be02eb59` |
| Active local branch | `build/macos-157` (created; confirm actual state) |
| Local Git | clean after dependency checkout according to user log |
| macOS vendor checkout | `ungoogled-chromium-mac` at tag `156.0.8078.79-1.1`, commit `31f01756a43d55b2c4211e73ca329bfab4ebfcb2`, detached HEAD is normal for tag checkout |
| Vendor submodule | `ungoogled-chromium` commit `28a211ab4ab6b83d919966a4f58a6df23cf4fb29` (156 line) |
| Target engine | `windows/chromium.json`: Chromium `157.0.8103.38`, revision `a733b5afbb3ba618844ff8876b89ad1a774b2f18`; ungoogled release `157.0.8103.38-1`, revision `de09e0c70c6bc1ac83d4ecdfd0e82c7e250c9a3c` |
| Tooling | Python 3.12, Node 22.23.3, Ninja 1.13.2, esbuild 0.28.2, Xcode, Homebrew, `trash` installed |
| Validation | Mori's Chromium 157 port is reported as verified on Linux, **not yet on macOS**. No Ramosus macOS build was reported. |

### Critical mismatch

The retrieved `ungoogled-chromium-mac` wrapper and nested ungoogled core point at 156, while the Ramosus patch baseline strictly checks for 157. **Do not run `mac/fetch.sh` on this mismatch.** First plan and implement a repeatable, version-pinned macOS 157 wrapper adaptation. The wrapper's detached HEAD is not an error and need not be 'fixed' without purpose.

## 1. Architecture decision: stay with Chromium Views for v1

Use the current desktop architecture rather than replacing it wholesale with SwiftUI, Rust/CEF, WebKit, or Electron.

```text
Ramosus identity / macOS app package / profiles
      |
      v
linux/ramosus/             C++ Chromium Views + macOS Objective-C++ adapter
      |                 sidebar, tabs, command bar, folders, Peek, import, settings
      v
linux/patches/          reviewable hook patches to Chromium UI/browser code
      |
      v
Chromium + ungoogled    WebContents, profiles, tabs, permissions, renderer,
                        networking, extensions, downloads, storage, sandbox
      ^
      |
mac/*.sh                fetch, patch, generate, compile, brand, package, verify
```

`linux/ramosus/` is cross-platform despite the directory name. `ramosus_window_events_mac.mm` contains macOS-specific integration. The iOS project uses SwiftUI/WKWebView independently; do not conflate it with desktop runtime. The retired desktop SwiftUI bridge must not be resurrected solely for aesthetics.

### Ownership boundaries

- Chromium owns `WebContents`, navigation, browser services, permission prompts, sessions and security mechanisms. Reuse browser-native services rather than creating a second engine or credential vault.
- Ramosus/Mori first-party code owns sidebar, spaces, folders, view structure, commands, settings and optional assistant UI.
- Build/branding scripts own `.app` metadata, icon, bundle identifier, helper signing, entitlements and distribution outputs.
- Third-party sources/toolchains and generated build outputs live in ignored directories; they are not committed into the Ramosus repository.

## 2. macOS 157 bootstrap approach

### 2.1 Inspect before editing

Read and cross-check:
- `windows/chromium.json` (canonical baseline and revisions)
- `mac/fetch.sh`, `mac/build.sh`, `mac/package.sh`, `mac/brand-app.sh`, `mac/build-icon.sh`
- `linux/tools/check_chromium_version.py`
- `linux/portablelinux-157.patch` (porting reference, **not** necessarily applicable to macOS)
- `linux/patches/*.patch` and patch order
- vendor `ungoogled-chromium-mac/.gitmodules`, `revision.txt`, `flags.macos.gn`, `patches/`, `retrieve_and_unpack_resource.py`, `build.sh`
- upstream ungoogled core tag/revision/patch series for `157.0.8103.38-1`.

Inspect Git state and existing local changes first; never reset or overwrite user changes.

### 2.2 Source/version reproducibility

1. Establish a separate **local port branch/worktree** in the ignored wrapper checkout, or use a reproducible patch series on top of its verified 156 tag. Do not rely on an uncommitted manually edited dependency for reproducibility.
2. Pin the macOS wrapper base tag/SHA, ungoogled core revision, Chromium revision/source archive, patch stack and toolchain in a tracked manifest (e.g. `mac/chromium-macos.json`) derived from verified upstream data.
3. Implement scripted/idempotent preparation of vendor checkout and nested submodules, with clean prerequisites and digest/commit checks. Do not assume an official macOS 157 wrapper release exists. If a verified official compatible release becomes available, prefer it and document the change.
4. Check `chromium_version.txt` and unpacked `chrome/VERSION` against the agreed baseline before applying Mori patches.
5. Apply ungoogled patches and source modifications **in the correct documented order**. Maintain a clean/retryable source preparation workflow. Never silently overwrite already-applied patch changes or hide rejects.
6. Treat upstream Chromium release progression independently of Mori patch porting; avoid updating just a version string without porting/testing the real source.
7. Compare macOS-specific issues to the validated Linux 157 changes, considering Crubit/Rust, V8 metagen, Python, GN, SDK, C++ and packaging differences, but port only evidence-backed changes.
8. Compile on Apple Silicon with sandbox and safe defaults enabled. Use lower `JOBS` if memory pressure or thermal issues appear; log relevant compiler and linker errors, implement durable fixes, rerun.
9. Keep build artifacts in ignored local paths under the external SSD. Do not automatically delete older caches or installed apps to reclaim space.

### 2.3 `mac/fetch.sh` and `mac/build.sh` expectations

Existing `mac/fetch.sh` unpacks the Chromium source, prunes binaries, applies ungoogled core/wrapper patches, substitutes domains and downloads toolchains. Existing `mac/build.sh` performs a source version guard, links `linux/ramosus` into Chromium, applies numbered Mori patches, generates GN output and compiles `chrome` into `Chromium.app`. These scripts are a starting point, not proof of macOS 157 compatibility.

Prefer small, tested improvements to scripts and a dedicated tracked vendor-port patch file or preparation helper. Keep the source checkout rebuildable from a clean clone. Never disable `check_chromium_version.py` to bypass a mismatch.

### 2.4 Verification order

1. Manifest + repository/version checks.
2. Wrapper port and submodule alignment.
3. Source acquisition and integrity verification.
4. Apply upstream patches and Mori hook patches (explicit diagnostics).
5. `mac/build.sh --setup-only` / GN generation.
6. Incremental / full compile; confirm expected executable architecture and dependencies.
7. Isolated-profile local launch without networking to untrusted sites.
8. Test core UI/browser integration and persistence.
9. Ramosus branding and independent storage identity.
10. Local package, codesign verification, deterministic smoke-test protocol.

A successful `ninja` invocation with no launch test is not a finished browser.

## 3. UI architecture and implementation scope

### Preserve existing code where healthy

Target files (verify exact names/behavior in source before editing):

| Area | Probable code owner |
| --- | --- |
| Sidebar structure/layout | `linux/ramosus/ramosus_sidebar.*`, `ramosus_toolbar_layout.*` |
| Tab list/switching | `linux/ramosus/ramosus_tab_list.*`, Chromium `TabStripModel` observers |
| Command bar, keyboard routing | `ramosus_command_bar.*`, `ramosus_commands.*`, `ramosus_command_ids.*` |
| Folders, persistent membership | `ramosus_folders.*`, `ramosus_folder_tree.h`, `ramosus_folder_session.h` |
| Persistence/session | `ramosus_session.*`, native Chromium session/profile services |
| Themes and text | `ramosus_themes.*`, `ramosus_color_mixer.*`, `ramosus_typography.h`, `ramosus_settings.*` |
| Peek, focused/external links | `ramosus_peek.*`, `ramosus_little.*` |
| Import and library | `ramosus_import*`, `ramosus_library.*` |
| Native macOS interactions | `ramosus_window_events_mac.mm` |
| Packaging and branding | `mac/brand-app.sh`, `mac/package.sh`, `mac/build-icon.sh`, assets in `mac/assets/` |

Avoid a rewrite unless measured evidence demonstrates the current architecture cannot satisfy a P0 requirement. Refactor features behind isolated testable classes instead of introducing a parallel tab/session model.

### Original Ramosus design language (proposal; iterate with screenshots)

Visual values: calm, refined, crisp and distinctly Ramosus. **No copied Arc icons, code or graphical assets.** Typography should use platform-default fonts; icons should use permissioned first-party or appropriately licensed assets.

Tokens to start with, then validate against accessibility and screenshots:

- Layout rhythm: 4px base; major spacing 8/12/16/24px; corner radii 8/12/16px depending on component.
- Sidebar: compact but not cramped; resize within sensible limits; clarity of selected Space, selected tab, favorite and folder indentation; do not overuse color.
- Light palette suggestion: primary canvas `#F5F6F4`, sidebar `#E9EEE9`, text `#1E2724`, secondary `#63716C`, accent `#3F7767`.
- Dark palette suggestion: canvas `#151B1A`, sidebar `#202926`, text `#E9F1EB`, secondary `#A0B2A9`, accent `#7EB79F`.
- Respect system appearance, reduced motion, contrast and keyboard focus.
- Motion: short, purposeful transitions; no forced animation when reduced motion is enabled. Choose durations after profiling rather than hardcoding visually distracting motion.
- Brand motif: branching paths / ordered exploration (from “Ramosus”), as **original artwork**, not an imitation of Arc’s logo.

The palette is a design starting hypothesis, not a legal clearance or a mandatory one-to-one mimic of any existing browser.

### UX implementation details

- Centralize tab identity and persistent vs transient semantics.
- Avoid expensive full sidebar redraws on every navigation event; use targeted updates and profiling.
- Avoid mixing styling changes and Chromium patch-porting in the same commit.
- Maintain keyboard, mouse, trackpad, and VoiceOver behavior parity where practical.
- Do not use UI mocks as an excuse to skip building a working engine.

## 4. Data model and migration

Use Chromium's native profile/session stores and Mori's existing first-party models where safe. Do not invent a duplicate browser profile database without necessity.

### Migration rules

- Prefer documented user-exported data. Import with explicit user-initiated file access and a preview.
- For any on-disk source browser data, avoid accessing or modifying a live profile; require user-approved export/copy and read-only handling. Do not depend on Arc binaries or hidden APIs.
- Import must be idempotent or explicitly document duplicates. Prefer transaction-like staging/rollback for complex folder trees.
- Record source format/version and validated fields; unknown formats must produce actionable errors.
- Never write directly into Arc/Mori/Chrome application support directories.
- Never extract protected credentials or bypass Keychain/password prompts.
- Tests must use synthetic fixtures, not the owner's personal browser history, cookies or passwords.
- Rebrand profile migration carefully: a fresh Ramosus profile must not auto-read or overwrite the Mori profile.

## 5. Security and privacy design

### Hard requirements

- Keep Chromium sandbox, safe browsing/navigation security boundaries, network process isolation, site permission enforcement, certificate validation and update pathways intact. Avoid launch flags such as `--no-sandbox` even in test suites unless the specific test safely requires them and is explicitly isolated; never ship them.
- No secrets committed to Git. Scan app bundles, logs and commits for tokens, credential material, live histories and personally identifying data.
- Disable or clearly disclose any optional local assistant, sync or other network integration by default. Existing Mori sync includes Tailscale/crypto functionality; preserve its source but do not silently start a server or enroll devices.
- Verify current security advisories before any public distribution. The pinned Chromium `157.0.8103.38` is **a development baseline, not evidence of security currency**.
- Treat JavaScript/web content as untrusted. Browser-to-native bridges must use strict origin/permission scopes, avoid arbitrary process execution and validate data.
- Codesign/entitlement changes must be justified and tested. An ad-hoc signed app may launch locally but is not a notarized public release.
- No automatic analytics, tracking, phone-home behavior or remote cloud inference unless explicitly implemented as consent-based opt-in and disclosed.

### Release security gates

Document at minimum: exact source hashes, Chromium security patch baseline, known relevant CVEs/exposure, sandbox confirmation, permission behavior, available signing/notarization, bundled third-party notices, privacy disclosure, and update/rollback method. A failed or unverified item is an open blocker, not a green check.

## 6. Packaging and brand boundaries

Current `mac/package.sh` expects destination ending `Mori.app`; `mac/brand-app.sh` hardcodes `Mori` in Info.plist. Correct them for `Ramosus.app` with tests. Update bundle IDs, user-data directory, icon assets, menu strings, About metadata, documentation and package filenames. Preserve legal copyright/license attribution to Mori contributors and third parties; `Ramosus` is an independent brand.

Use original SVG artwork and regenerate PNG/ICNS/assets via documented scripts. Never reuse Arc trademarks or logos. Audit any use of Mori marks and branding before public release: MIT covers copyrighted code/assets where licensed, not necessarily third-party trademark rights. Establish app distribution names and domain only after clearance.

Provide separate developer and eventual release packaging modes:
- **Developer:** local, isolated, ad-hoc signed and explicitly unnotarized if required.
- **Release candidate:** hardened runtime, proper signing, notarization/stapling where available, updater/download provenance, checksums, notices and clear gate reports.

Do not use `/Applications` as a build destination. Do not change the system default browser without an explicit owner action.

## 7. Tests and observability

Prefer Chromium's native tests and the repository's existing test harnesses. Inspect first; do not assume all Windows/Linux tests can run on macOS. Use Playwright CLI where browser automation is needed as `AGENTS.md` requires, with temporary profiles, localhost/static fixtures and sandbox enabled.

Required suites:
- Version/manifest/patch idempotence checks.
- Smoke: launch, new tab, navigate localhost, command bar, back/forward, download, quit/restart.
- Persistence: spaces, folders, favorites, tab unload/delete, restore.
- Import: valid export, duplicate names, malformed fixture, repeated import, rollback.
- UI: screenshot evidence for light/dark, multiple sizes, selected/hover/focus/empty states; VoiceOver and reduced motion manual checklist if automated API is insufficient.
- Security: no `--no-sandbox`, no accidental network/data exfiltration, expected permissions, packaged codesign verification.
- Packaging: original brand strings check (distinguish legally required attribution), bundle ID/profile coexistence, checksums and binary architecture.

Record commands, results, environment, and screenshots/log references in `docs/ramosus/AGENT_STATE.md` and `docs/ramosus/ACCEPTANCE_MATRIX.md`.

## 8. Engineering quality rules

- Small coherent commits, one architectural concern per commit; include regression tests with fixes.
- Prefer build determinism over clever hacks; never bypass failing tests by marking them skipped without explanation.
- Keep patches and vendor porting scripts under version control; no permanent logic existing solely in ignored `ungoogled-chromium-mac/`.
- Preserve third-party attributions and existing cross-platform code, iOS and sync source unless a documented reason demands change.
- Maintain a recovery trail. If a preparation attempt fails, reset only **disposable generated** files in the dedicated build checkout after proving scope; `trash` instead of dangerous deletion. Never wipe user profiles.
- No blanket `git reset --hard`, `git clean -fdx`, `rm -rf`, global Homebrew upgrade, silent force pushes, or unbounded retry loops.

## 9. Known risk ledger

| Risk | Expected mitigation |
| --- | --- |
| 156 wrapper vs. 157 core | Version-pinned local port patch + reproducible bootstrap + check before `fetch.sh` |
| macOS 27.3/Xcode 27.2 compatibility | Capture actual compiler/toolchain failures; adjust only with evidence; test launch on host |
| Chromium build length/disk | Use external SSD, checked disk pressure, bounded job count, incremental builds, avoid re-download/recompile unnecessarily |
| Arc/Mori rights | Independent brand/artwork, legal notices, lawful data import, no Arc private source or binary reproduction |
| Browser security cadence | Verify advisories, isolate dev builds, block release on patch gap |
| Stale or fragile test infrastructure | Build local synthetic test fixtures; avoid dependencies on a third-party private runner or the user's browsing data |
| Agent context loss | Update `AGENT_STATE.md` every milestone; preserve command evidence and next actions |
| Owner lacks signing credentials | Build/test locally; document owner-only distribution steps; do not fake notarization |

## 10. Research references (verify live before use)

- Ramosus fork: https://github.com/WhiteStoneTak/ramosus
- Mori upstream: https://github.com/FujiwaraChoki/mori-browser
- macOS ungoogled packaging: https://github.com/ungoogled-software/ungoogled-chromium-macos
- Ungoogled Chromium: https://github.com/ungoogled-software/ungoogled-chromium
- Chromium build docs: https://chromium.googlesource.com/chromium/src/+/main/docs/mac_build_instructions.md

These URLs are research pointers, not proof of any release’s current security status.
