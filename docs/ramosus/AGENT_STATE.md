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
