# Ramosus — Acceptance Matrix (living test ledger)

**Initial status 2026-11-15:** no Ramosus macOS compile or launch yet verified. `NOT RUN` below is intentional. Replace it only with observable evidence. Never mark `PASS` from code inspection alone when runtime behavior must be tested.

## Status vocabulary

- `NOT RUN` — untested / no artifact yet
- `PASS` — actual observable test evidence with command or screenshot and environment
- `FAIL` — reproduced broken requirement, include log and issue
- `BLOCKED` — precise external or technical dependency prevents test
- `N/A` — justified out of scope (owner-approved or PRD-explicit)

## P0 — required for functional macOS alpha

| ID | Requirement | Test evidence required | Status |
| --- | --- | --- | --- |
| A00 | Source, wrapper, core and Chromium 157 version pins match | File hash and version guard output | PASS — `check_chromium_version.py` printed `Chromium baseline verified: 157.0.8103.38` (core `de09e0c`, source `chrome/VERSION` 157.0.8103.38; 2026-11-15). Wrapper is 156 + hand-ported delta (see AGENT_STATE) |
| A01 | Clean, repeatable macOS arm64 build | Command log; compiler exit 0; path and hashes | PARTIAL — full build of the tree compiles and links (`ninja chrome` exit 0). A **fresh tree** produced by `mac/fetch.sh` + `mac/build.sh --setup-only` reaches `gn gen` (36,322 targets); the generated `mac/patches/ramosus-0001-*.patch` reproduces the working source exactly (rsync content diff empty). A second full compile from that fresh tree has **not** been run ; **2026-11-15: fresh tree, Chromium 157.0.8103.78, `mac/fetch.sh && mac/build.sh` → 57,826/57,826 steps, 0 FAILED, linked** (log `/Volumes/Development/ramosus-verify/build78.log`). Unit tests `ramosus_spaces_tests`, `ramosus_import_tests` pass on that tree |
| A02 | Isolated-profile launch and sandbox intact | App process and flags; page load screenshot | PASS (dev build) — launched with `--user-data-dir=<scratch>`; CDP `/json/version` = `Chrome/157.0.8103.38`; our helper processes (gpu, 4 renderer, 2 utility, network/service sandbox types) carry no `--no-sandbox`/`--disable-gpu-sandbox`; localhost page rendered, `docs/ramosus/evidence/m1-smoke-localhost.png`. Sandbox *effectiveness* not separately tested. Binary arm64 Mach-O; framework sha256 `b7c84b26…1e7` |
| A03 | Navigate, address bar/search, back/forward/reload | Playwright CLI or documented local host walkthrough | PASS (scoped) — `mac/tests/e2e/run.py` (real app, isolated profile, localhost fixtures) `test_core.test_navigation_back_forward_reload`: navigate, Back/Forward via toolbar buttons (AX), Reload via Cmd+R. Not tested: web search (would reach a search engine), Cmd+[ / Cmd+] on this JIS keyboard (layout-dependent keys) |
| A04 | New/switch/close/reopen tab and new window | UI automation and state assertions | PASS — `test_core.test_open_close_reopen_tab` (3 tabs, Cmd+W, Cmd+Shift+T), `test_new_window` (command bar → 2 windows) |
| A05 | Spaces create/rename/switch and survive relaunch | Test with test profile and before/after states | PASS — `test_spaces.*` (4 tests): create via command bar + dialog, switch by chip and Cmd+Opt+Left/Right (wraps), rename, delete with confirm (Escape cancels), undo delete, tabs/selection saved, restart keeps Spaces and active one, corrupt `Ramosus Spaces.json` repaired; 7 unit tests in `ramosus_spaces_tests`. Limitation: two windows on one profile share the Space store (last switch wins) |
| A06 | Pinned/favorite unload vs explicit remove | Focused regression test and restart | PASS — `test_persistence.test_favorite_unload_is_not_delete`: Cmd+W on a favorite keeps its row (selection moves), it survives restart, unfavorite + Cmd+W removes it |
| A07 | Folders and tab drag/drop, persistence | Folder tree/duplicate/empty-node fixture + UI | PARTIAL — `test_folders.*`: create/name, empty folder persists (via blank tab), duplicate names allowed, survives restart and a Space round trip. **Drag/drop and nested folders not runtime-tested** |
| A08 | Command bar, tab switcher and keyboard navigation | Keyboard-only test recording | NOT RUN |
| A09 | Session restore / controlled failure recovery | Test-only profile, restart/crash data check | PASS — `test_recovers_open_tabs_after_a_crash` (SIGKILL after 8 s, relaunch, 3 tabs back); normal-quit restore covered by the Spaces/folder/favorite restart tests |
| A10 | History/bookmarks/downloads and site permissions | Local fixture, sandboxed download and permission test | PARTIAL — `test_privacy.*`: download to a run-local folder, location prompt shown and "Never allow" delivers `denied` (nothing granted unasked), cross-origin cookie isolation, **no remote connections at idle or while typing in the command bar** (lsof). History and bookmarks UIs not runtime-tested |
| A11 | Import synthetic Arc-compatible export safely | Preview, parse, import, duplicate and invalid fixtures | NOT RUN |
| A12 | Independent Ramosus bundle/profile identity | Info.plist, Dock/About screenshot, coexistence test | PARTIAL — Info.plist: name/display name/executable `Ramosus`, id `com.wovol.ramosus`; helpers named `Ramosus Helper*`; default profile dir `~/Library/Application Support/Ramosus` (observed, then removed); window title "… - Ramosus"; original icon built. A Mori/Chromium app on this Mac was not touched. **Dock/Finder/About screenshots and coexistence with a running Mori not done**; the new-tab page still draws Mori's tree mark ; **update: bundle id is now `com.wovol.ramosus`** (helpers `com.wovol.ramosus.helper*`, framework `.framework`); `mac/release/verify.sh` 0 FAIL on `dist/Ramosus.app`; e2e `test_bundle_identity` PASS on the .78 build. Dock/Finder/About screenshots and coexistence with Mori still not done |
| A13 | Local package `Ramosus.app` with codesign checks | Output path, codesign verify, checksum, binary arch | PARTIAL — `dist/Ramosus.app` (560 MB) built by `mac/package.sh`: `codesign --verify --deep --strict` OK, arm64, ad-hoc signed (not notarized). Final candidate checksum to be recorded after the last build ; **update: `dist/Ramosus.app` rebuilt from the .78 tree**, arm64, ad-hoc + Hardened Runtime (test mode), all bundles verified. Local artifacts `dist/local/Ramosus-0.1.0-dev.78-arm64.{dmg,zip}` sha256 `3ef7a397…09cd` / `8c561d49…ef44` (ad-hoc, **not notarized, not distributable**) |
| A16 | Developer ID signing + Hardened Runtime + notarization pipeline | `mac/release/*.sh`, verify output | PARTIAL — scripts written and exercised with ad-hoc+runtime signing on a scratch copy (all nested bundles pass `codesign --verify --deep --strict`); Developer ID identity now installed: `dist/signed/Ramosus.app` signed (runtime + timestamp, `verify.sh --expect-developer-id` signature/authority/timestamp PASS; Gatekeeper rejects as unnotarized, as expected). **BLOCKED (owner): notarytool profile absent and no submission approved; nothing notarized/stapled.** Signed-build E2E **24/24 PASS** (Checkpoint 7). Notary profile `ramosus-notary` present, dry run OK; first submission was Invalid (loose helper executables unsigned) — fixed in sign.sh/verify.sh (Checkpoint 8); **resubmission awaits owner approval** |
| A14 | License notices preserved | LICENSE + notices + package audit | NOT RUN |
| A15 | No test data/user data leakage | Source/logs/bundle scan and test-only profiles | NOT RUN |

## P1 — required for quality-focused beta candidate

| ID | Requirement | Test evidence required | Status |
| --- | --- | --- | --- |
| B01 | Peek open/dismiss/promote | UI tests and screenshots | NOT RUN |
| B02 | Split view or explicitly documented deferral | Working UI test OR reasoned scope statement | NOT RUN |
| B03 | Appearance: light/dark, selected/focus/hover states | Screenshots and visual review checklist | NOT RUN |
| B04 | Resizing and multiple window sizes | Screenshot series, no clipping | NOT RUN |
| B05 | macOS keyboard and focus parity | Keyboard-only walkthrough and conflicts audit | NOT RUN |
| B06 | VoiceOver labels, contrast and reduced motion | Accessibility checklist with manual gaps recorded | NOT RUN |
| B07 | UI responsiveness no material regression | Instrumented measurements and baseline comparison | NOT RUN |
| B08 | Error states and import failures understandable | Malformed input and permission-denied screenshots | NOT RUN |
| B09 | Coexistence with other browsers; rollback | Fresh test profiles and documented instructions | NOT RUN |
| B10 | Clean checkout build docs are repeatable | Independent rerun / script idempotence test | NOT RUN |
| B11 | First-run welcome: intro, appearance/theme, three ideas, import choice, hand-over | Real app walkthroughs + recordings, isolated profile | PARTIAL — 2026-11-18 scripted AX journeys (finish/Start fresh, Skip Intro→Skip, reduced motion→Skip) PASS with v2 completion records; frames `docs/ramosus/evidence/welcome-light/`; source contracts 18/18. E2E suite paused (owner); VoiceOver/keyboard-only not run |
| B12 | Browser chrome (film): sidebar, glass, Copy link, resize edge, no AI | Real app runs + window-only captures, isolated profiles | PARTIAL — 2026-11-18 AX-driven runs PASS (favorites, folder, Spaces, menus, Copy link, AX resize clamp, command bar, Day/Night, reduced motion); evidence `docs/ramosus/evidence/film-chrome/`; contracts 33/33. Real mouse drag, VoiceOver, keyboard-only not run |
| B13 | Beyond Arc: Space icons/lights + Edit Space, Library in the sidebar, Clear/Undo/Archive, Settings, tab drag and drop (lights, no tear-off in the window, split by drag) | Real app runs + window-only captures, isolated profiles; UI DevTools in-process drags | PARTIAL — 2026-11-18 runs PASS (see docs/ramosus/BEYOND_ARC.md Verification); evidence `docs/ramosus/evidence/beyond-arc/`; contracts 16/16 (all suites 49/49); `ramosus_spaces_tests` PASS. Real mouse, tear-off out of the window, Copy as… end to end, VoiceOver not run |

## P2 — Next-gen (Activities, Scenes, Continuity)

Design and requirement IDs: [`NEXT_GEN_SPEC.md`](NEXT_GEN_SPEC.md) (§17.5 lists the evidence each row needs). Implementation started 2026-12-11 (spec v1.0). Every feature sits behind `kRamosusWorkspace` / `kRamosusMoveToFront` (both default OFF) until its row passes. Scripted real-app checks: `mac/tests/workspace/check_phase1.py` (isolated profile, AX on the test PID + DevTools, DB read back; run with `--no-proxy-server` because this Mac's proxy auto-detection stalls page loads for >20 s). The native E2E suite remains paused by the owner.

| ID | Requirement | Test evidence required | Status |
| --- | --- | --- | --- |
| C01 | Workspace store (`Ramosus Workspace.db`), durable page IDs across restart/crash, no store in incognito/guest, privacy contracts, baseline performance | Unit + store + contract tests; journeys J1, J2, J11; baseline vs. flag-on measurements | PASS (guest profile: source contract only) — unit + store tests PASS; contract test 14/14; real app 2026-12-11: every tab bound to a durable page, same IDs after quit/relaunch and after SIGKILL + relaunch (`mac/tests/workspace/check_crash.py`: `integrity_check` ok, no duplicates); incognito-only launch creates no store; baseline (`perf_baseline.py`, 10 tabs × 3 runs): launch→loaded 0.51 s off / 0.49 s on, browser RSS 257 / 257 MB |
| C02 | Own Archive (not capped at 25) and history deletion propagation | J3, J12 | PARTIAL — closed tabs and Clear go to the store's Archive with navigation (real app, 2026-12-11; Clear of 4–5 tabs = one op + one checkpoint). Library Archive reads the store (compiled, not yet exercised by AX). History-deletion propagation coded, not run |
| C03 | Later (Save for Later ⌘⇧S, Library section, Undo) | J5 + window-only captures | PARTIAL — “Save for Later” from the tab context menu → page in Later with navigation; sidebar “Later · N” row (real app + capture `evidence/next-gen/p1-activity_open.jpg`). Also in app menu and command bar (not run). ⌘⇧S (patch 0009), Library Later list by AX and Undo not yet run |
| C04 | Move-to-Front in Today and loose Activity pages (stable head, never under the pointer) | J4, budget NG-PRF-03, H1 result | PARTIAL — real app 2026-12-11 (`check_phase2_more.py`, AX row positions): with Today t0–t5, using t4 (position 5) for >1 s moves it to the top; using a tab inside the first three changes nothing (`evidence/next-gen/c04-mtf-run.txt`). Not checked: pointer-over-sidebar deferral, Loose sections, budget NG-PRF-03, H1 |
| C05 | Spaces migrated to the store (back/forward history kept), per-window Space, dual-write rollback | Migration unit tests, J7, J8, old-build rollback check | PARTIAL — built, not driven: with the workspace on, a Space switch saves each tab's navigation list (no page state/POST) and restores it (back/forward kept), from a prefetched cache; saved tabs in `Ramosus Spaces.json` carry their page id (older builds ignore it, so the JSON stays the rollback). Not done: Space records moved into the store as source of truth, per-window Space (D-17), Move Here — 2026-12-12: per-window Space (D-17) built behind `RamosusWorkspaceSpaces` (window choice unit-tested in `ramosus_spaces_tests`; Move Here, save on close, contract tests); not run in the real app (owner using the Mac) Real app (owner-run `check_phase2_more.py` 2026-12-12 15:03, 9/9, no FATAL): a tab's back/forward history (t1 → hist1 → hist2) survives New Space and back to Home. Per-window Space real app (owner-run `check_phase3_5.py` 2026-12-12 16:11, 13/13 steps): a second window gets its own Space (“Space 2”); asking it for Home offers Move Here, which moves Home (its page) into that window — `evidence/next-gen/c05-second-window.jpg`. That run then crashed on quit (two windows: WindowTracker::SyncSpaces after its window closed, SEGV 0xefef…; same in two earlier runs); fixed (tracker shut down before DeleteSoon); rerun 16:30: 13/13 again and a clean quit (no FATAL/signal in the log, no new crash report). |
| C06 | Activities v1 core: create, kept/loose, ⌘W, pause, resume (split restored), done, delete | J6, budgets NG-PRF-04/05 | PARTIAL — real app 2026-12-11: New Activity (New… menu), a link from an Activity page lands Loose in it, Pause (navigations saved, was_live kept, checkpoint, tabs closed, Resume shelf row), Resume restores both tabs, survives relaunch. Split restore, Done, Delete, Kept ⌘W, budgets not yet run Real app (owner-run `check_phase2_more.py` 2026-12-12 15:03, 9/9, no FATAL): Move to Activity makes the page Kept; closing a Kept tab (not ⌘W) keeps it in the Activity; Mark as Done sets status 1 and leaves no Resume row; Delete + Undo restores the Activity. |
| C07 | Activity rows, single tab-order normaliser, drag and drop targets, accessibility | Captures (light/dark, 3 widths), UI DevTools drags, VoiceOver/keyboard check | PARTIAL — header (icon, name, live · saved, light line); rows ordered Folders → Activities → Clear → Today → Later by the one normaliser; AX names on header, shelf and Later (dark capture, one width). Drag targets, light mode, widths, VoiceOver not done |
| C08 | Scenes and Gecko Docking (Peek ↔ split without reload), keyboard docking, reduced motion | J9, J13, H3 | PARTIAL — real app 2026-12-11 (`mac/tests/workspace/check_phase2_docking.py`): Peek → Dock Left / Dock Right and split pane → Float into Peek keep the same page (`window.__probe` unchanged = no reload); docked page joins the Activity; Scene recorded on split change; Pause → Resume restores the split (Left/Right view). Captures `evidence/next-gen/p2-*.jpg`. Drag-to-edge grip and Ctrl+Cmd+arrows (patch 0010) built but not driven (no real mouse/keys on the owner's Mac); reduced motion and H3 not run |
| C09 | Rewind (checkpoints, timeline, Open as New Activity, Restore Here) | J10, retention unit tests | PARTIAL — retention/diff unit tests PASS (`ramosus_workspace_tests`); real app 2026-12-11 (`check_phase2_rewind.py`): Clear → Library › Rewind lists “Closed 4 tabs” with the NG-RWD-04 promise, preview “Gone since (4)”, Bring Back Gone Pages returns all four to Today as tabs; Open as New Activity created “Home (date, time)” (one run). Restore Here and Keep not yet driven. Captures `evidence/next-gen/p2-rewind_*.jpg` |
| C10 | Focus mode and Peripheral Signals | Captures | PARTIAL — Focus on This Activity (rows fold, summary row, ends when a tab outside is chosen) and an audio dot on the Activity header compile; not driven yet (AX runs blocked while the test window opens on another macOS Space). Download signal built 2026-12-12 (finished download in an unselected tab → dot on its Activity header until the tab is selected; Today rows and the 600 ms glow not done), not run in the real app Real app (owner-run `check_phase2_more.py` 2026-12-12 15:03, 9/9, no FATAL): Focus on This Activity shows only its rows plus the summary row “End Focus, Pinned 0 · Today 5”; choosing a tab outside ends it — `evidence/next-gen/c10-focus.jpg`. Peripheral signals still not driven. |
| C11 | Paths (Explore another path, Keep in Main, Close Path) | Journey + H4 | PARTIAL — S15 built 2026-12-12: Path ops (create/switch/close, Main protected, 8 open max, close archives with Undo) unit-tested with Undo round trips; Explore Another Path, Paths submenu, Keep in Main, Close This Path in the menus; contract tests (D-05 wording, save-before-close). Not run in the real app (owner using the Mac); Compare Paths built 2026-12-12 (not recorded as a Scene); ⌘⇧E not done; H4 not run Real app (owner-run `check_phase3_5.py` 2026-12-12 16:11, 13/13 steps): Explore Another Path (Main keeps its pages), Compare With › Main shows both side by side — `evidence/next-gen/c11-compare.jpg`, switch to Main reopens its pages, Close This Path archives it and the toast's Undo brings it back with its tabs. Found on the way and fixed: pause followed by resume archived the paused pages (tabs of live pages close late) and left the resumed path with no tabs (ac82197, 3d817e6). |
| C12 | Evidence and Trails (experimental) | Journey + Markdown export check | PARTIAL — Evidence (S16, 2026-12-12): capture on selected text, link back to the passage, “Evidence · N” with Open/Conditions/Note/Remove, Copy All as Markdown; Trail (experiment `RamosusTrails`): edges reinforced within 10 min and halving every 7 days, “from here” in the empty command bar, weekly fade, history deletion followed; D-06 learning setting (On by default), excluded sites, Forget. Unit tests (evidence, trails), store tests, contract tests, build PASS. Not run in the real app; comparison table and ⌘⌥E not built; Keep in Main carries Evidence, Evidence into a new Activity, Trail reopens Later pages (2026-12-12) Real app (owner-run `check_phase3_5.py` 2026-12-12 16:11, 13/13 steps): Keep as Evidence from the page's context menu on selected text stores the quote on the current path; Evidence › Open reopens `…#:~:text=source`; two pages used in turn leave a trail edge. Found and fixed: every Mori page-menu item crashed on Chromium's menu metrics (patch 0018, b0237b9). |
| C13 | Workspace Sync (Mori Sync collections), Share a Scene, Recipes | Two isolated browsers + local sync server; sanitiser unit tests | PARTIAL — Workspace Sync built 2026-12-12 (S17, NG-SYN-01–08, flag `RamosusWorkspaceSync`, Settings toggles off by default): projection/merge/first-sync Space adoption unit-tested (`ramosus_workspace_sync_tests`: round trip A→B, live tabs untouched, open Activity deleted, order); contract tests; build PASS. Two-browser round trip with a local server not run (owner using the Mac). Share a Scene and Recipe built 2026-12-12 (S18): every sanitising rule and the untrusted-file reader unit-tested (`ramosus_share_tests`), recipe store test, contract tests (links cleaned, name/note left out, preview before anything loads, inert HTML); not run in the real app; per-URL preview dialog not built; parameter warning, clipboard import (always offered: async clipboard), recipe export/rename/remove and sync-delete Restore built 2026-12-12 Recipes real app (owner-run `check_phase3_5.py` 2026-12-12 16:11, 13/13 steps): Save as Recipe, then New… › From Recipe › New Activity makes a second Activity. Share a Scene (clipboard) and Workspace Sync not driven. |
| C14 | Ready ranking and Reflex suggestions; LLM layers only after owner approval | H5–H7; recorded owner approval for Layer 3–4 | PARTIAL — Layer 2 built 2026-12-12 (S19, flag `RamosusReflex`): Ready score + H5 replay (adopted only with ≥20 resumes and +10 points), event log of pauses/resumes (no URLs, learning on, 90 days, forgettable), Reflex R4 as a suggest-only chip; R1–R3 are AU-08/04/01. Unit tests (`ramosus_ready_tests`), store test, contract tests, build PASS. H5/H6 not measured on real use; Layer 3–4 not built (needs owner approval, D-16) |
| C15 | Base quality: ad/tracker blocking spike, What's New, Resting display, Tor stance in Help | Spike report and decision, real-app checks | NOT RUN |
| C16 | Automatic rules (NEXT_GEN_SPEC 6.8: group, name, pause, resume, Later, Keep, Focus, side by side, resting) | Decision unit tests, contract tests (6.8.6), real-app record per rule that it fires from normal use alone and that the toast's Undo restores it | PARTIAL — stages 1–2 built (S14a, S14b) with the owner's API research applied. `ramosus_auto_rules_tests` PASS (names, idle, revisit match, resting, grouping + dissolve applied to a real model, Keep days, Focus), `ramosus_workspace_store_tests` PASS incl. schema v1→v2 migration, Python tests PASS (75). Real app 2026-12-12 (`check_auto_stage1.py`, 11/11): AU-02 no dialog + named from page; AU-04 resume without duplicate, selection kept, Undo restores; AU-01 three Cmd-clicked links + opener grouped Loose as “Reading list”, Undo dissolves back to Today — `evidence/next-gen/c16-stage2-run.txt`, `s14b-au01-grouped.jpg`, `s14a-au04-resumed.jpg`. Not driven: AU-03, AU-05, AU-06, AU-07, AU-09 (need hours/days), window-close pause, “Why Is This Here?”. Stage 3 built 2026-12-12 (AU-08 side by side, suggestion chip, Ask First mode for AU-01/04/08, promotion after 3 accepts / demotion after 2 Undos, stats in the DB meta table): `ramosus_auto_rules_tests` PASS (alternation, promotion/demotion, snoozes, stats JSON), Python tests PASS (78), `mac/build.sh` PASS. Stage 3 real app 2026-12-12 14:56 (owner-run `check_auto_stage3.py`, 10/10, no FATAL in the instance log): chip shown and accepted splits the pair, three times; promoted to Automatic in Settings; the next pair splits on its own; the toast's Undo unsplits — `evidence/next-gen/s15-au08-split.jpg`, `s15-au08-auto.jpg`. Found and fixed on the way: split picked tabs by page id (background copies), automatic split crashed on TabStripModel's reentrancy CHECK (5781309, 6277961) |

## Release gates — public use (do not infer from beta passes)

| ID | Requirement | Test evidence required | Status |
| --- | --- | --- | --- |
| R01 | Current security-patched Chromium/ungoogled baseline | Dated vendor security references + version/provenance review | NOT RUN |
| R02 | Sandbox, permissions, certificate handling verified | Security tests and threat-review checklist | NOT RUN |
| R03 | Third-party redistribution notices audit | LICENSE/THIRD_PARTY_NOTICES/package content | NOT RUN |
| R04 | Signing / notarization / Gatekeeper or documented distribution decision | codesign/notarytool result or explicit blocker | NOT RUN |
| R05 | Upgrade and browser data migration rollback | Install/update/restart test with synthetic data | NOT RUN |
| R06 | Update channel and rollback strategy | Design and verified release procedure | NOT RUN |
| R07 | Privacy disclosure / optional network services | Config/network review and documented user choice | NOT RUN |
| R08 | Public release authorized by owner | Recorded explicit approval | BLOCKED (owner-only) |

## Test record log

Append entries in this exact form for every substantial suite:

```text
UTC timestamp:
Branch/commit:
macOS / Xcode / architecture:
Chromium/ungoogled versions:
Test ID(s):
Command or interaction:
Result: PASS | FAIL | BLOCKED
Evidence path (logs/screenshots/checksums):
Failures/limitations:
Fix commit (if relevant):
```

Do not store personal profile exports or secrets here. Prefer compact redacted logs; keep huge machine-generated logs out of Git.

```text
UTC timestamp: 2026-11-18T07:05Z
Branch/commit: feat/material-welcome (local commit on top of 2506a5e, not pushed)
macOS / Xcode / architecture: macOS 27.3 (Darwin 27.3.0) / MacOSX27.2 SDK / arm64
Chromium/ungoogled versions: 157.0.8103.78 (verification tree root78)
Test ID(s): B11 (welcome light)
Command or interaction: mac/build.sh; isolated --user-data-dir, --use-mock-keychain, synthetic --ramosus-import-arc-file; AXPress-only drivers; ScreenCaptureKit limited to the test process's windows
Result: PASS (scoped: finish, skip, reduced-motion skip)
Evidence path (logs/screenshots/checksums): docs/ramosus/evidence/welcome-light/*.jpg; docs/ramosus/WELCOME_LIGHT.md
Failures/limitations: native E2E suite not run (paused by owner); VoiceOver, keyboard-only, multi-display not exercised
Fix commit (if relevant): n/a
```

Test ID(s): B12 (film chrome)
Date: 2026-11-18
Build: root78 `mac/build.sh` exit 0 (Chromium 157.0.8103.78), patch 0005 recorded
Runs: AX on the test PID only; window-only captures; synthetic pages on 127.0.0.1
Result: PARTIAL — see docs/ramosus/FILM_CHROME.md (Verification, Not established)

Test ID(s): B13 (beyond Arc)
Date: 2026-11-18
Build: root78 `mac/build.sh` exit 0 (Chromium 157.0.8103.78), patch 0006 recorded
Runs: AX on the test PID; drags as in-process UI DevTools events into the root view; window-only captures; synthetic pages on 127.0.0.1
Result: PARTIAL — see docs/ramosus/BEYOND_ARC.md (Verification, Not established)
