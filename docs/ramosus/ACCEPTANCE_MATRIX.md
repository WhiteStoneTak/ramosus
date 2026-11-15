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
| A01 | Clean, repeatable macOS arm64 build | Command log; compiler exit 0; path and hashes | NOT RUN |
| A02 | Isolated-profile launch and sandbox intact | App process and flags; page load screenshot | PASS (dev build) — launched with `--user-data-dir=<scratch>`; CDP `/json/version` = `Chrome/157.0.8103.38`; our helper processes (gpu, 4 renderer, 2 utility, network/service sandbox types) carry no `--no-sandbox`/`--disable-gpu-sandbox`; localhost page rendered, `docs/ramosus/evidence/m1-smoke-localhost.png`. Sandbox *effectiveness* not separately tested. Binary arm64 Mach-O; framework sha256 `b7c84b26…1e7` |
| A03 | Navigate, address bar/search, back/forward/reload | Playwright CLI or documented local host walkthrough | PARTIAL — navigation to `http://127.0.0.1` via CDP `Page.navigate` committed (title read back). Address bar typing, search, back/forward/reload not yet tested |
| A04 | New/switch/close/reopen tab and new window | UI automation and state assertions | NOT RUN |
| A05 | Spaces create/rename/switch and survive relaunch | Test with test profile and before/after states | NOT RUN |
| A06 | Pinned/favorite unload vs explicit remove | Focused regression test and restart | NOT RUN |
| A07 | Folders and tab drag/drop, persistence | Folder tree/duplicate/empty-node fixture + UI | NOT RUN |
| A08 | Command bar, tab switcher and keyboard navigation | Keyboard-only test recording | NOT RUN |
| A09 | Session restore / controlled failure recovery | Test-only profile, restart/crash data check | NOT RUN |
| A10 | History/bookmarks/downloads and site permissions | Local fixture, sandboxed download and permission test | NOT RUN |
| A11 | Import synthetic Arc-compatible export safely | Preview, parse, import, duplicate and invalid fixtures | NOT RUN |
| A12 | Independent Ramosus bundle/profile identity | Info.plist, Dock/About screenshot, coexistence test | NOT RUN |
| A13 | Local package `Ramosus.app` with codesign checks | Output path, codesign verify, checksum, binary arch | NOT RUN |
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
