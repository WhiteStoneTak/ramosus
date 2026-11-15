# Ramosus — Autonomous Implementation Plan & Agent Runbook

**Mission:** Deliver and verify a feature-complete, visually polished, independently branded Ramosus macOS browser from the current Mori fork. Continue autonomously through research, code changes, compilation, integration tests, visual inspection, bug fixing, packaging, and release-readiness reporting. **Do not stop at a plan or at the first build success.**

**Owner's preferred workflow:** one ongoing engineering mission, not a sequence of permission-seeking micro-phases. Safe routine development actions may proceed without asking for intermediate approval. External/irreversible actions remain bounded by the policy below.

## 1. Startup contract

At the beginning of every session:
1. `pwd`, `git status --short --branch`, `git remote -v`, `git log -1`, `df -h .`, `uname -m`, `sw_vers`, `xcodebuild -version`.
2. Read `AGENTS.md`, `CLAUDE.md`, `BUILDING.md`, `docs/ARCHITECTURE.md`, `docs/SOURCE_LAYOUT.md`, `THIRD_PARTY_NOTICES.md`, and all `docs/ramosus/*.md`.
3. Inspect `ungoogled-chromium-mac` branch/submodule versions; recognize detached tag checkout as expected.
4. Confirm the canonical engine manifest in `windows/chromium.json`; compare verified upstream sources.
5. Capture initial state in `AGENT_STATE.md` and revise current plan based on evidence, not assumptions.
6. Start implementation immediately. Do not ask the owner to choose a framework, name, MVP, or milestone; those are already decided.

**Never use an unverified local branch or an apparent command output as evidence that a build runs.**

## 2. Autonomous decision policy

### Allowed without interruption

- Read/search repository, public documentation, release tags, compiler diagnostics and license files.
- Install missing **free, ordinary local development dependencies** when narrowly required and compatible, using Homebrew/pip/npm safely and recording versions; avoid broad unrelated upgrades.
- Download pinned open-source source archives and matching toolchains after checking integrity, disk and provenance.
- Edit first-party source, add tests, change build scripts, run compiler/test loops, create original SVG/icon files, take local UI screenshots of synthetic browsing sessions.
- Make local Git branches and granular commits; push only non-release development branches to **`WhiteStoneTak/ramosus`** if the session prompt explicitly grants that authorization and no secrets or generated Chromium trees are included.
- Reorganize first-party code and isolated build outputs as necessary; preserve backups and attribution.
- Recover from transient build or networking errors and try alternative technically sound approaches without seeking confirmation.
- Document all work; maintain traceable reproducibility notes.

### Not authorized / require owner or external authority

- Publishing GitHub Releases, issuing public download URLs as production-ready, merging to `main`, changing repository visibility/settings, changing the default system browser, enabling remote sync or AI accounts by default.
- Accessing/exporting personal browsing profiles, private passwords, browser cookies, Keychain, unredacted personal files, unrelated repositories, or any account unless independently authorized.
- Buying services, creating cloud infrastructure, spending money, uploading user private data, connecting real credentials, or enrolling personal Apple Developer account/certificates.
- Force push, deleting branches, destructive repo-history rewrite, overwriting/cleaning unrelated directories or existing apps, deleting original user profiles, changing security policies, disabling sandbox, bypassing macOS security protections.
- Circumventing proprietary Arc technical protection mechanisms, copying Arc IP/marks, using leaked code, or concealing licensing obligations.

If such a step is required, **complete every independently doable work item** first. Record the narrowly scoped owner action in `AGENT_STATE.md`; do not silently claim completion. A local functional app should not be held up solely by missing notarization credentials.

## 3. Execution engine: continuously iterate

Follow this loop until the applicable Definition of Done is supported by evidence:

```text
Inspect state and highest-value failing acceptance criterion
    -> Form evidence-based hypothesis
    -> Implement smallest durable fix
    -> Run targeted tests and compilation
    -> Observe actual application behavior/screenshots
    -> Regression test affected areas
    -> Commit useful green checkpoint
    -> Update docs/ramosus/AGENT_STATE.md and acceptance matrix
    -> Select next failed criterion
    -> Repeat, without requesting phase confirmation
```

Use no more than three identical attempts for a failure without changing hypothesis, inputs or diagnostics. Stop futile retries, categorize root cause, gather further evidence, and work on other non-blocked features. A blocking external dependency should not cause an unbounded busy loop.

Before a context reset or session interruption, persist an accurate resume point in `AGENT_STATE.md` with commands, hashes, progress, the exact next action, and blocked prerequisites. In a new session, continue from this file automatically. Do not claim autonomous continuation beyond the actual Claude Code session; if the process/session ends, a new invocation is necessary.

## 4. Workstreams and verifiable exit conditions

### WS0 — Bootstrap, audit, build preparation

- Confirm that local `build/macos-157` contains no uncommitted user changes.
- Capture git baseline, macOS/Xcode and tool versions, available RAM/disk, source pins and all license artifacts.
- Read existing test locations and architecture. Audit source ownership and incomplete features.
- Identify the macOS 156 wrapper/157 source mismatch; formulate a reproducible patch-based plan, not a one-off manual build.
- Add a tracked macOS wrapper/source manifest and preparation helper with safety checks.

**Exit:** repeatable vendor version alignment (mac wrapper + ungoogled core + Chromium source), tests for fail-fast mismatches and no repo pollution.

### WS1 — Compile and launch working macOS browser

- Prepare Chromium 157 sources, toolchains and patches for macOS arm64.
- Apply patch stack, run `--setup-only`, compile, sign a local development build if required, launch with isolated profile and minimal localhost fixture.
- Resolve actual compiler, SDK, linker, resource and runtime failures rather than hiding diagnostics.
- Confirm navigation, tab creation, window controls, network certificate handling and sandbox without unsupported switches.

**Exit:** a reproducible macOS Apple Silicon browser executable launches and passes P0 browser smoke checks. Log executable path and checksums.

### WS2 — Independent Ramosus brand and data isolation

- Replace user-facing Mori identity in macOS app/menus/settings/packaging and build scripts with Ramosus; retain Mori copyright/license notices and history.
- Create distinct original artwork, app icon, bundle ID and profile location without touching existing profiles.
- Update product docs and build instructions. Preserve cross-platform compatibility where reasonable; do not break untested platforms silently.

**Exit:** `Ramosus.app` launches alongside any Mori/Chromium installation with independent profile and assets; Finder/Dock/menus/About are correct, checks pass.

### WS3 — Core UX correctness

- Audit and fix sidebar, Spaces, favorite/persistent tabs, folders, commands, keyboard shortcuts, session restore, history and downloads.
- Implement missing P0 workflows; add tests for unload-vs-delete, parent/child folders, drag/drop, restore and duplicate entries.
- Verify macOS menu/focus and multiwindow interactions.

**Exit:** PRD F-01 through F-04 and relevant F-07 pass across a cold-start/restart cycle.

### WS4 — Arc transition and polish

- Confirm supported Arc export/import formats from Mori source and fixtures; implement read-only, previewable import; handle duplicates/malformed data and non-destructive failure.
- Improve Peek/split view if feasible, coherent spacing/layout, light/dark, resize, responsive sidebar and accessibility.
- Produce screenshot evidence and inspect it for clipping, spacing, contrast, hierarchy and interaction state. Refine the UI until known P1 issues are resolved or specifically documented.

**Exit:** PRD F-05/F-06/F-08/F-09 tested; screenshots and UX issues logged, with critical defects fixed.

### WS5 — Integration quality, packaging, documentation

- Run repository tests, macOS smoke/integration tests, import and persistence tests, packaging checks, license/security checks; fix all P0 failures and investigate P1 issues.
- Build a clean local `dist/Ramosus.app` with reproducible instructions. Test fresh-profile and upgrade paths without touching user data.
- Document exact build steps, tool versions, dependency hashes, known limitations, backup/rollback, troubleshooting.
- Create final release-readiness report and local artifact checksum. When Apple signing/notarization credentials are unavailable, mark this as an external step, not a fake pass.

**Exit:** local, verified macOS beta candidate meeting all stated non-external acceptance gates, or fully documented blockers with reproducible evidence.

### WS6 — Public release decision (owner-controlled)

- Independently check the current stable engine security fixes and vulnerabilities and evaluate whether the pinned engine is too old to ship.
- Prepare a tracked security-upgrade plan and, if feasible, port to a sufficiently patched engine, rerun regression tests.
- Verify license notices, legal branding, app identity, crash/privacy handling, distribution/signing/update workflow.
- Present a release-readiness checklist. **Never publish or label secure-for-everyday-use if the security baseline and distribution requirements remain unverified.**

**Exit:** release candidate **prepared for owner approval**, with evidence and explicit remaining external dependencies. No public release without owner authorization.

### 4a. Additions from the feature-gap audit (see `FEATURE_GAP_AUDIT.md`)

- **WS3a — Real Spaces** (largest gap; Mori's `UngroupSpaces()` removes them). Space store, per-tab `space_id` in the session,
  sidebar filtering, switcher UI, rename/delete with confirmation, command-bar actions, import mapping, tests. Exit: PRD F-02 journeys
  survive restart.
- **WS4a — Import v2:** preview step, Arc/Zen/Firefox spaces → Ramosus Spaces, duplicate handling, rollback/undo, macOS Arc path discovery
  (read-only, user-chosen file), malformed-input tests.
- **WS2a — Rebrand depth:** settings/profile file names, command labels ("Quit Mori"), About, bundle ID, profile dir.
- **WS7 — macOS E2E smoke/persistence harness** (isolated profile) since the existing e2e suite targets Linux.
- Privacy check: Assistant and Sync must be opt-in with no default network traffic.

## 5. Milestone sequence and checkpoints

Each checkpoint is an engineering *evidence gate*, **not** a pause for permission:

- M0: audited repository/toolchain; dependency alignment plan and manifest.
- M1: stable macOS arm64 build and isolated localhost navigation.
- M2: Ramosus app identity/profile isolation.
- M3: tabs, spaces, favorites, folders, shortcuts, restore all pass.
- M4: migration, Peek, polish, reduced-motion/light/dark/resize evidence.
- M5: regression suite green, package built, reproducibility and notices checked.
- M6: security/release readiness independently assessed; owner-only publish actions identified.

After an M-level passes, automatically continue to the next, with no 'shall I continue?' question. A failure results in more engineering work, not a status-only response.

## 6. Completion criteria

**Do not claim 'done' until:**

- Actual `Ramosus.app` or equivalent documented local artifact exists and launches on the target macOS arm64 host.
- All P0 user journeys from `ACCEPTANCE_MATRIX.md` pass with commands/screenshots/test evidence.
- All P1 user journeys required for the announced macOS beta scope pass or have explicitly deferred scope with justified limitations. Do not call an unsupported feature complete.
- The Mac app uses independent bundle identity and profile; Mori and Arc user data remains untouched.
- No security-critical test fails and no unsupported claims about the security patch baseline are made.
- Developer docs allow another developer to repeat the build from a clean worktree.
- `AGENT_STATE.md`, `ACCEPTANCE_MATRIX.md`, source/license notices and final report are current.
- Final response contains artifact paths, Git SHA(s), test matrix summary, screenshots, risks, security status, and remaining owner-only actions.

If the build succeeds but the UI is not yet polished, keep working. If a test fails, fix and rerun. If an external dependency is unavoidable, complete the rest and report precisely what blocks final status; never invent a passing result.

## 7. Failure and fallback guide

| Failure | First response | Next response |
| --- | --- | --- |
| Version mismatch 156/157 | Check repo manifest, wrapper tag and nested core pin; implement tracked patch | Build source only after alignment is demonstrated |
| Patch rejects | Capture `.rej` and affected source revision; port hunk deliberately | Regenerate tested patch; do not force or suppress rejects |
| Xcode/SDK error | Confirm SDK path and compiler version, source conditional | Localized compatibility fix, targeted build/test |
| Rust/Crubit issue | Inspect matching Chromium toolchain and Linux 157 port notes | Change toolchain/flags with evidence, rerun integration |
| OOM or resource pressure | Reduce job count; inspect system stats and free disk | Incremental build, avoid losing cache |
| UI crash/focus bug | Reproduce isolated, get stack trace/minimal fixture | Fix root cause; add regression test |
| Import parser issue | Use synthetic fixture and format constraints | Reject unsupported format clearly; don't read real Arc secrets |
| Security patch gap | Keep build dev-only; research patched baseline | Plan/version-port with recorded tests; block public release |
| Signing not available | Produce local ad-hoc developer package | Document exact certificate/notarization owner step |
| Rate limits/download failure | Verify source URL/hash and retry in bounded manner | Work on offline tests/docs, record blocker |

## 8. Repository and commit conventions

- Work locally on `build/macos-157`, optionally create focused feature branches; do not alter origin's `main` without approval.
- Commit messages: `build(mac): ...`, `fix(tabs): ...`, `feat(ui): ...`, `test(import): ...`, `docs: ...`.
- Prefer one topic per commit; tests with changes; document failures/limitations openly.
- A push to the owner fork's **development branch only** is preauthorized by the included kickoff prompt, subject to Claude Code's own permission system and a final diff/security check. Do not open an upstream PR or create a public Release automatically.
- `ungoogled-chromium-mac/`, generated Chromium sources, toolchains, credentials, test profile contents, and `dist/` remain ignored. Track the scripts/patches needed to reproduce them.
- Observe repository `AGENTS.md`: never `rm -rf`, use `trash` for approved cleanup; never accidentally delete project/user data.

## 9. Required work log template

Update `AGENT_STATE.md` after each milestone and before any context compaction:

```markdown
## Current status
- Last verified commit / branch:
- Host/toolchain / source pins:
- Milestone status (M0–M6):
- Changes since last checkpoint:
- Commands executed and results:
- Test artifacts and screenshots:
- Failing tests / exact logs:
- Known security, legal and license blockers:
- Next **specific** action:
- Owner actions required, if any:
```

A fresh Claude Code session must use this file to resume. Never rely on conversational memory alone.

## 10. Final reporting format

Report separately:
1. **Implemented** (verified feature list, actual files)
2. **Tested** (commands, pass/fail, screenshots/logs)
3. **Packaged** (local path, architecture, checksum, signing status)
4. **Security and privacy** (source version, sandbox, CVE status, unverified items)
5. **Licensing** (Mori/Chromium/ungoogled notices and brand assets)
6. **Not done / blocked** (with reproducible evidence and owner-only actions)
7. **Git state** (branch, commit hashes, whether pushed)

Avoid percentage-complete estimates unless the denominator and pass counts are explicitly defined.
