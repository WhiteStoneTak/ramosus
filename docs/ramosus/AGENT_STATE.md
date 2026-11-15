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
