# Ramosus — Feature-Gap Audit (Mori `7f66232` vs. PRD v1.0)

Method: static reading of `linux/ramosus/` (≈22k lines), `linux/tests/`, `BUILDING.md` and the PRD, 2026-11-15.
**Nothing here was run** — no 157 macOS binary exists yet, so every "present" below means "present in
source", not "verified working". Items marked **UNVERIFIED** need a runtime check once the build exists.

## Summary

| PRD item | Mori status (source) | Gap for Ramosus |
| --- | --- | --- |
| F-01 Browser core | Chromium core, multi-window, history/downloads via Chromium | UNVERIFIED on macOS 157; smoke tests only exist for the Linux harness |
| **F-02 Spaces** | **Not present.** Mori once kept spaces as tab groups and now removes them (see below) | **Largest gap: implement real Spaces** |
| F-02 Sidebar | `ramosus_sidebar.cc`, `ramosus_tab_list.cc`: vertical list, favorites (pinned tabs) with separator, nested folders | Polish/state indicators UNVERIFIED |
| F-03 Favorites/folders | Pinned tabs + nested folders (`ramosus_folders.*`, membership saved in Chromium session). Discard code exists (`ramosus_folders.cc:853`) | Unload-vs-delete semantics **UNVERIFIED**; no dedicated test seen |
| F-04 Command bar | `ramosus_command_bar.cc`, `ramosus_commands.cc`: ~33 named actions (New Tab/Folder/Window, Split View, Reopen Closed Tab, Import, …) | No "New Space"/"Switch Space" actions (the header comment mentions "new space" but no such command exists) |
| F-05 Peek | `ramosus_peek.cc`: Alt+click card, close / open as tab / open in split | Reduced-motion + promote/dismiss tests missing; UNVERIFIED |
| F-05 Split view | Chromium-native split tabs (`IDC_NEW_SPLIT_TAB`, `tab->IsSplit()`) wired to command bar | Reuse; needs runtime verification on macOS |
| F-06 Import | `ramosus_import.cc` + `ramosus_import_parser.h`: Arc `StorableSidebar.json`, Zen workspaces, Firefox windows; bookmarks/history via Chromium importer; unit test `tests/ramosus_import_test.cc` | Arc **spaces are flattened** into one tab list (`ramosus_import.cc:335`); **no preview**, no undo, no dedupe report; macOS Arc path discovery UNVERIFIED (comment says "Linux, home or Downloads") |
| F-07 Identity | Everything says Mori: bundle name, `brand-app.sh`, profile dir, command "Quit Mori", settings file names (`Mori Spaces.json`) | Full rebrand + new bundle ID + profile dir |
| F-08 Design quality | Mori look (glass, themes, boosts, Lucide icons) | Screenshot review at sizes/appearances not done |
| F-09 Accessibility | Not audited | VoiceOver/keyboard checklist needed |
| F-10 Security | Chromium sandbox presumably default; baseline is 157.0.8103.38 while ungoogled tags 157.0.8103.50-1 and .78-1 already exist | Baseline is already stale vs upstream; release blocker (see TECH_SPEC) |
| F-11 Packaging | `mac/package.sh` → `dist/Mori.app`, ad-hoc signing | Rename, reproducible 157 path (in progress, `mac/vendor.json`) |

Out of PRD scope but present in Mori (keep, don't expand): `ramosus_sync*` + `sync/` server (Tailscale),
Web Store (`ramosus_web_store`), Boosts. The Assistant and its Codex client were removed on 2026-11-18 at the owner's
request (`docs/ramosus/FILM_CHROME.md`). **Privacy audit item:** confirm Sync is off by default and makes no
network calls without opt-in (F-10: "no hidden remote AI" now holds by construction: there is no AI).

## Spaces — the key finding

Evidence:
- `linux/ramosus/ramosus_tab_list.cc:346` `SidebarBar::UngroupSpaces()`: on first launch of the profile it calls
  `model->RemoveFromGroup(...)` on every grouped tab, then `SetSpacesUngrouped()` (`ramosus_little.cc:500`, persisted as
  `spaces_ungrouped` in settings). Comment: "Tabs Mori kept in spaces (tab groups) join the one list of tabs."
- `ramosus_themes.cc:121` migrates the legacy `Mori Spaces.json` (per-space themes).
- `grep` finds no create/rename/switch/delete-space code, no space command, and no per-space sidebar filtering.

Conclusion: **current Mori has one flat tab list per window; Spaces were deliberately removed.** `UngroupSpaces()` would also
*destroy* any tab groups a Ramosus user relies on as spaces on first run, so it must not run in Ramosus.
Importing Arc currently merges all spaces together (`ImportedSpace` is parsed, then flattened) — the opposite of the PRD journey 5.

### Proposed Spaces design (to implement)

- A **Space** = `{id, name, icon/emoji, theme id, ordered favorites-per-space?}` stored in a profile JSON file
  (`Ramosus Spaces.json`, via `ramosus_json_file`), same pattern as folders/settings. Global favorites stay global (Arc "Favorites"),
  per-space *pinned* area is a stretch goal.
- Membership: each tab carries a `space_id` saved in the Chromium session the same way folder membership already is
  (`ramosus_folder_session.h`), so restart/crash restore works through the existing session path. Tabs without an id belong to the
  first space (safe migration for Mori profiles).
- View: sidebar lists only tabs/folders of the active space; other spaces' tabs remain loaded in the `TabStripModel`
  (stable tab semantics; avoids WebContents juggling). Needs care so Chromium's tab-strip commands (next/prev tab, Cmd+1…9,
  tab search) skip hidden tabs.
- UI: space switcher row at the sidebar bottom, rename/delete (with confirmation; tabs move to another space, never silently lost),
  Cmd+Ctrl+arrow / command-bar "Switch Space", "New Space".
- Import: map Arc spaces → Ramosus Spaces (names preserved), Zen workspaces → Spaces, Firefox windows → Spaces.
- Remove/neutralise `UngroupSpaces()` for the Ramosus profile.
- Tests: unit tests for the space store and import mapping (extend `tests/ramosus_import_test.cc`); runtime tests for create/switch/rename/
  delete/restart persistence.

Risk: moderate-high — sidebar/tab-strip filtering touches Chromium internals that moved between 156 and 157. Mitigation: first get the
157 macOS build running unmodified, then land Spaces behind the store + filter in small commits.

## Other behavioural differences to Arc worth recording (PRD gaps, not all P0)

1. Auto-archive: `ArchiveIdleTabs` closes idle tabs after 24 h by default (Arc-like) — good, but it must be visible in settings
   and must never touch favorites/folder tabs (code already skips them; add a test).
2. Folders hold tabs but the session keeps "immediate folder and all ancestors" per tab: **empty folders** (PRD F-03) may not
   survive restart — UNVERIFIED; check `ramosus_folder_session.h`.
3. Duplicate-import handling and rollback: none seen.
4. Tests: `linux/tests/e2e` (Playwright-driven, Linux/Wayland harness). No macOS E2E harness — a macOS smoke/persistence driver is needed.

## Execution-plan integration

Added workstreams (see `EXECUTION_PLAN.md` §4a): **WS3a Spaces**, **WS4a Import v2 (preview + space mapping + dedupe)**,
**WS2a de-Mori rebrand of settings/profile names**, **WS7 macOS E2E smoke harness**. Ordering: build path (WS0/WS1) first —
the Spaces work is developed against the 157 tree and compile-checked there, so it proceeds in parallel with long Chromium
compiles once the first build is running.

## Update after implementation (2026-11-15)

- **Spaces:** implemented (`ramosus_spaces*.{h,cc}`); `UngroupSpaces()` removed. Evidence: `test_spaces.*`, `ramosus_spaces_tests`.
- **Import:** Arc's own macOS path (`~/Library/Application Support/Arc/StorableSidebar.json`) was already read by Mori; now there is a preview
  dialog, per-Space import with folder hierarchy, merge-without-duplicates on re-import, and a test-only `--ramosus-import-arc-file`
  switch. Undo = delete the imported Spaces (Delete Space has undo). Zen/Firefox use the same path but were not e2e tested.
- **Empty folders:** corrected — they persist because a blank tab is kept inside them (linux/README.md); `test_folders` confirms.
- **Corrections to the table above:** search suggestions defaulted to ON in Mori (changed); Peek/split-view runtime-verified (`test_peek`).
