# Material welcome — E2E resume checkpoint

> **Update 2026-11-18 (still paused, nothing below was run):** the welcome was
> remade ([`WELCOME_LIGHT.md`](WELCOME_LIGHT.md)). The stage no longer calls
> `SetFullscreen(true)`; it is a translucent floating overlay on the current
> Space, shrinking to the card after the intro. Native fullscreen's Space switch
> is the most likely cause of the "zero AX windows" failures below, but that is
> a hypothesis until the suite is resumed. `test_onboarding.py` is updated to
> the new flow ("Skip Intro" during the intro, five steps, "Open Ramosus",
> record `version: 2`). Scripted AX walkthroughs of finish, skip and reduced
> motion passed outside the suite (see WELCOME_LIGHT.md).

Paused on **2026-11-17** at the user's request. Do not treat the native suite as
passing. No E2E runner or matching isolated E2E browser process was running when
this checkpoint was written. Product code is intentionally unchanged by this
pause checkpoint; only this resume note and the main validation log are added.

## Restore the exact context

- Repository: `/Volumes/Development/Projects/ramosus`
- Branch: `feat/material-welcome`
- The implementation was committed locally on 2026-11-18 (not pushed);
  the `.gitignore` `.env` entry, which is the owner's own change, was
  committed separately.
- Verification checkout: `/Volumes/Development/ramosus-verify/root78`
- Chromium baseline: `157.0.8103.78`
- Built app:
  `/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app`
- At the original pause, the last successful build included the Arc
  explicit-export probing fix and later edits only added diagnostics/docs.
  Implementation has since resumed: see `MATERIAL_WELCOME.md` for the newer
  installed-browser, Arc-profile and motion work and its separate validation.
  The lifecycle failure below remains paused and unresolved.
- Accessibility and event-posting permission are enabled. Disposable-profile
  tests use `--use-mock-keychain`; production credential behavior is unchanged.
- Architecture and candid validation history:
  `docs/ramosus/MATERIAL_WELCOME.md`

Use these commands from the repository root when ready to resume:

```bash
git switch feat/material-welcome
export RAMOSUS_VENDOR_ROOT=/Volumes/Development/ramosus-verify/root78
export RAMOSUS_APP="$RAMOSUS_VENDOR_ROOT/build/src/out/Default/Ramosus.app"
```

Rebuild only if product source changes, then run the focused failing scenario
before attempting the full suite:

```bash
JOBS=10 mac/build.sh
python3 mac/tests/e2e/run.py -k continue_imports_arc
python3 mac/tests/e2e/run.py -k onboarding
```

The runner prints a new artifact directory for every invocation. Existing
artifacts are outside the repository under the system temporary directory.

## Exact pause point

Latest focused run: **0/1**, `no AXButton named 'Get Started'`.

Artifacts:

```text
/var/folders/9x/k_q448_d391_mqnzhbt9wl5m0000gn/T/ramosus-e2e-20261117-112327/test_onboarding.test_welcome_continue_imports_arc_with_preview/
```

Compare these two files first:

- `startup.json`: the process was alive, AX exposed one real `Welcome to
  Ramosus` window, and CGWindowList contained the 1180×760 welcome at
  `(690, 355)` plus the browser window named `one`.
- `get-started-failed.json`: the process and loaded fixture page remained
  alive, but AX reported zero windows and the real welcome window was gone.
  The app reported `hidden: false`, `active: false`, frontmost PID `1430`.
  Only 30-pixel off-screen helper surfaces remained, some at negative
  coordinates. There was no capturable normal window.

The root cause is **not established**. Moving failure points have included
startup, Get Started, Continue, and Arc selection. Do not collapse them into a
confirmed single product defect without new evidence. Do not weaken assertions
or add blind retries to make the suite green.

## Resume diagnosis, in order

1. Instrument `Stage::Present`, `Stage::Finish`, `Stage` destruction, the
   synchronous widget-close callback, widget hide/close, and browser
   presentation in `linux/ramosus/ramosus_onboarding.cc`. Include the outcome, current
   ownership/finishing state, widget visibility/closed state, and a sequence
   number so repeated `BrowserView::Show()` / `ShowInactive()` calls can be
   correlated with the AX/CGWindow failure.
2. Review the pre-show gate in
   `mac/patches/after-linux/0004-ramosus-welcome-before-browser.patch` alongside
   those events. In particular, establish whether an unintended close/finish
   path ran; current evidence alone does not prove one.
3. Rebuild and rerun the focused Arc scenario repeatedly. Preserve each failure
   directory. Once stable, rerun the complete onboarding suite repeatedly.
4. Confirm at runtime that `--ramosus-import-arc-file` is honored by both source
   probing and import. The source fix compiled, but later runs failed before
   reaching Arc selection.
5. After lifecycle stability, verify completion across restart and explicit
   replay/reset. `<profile>/Ramosus Welcome.json` currently records outcomes but
   is not read back as an eligibility gate.
6. Complete minimum-size layout, keyboard-only traversal, VoiceOver, reduced
   motion, replay, import preview, browser handoff, a real motion recording, and
   the remaining visual refinement pass. Linux/Windows rendering still needs
   those hosts.

## Existing evidence and useful diagnostics

- Reviewed screenshots: `docs/ramosus/evidence/material-welcome/`
  (`arrival.png`, `discover-peek-teal.png`, `bring.png`).
- `mac/tests/e2e/test_onboarding.py` already captures startup and transition
  diagnostics without issuing recovery input.
- `mac/tests/e2e/window_state.swift` is a read-only hidden/off-screen CGWindow
  and application-state probe.
- Individually observed passes: ordinary launch, Back → Teal/Peek → Start
  Fresh, isolated Skip, reduced-motion Escape, and an earlier Arc import preview.
  These do not make the intermittent suite reliable.
- Last full-suite result: **2/5**. That lifecycle result is historical and
  unresolved. The later implementation pass rebuilt the app and importer
  regressions successfully; ten source/patch-safety tests and strict deep
  development signing pass. Windows Python tooling previously reported six
  tests with three macOS skips. These checks do not resume or replace E2E.

No commit, release, publication, or paid media generation is requested as part
of resuming this work.
