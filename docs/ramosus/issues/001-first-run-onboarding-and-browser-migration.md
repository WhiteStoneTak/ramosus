# First-run onboarding with import from Arc and other browsers

**Status:** proposed (not implemented). Filed as a document because Issues are disabled on `WhiteStoneTak/ramosus`; paste into an issue once enabled.

## Problem
A new user gets no guidance on first launch. Dia-style browsers open with a short, animated onboarding that offers to bring over
your data from Arc / Chrome / other browsers (with sound and motion), which makes the first minute feel good and removes the cold start.
Ramosus has the importers (Arc spaces with folders, Zen, Firefox; bookmarks/history via Chromium's importer; see `ramosus_import*.cc`) but they are
only reachable from the command bar / menu, and nothing offers them on first run.

## Proposal
- First-run flow (shown once per profile, skippable, re-openable from the command bar):
  1. Welcome (name, short motion intro; sound **off by default**, opt-in toggle; respect "Reduce motion").
  2. "Bring your browser with you": detect Arc (`~/Library/Application Support/Arc/StorableSidebar.json`), Chrome, Firefox, Zen; show the existing import preview (Spaces, folders, counts) and let the user choose what to import.
  3. Pick a theme/appearance, finish.
- Reuse the existing preview + merge-without-duplicates import; no new data access beyond what the user selects. Nothing leaves the machine.
- Accessibility: fully keyboard/VoiceOver operable; no motion-only information.
- Tests: extend `mac/tests/e2e/test_import.py` (flow appears once, skip works, import from the fixture file works).

## Open questions
- Music/sound asset: needs an original or properly licensed track (do not copy Dia's).
- Whether to read other browsers' profiles automatically or only after an explicit per-browser consent (recommended: explicit consent).
