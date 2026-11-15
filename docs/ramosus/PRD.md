# Ramosus — Product Requirements Document (PRD)

**Version:** 1.0 (2026-11-15)  
**Status:** Implementation specification; not a claim of completion  
**Product:** Ramosus  
**Repository:** `https://github.com/WhiteStoneTak/ramosus` (fork of `FujiwaraChoki/mori-browser`)  
**Initial platform:** Apple Silicon macOS; other platforms remain out of v1 release scope.

## 1. Vision and non-negotiable product principles

> Preserve the browsing experience people loved about Arc, without depending on Arc's continued operation, by making a beautiful, safe, maintainable, independently branded open-source browser.

Ramosus is **not** the official continuation of Arc, nor a binary patch or redistributed copy of Arc. It is an independently branded product built from legally reusable Mori and Chromium/ungoogled-chromium code, with independent design decisions. It must remain genuinely useful when AI services, proprietary synchronization services, and browser extensions are unavailable.

Design priorities, in order:
1. Safe and dependable browsing: correctness, data integrity, sandboxing, permissions, and security fixes are release blockers.
2. Thoughtful browsing UI/UX: clear organization, immediate navigation, excellent keyboard workflows, restrained motion, coherent macOS behavior.
3. A humane transition path: export/import and migration without destructive changes.
4. Sustainable open-source maintenance: reproducible builds, tests, documented dependencies, visible limitations.
5. Extensibility and cross-platform support later, once macOS quality is proven.

UI/UX is the **primary differentiator**, but must never take priority over browser safety.

## 2. Target users and job-to-be-done

Primary user: a Mac-based Arc or Mori user who organizes browsing with a vertical sidebar, spaces/workspaces, pinned tabs, folders, keyboard shortcuts, and focused page views.

They want to:
- Continue familiar productive workflows after Arc's retirement without adopting a proprietary replacement.
- Move from existing browser data with minimal disruption and no data loss.
- Trust the browser with ordinary browsing without depending on cloud accounts or AI subscriptions.
- Contribute to and self-host/self-build an open-source application.

## 3. Scope and deliverables

### In scope for Ramosus macOS v1

- Independently branded `Ramosus.app`, macOS Apple Silicon launch, Dock and Finder identity, stable app/profile directories distinct from Mori, Arc, and Chromium.
- Essential browser operation: new/close/switch/reopen tab, navigation, address/search, back/forward/reload, browsing history, bookmarks/favorites, downloads, permissions, multiple windows.
- Vertical sidebar with visual hierarchy for **Spaces**, favorites/pinned items, folders, regular tabs, and optionally nested folders.
- Reliable persisted state: workspaces, favorites, folders, tab membership, selected tab, reopening closed tabs, session restoration after normal quit and controlled crash testing.
- Command bar, keyboard-first navigation, recent-tab switcher, context menus and discoverable shortcuts.
- Peek/temporary page experience, including predictable dismissal and conversion to a regular tab. Split-view browsing **if current upstream supports it or can be implemented without compromising the core**; otherwise it remains a clearly marked feature gap that blocks a feature-complete UX claim, not basic browser launch.
- Intentional light/dark themes, typography, spacing, focus rings, macOS traffic lights, accessibility, reduced motion, keyboard navigation.
- Non-destructive import of Arc-compatible data using *documented/exported formats* and other supported browser data. Import preview and clear failure feedback. Never alter source profiles.
- Automated build, test, package, and local developer installation documentation, with provenance and security status recorded.
- Clear privacy and license disclosures; no automatic telemetry, remote model calls, accounts, or sync required for core browsing.

### Not required for v1

- Perfect Chrome Web Store/extension compatibility; do not claim it without independent testing. Existing Chromium extension support may be preserved where practical.
- A new standalone sync server, cross-device account system, AI assistant subscription, iOS/Windows/Linux binary releases, or an app store listing.
- Pixel-identical Arc UI, Arc names/icons/assets, proprietary Arc internal APIs, private data extraction, or reverse engineering of Arc binaries.
- Proprietary signing/notarization if the owner has not supplied the necessary Apple credentials. A functional local development build and a documented release gate are acceptable until that external dependency is supplied.

## 4. Functional requirements and acceptance criteria

### F-01 — Browser core (P0)
**Behavior:** Start from a clean, isolated profile; create multiple tabs; navigate to HTTP(S) pages; use address/search input; move backward/forward; open new windows; download; view browser history; preserve Chromium security boundaries.

**Pass:** Automated browser smoke tests and a manual/macOS UI walkthrough demonstrate correct behavior. No crash when switching/closing/reopening tabs; no website authentication against real user accounts required during tests.

### F-02 — Sidebar and Spaces (P0)
**Behavior:** Vertical sidebar displays favorites, folders, and ordinary tabs with clear state indicators. Spaces can be created, renamed, switched and (with confirmation) deleted. Drag/drop reorganizes entries and persists.

**Pass:** Each operation is reproducible through UI/keyboard; state survives app restart. Confirm/undo destructive folder/space removal where feasible.

### F-03 — Persistent favorites and folders (P0)
**Behavior:** Closing a *persistent* tab can unload its page without removing the saved item; explicit removal deletes that saved item. Never silently conflate unloading a tab with deleting its membership. Nested folders, if present, preserve hierarchy.

**Pass:** Dedicated tests for unload vs. delete and restart persistence; duplicate folder names and empty folders are supported safely.

### F-04 — Command bar and shortcuts (P0)
**Behavior:** A single keyboard-invoked command bar supports URL/search, tab switching, space switching and discoverable named actions. Native shortcuts do not collide unexpectedly with system behavior.

**Pass:** Keyboard-only walkthrough covers the common navigation flow. UI remains responsive and focus returns appropriately.

### F-05 — Peek and focused browsing (P1)
**Behavior:** Open a temporary page without losing context, dismiss it cleanly, and optionally promote it to a standard tab. Support split view if technically feasible; prioritize stable tab semantics over superficial animations.

**Pass:** Tests exercise open/promote/dismiss, navigation, window resizing, and normal/reduced-motion modes. No orphaned WebContents or focus traps.

### F-06 — Browser data import (P0)
**Behavior:** Import bookmarks/favorites, supported Arc/Zen structures, and exportable tab/folder state, with format validation, read-only source access, duplicate handling, preview and an undo/rollback strategy when feasible. Password import is **not** a launch blocker and must not use undocumented secret extraction.

**Pass:** Tests use synthetic fixtures; malformed input does not crash or corrupt the destination. Existing profile data remains untouched on failure. Document exactly which data types can and cannot migrate.

### F-07 — Ramosus identity (P0)
**Behavior:** Finder and Dock show `Ramosus`, appropriate app icon, independent bundle ID (choose a non-colliding ID under a controlled namespace), separate profile location, About dialog, window labels, executable/package naming, support documentation. No implication of endorsement by Arc or Mori.

**Pass:** App can coexist with Mori/Chromium without overwriting their profiles, bundles, handlers or user defaults. Original MIT notice and third-party notices remain visible.

### F-08 — UI design quality (P1)
**Behavior:** Distinct visual identity: composed, low-noise interface, consistent 4/8-point rhythm, readable contrast, no gratuitous gradients/glow/AI imagery. Mac traffic-light integration, balanced sidebar, clear tab state, tasteful transitions. The brand can evoke **branching/organization** (the name Ramosus) without copying Arc's marks.

**Pass:** Screenshot review at multiple window sizes and light/dark appearance; all controls have hover/focus/active/disabled states; app works at 100% and larger text where supported; reduced-motion behavior verified. No clipped labels or inaccessible contrast-critical controls.

### F-09 — Accessibility (P1)
**Behavior:** Keyboard navigation, VoiceOver-accessible labels/actions where available, visible focus, understandable errors, contrast, reduced-motion support.

**Pass:** macOS keyboard and VoiceOver smoke checklist completed and issues recorded.

### F-10 — Privacy/security (P0, release gate)
**Behavior:** Chromium sandbox, site isolation and permission mechanisms remain enabled. Use isolated profiles for automated tests. No silent credential access, no plaintext password logs, no automatic uploading of browsing data, no hidden remote AI. Honor platform signing and hardened-runtime requirements in a documented release workflow.

**Pass:** Engine version and known relevant CVEs assessed **at the time of release**; sandbox behavior checked; dependency/licensing audit completed. Security-critical gaps block public release even if the UI works.

### F-11 — Packaging and supportability (P0)
**Behavior:** Reproducible steps create a launchable `dist/Ramosus.app` or a documented equivalent build output, with exact Chromium/ungoogled and toolchain revisions, checksums, and isolated-profile launch instructions.

**Pass:** Clean-path rebuild is demonstrated on the target Mac; package verifies with `codesign` as applicable. **Ad-hoc signing is not notarization.** Publish no false release or security claims.

## 5. User journeys (tests must implement these)

1. **First launch:** open Ramosus without a cloud sign-in; create a tab; enter an address; see webpage; quit; reopen; last session restored.
2. **Organize:** make a Space, a folder inside it, a favorite, move a tab; restart; verify hierarchy and selection state.
3. **Keyboard workflow:** open command bar, find tab, navigate, switch Space, close/reopen tab without using the mouse.
4. **Temporary research:** open link in Peek, read, close without losing context; repeat with reduced motion.
5. **Import:** choose a synthetic Arc-compatible export, preview, import, verify counts and folder hierarchy; repeat safely; corrupt input is rejected and existing data survives.
6. **Privacy:** deny a website permission, test file download, verify website isolation with a temporary profile, inspect for unintended network calls.
7. **Failure/recovery:** kill a test-only browser process, reopen the isolated profile, verify no unexpected data loss or profile takeover.

## 6. Nonfunctional requirements

- **Reliability:** no known crash or session-loss regression in P0 journeys; tests for persistence and duplicate import.
- **Performance:** responsive interactions, no recurrent UI freezes, inspect startup and sidebar operations using measurements rather than invented thresholds. Record measurements on the user's Mac mini; establish a baseline and improve regressions.
- **Security:** current patched engine is a requirement for public release; a pinned historical engine is acceptable only for isolated development, never represented as production safe.
- **Maintainability:** source ownership separated from generated Chromium code; patches reviewable, idempotent scripts, tested onboarding path, clear decision log.
- **Privacy:** offline-capable browsing shell; optional integrations are off by default, disclose all network destinations and stored data.
- **Licensing:** retain Mori MIT notices; respect third-party Chromium, ungoogled, graphics, fonts, and codecs license obligations.

## 7. Priority strategy and trade-offs

`P0` = must pass before labeling the product *functional macOS alpha*. `P1` = must pass before a *quality-focused beta* (unless a documented feature is explicitly excluded from beta). `P2` = backlog. External public-release gates apply regardless of feature completion.

If work is blocked, choose the next safe, independently valuable task. Do not downgrade P0 requirements silently. If a specific feature is infeasible, record the evidence and an alternative, implement the best safe fallback, and label the feature honestly in the release notes.

## 8. Definition of Done — 3 separate claims

- **Development prototype:** builds and launches on target Mac, isolated-profile core navigation works. May be unsafe for general browsing; prominently labeled as such.
- **Feature-complete macOS beta candidate:** P0/P1 functional tests pass, visually reviewed in light/dark and multiple sizes, import works with synthetic fixtures, independent Ramosus identity and rollback documented, local package produced.
- **Public-release-ready:** a reviewed/current security-patched engine, sandbox/permissions checks, redistribution/license audit, privacy checks, deployment/testing documentation, signing/notarization where distribution method requires it, and explicit owner approval to publish. An agent MUST NOT infer this status merely from compiling or passing smoke tests.

## 9. Explicitly unresolved and to be investigated

- Whether the pinned Chromium 157.0.8103.38 source and corresponding ungoogled-chromium patches can be made to build with macOS 27.3 / Xcode 27.2.
- Which exact Arc-compatible import formats are supported by Mori source; tests must confirm.
- Split-view implementation status and which behaviors can be reused rather than rebuilt.
- Exact output package identity, icon, bundle ID, update strategy, and browser profile migration safety.
- Whether official code-signing/notarization credentials and domain/trademark clearance exist; do not assume them.

**Source of truth:** inspect the actual repository and toolchain; this PRD describes the target, not the verified implementation status.
