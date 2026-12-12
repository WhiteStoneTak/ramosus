# Material welcome — implementation blueprint

> **2026-11-18:** the stage, scenes and artwork below were replaced by
> [the welcome light](WELCOME_LIGHT.md) (one SkSL shader, a display-sized
> overlay instead of native fullscreen, five steps, card-to-window hand-over).
> The browser-import design, Arc multi-profile behaviour and build-hygiene
> sections here still describe the current code.

## Verified baseline

The macOS checkout pins Chromium **157.0.8103.78**, not the .38 version in the
older build overview. Shared Views source is linked from `linux/ramosus` into the
verification tree. The old welcome was a 760×540 browser-modal sheet requested
from `SidebarBar::AddedToWidget`, then delayed 600 ms. Its 5.6-second sunrise
had no product discovery or theme step; reduced motion omitted the opening.

## Direction

**A branch unfolding into a place to think.** Dark liquid-silk opening, followed
by legible, calm surfaces. Chromatic color belongs to curved material and
reflected edges, not to every control. Pale glass branding provides an optical
counterpoint to the dark opening. Typography is native, with deliberate scale
and negative space; all interactive controls remain real Views accessible
objects. Daily chrome uses restrained navy surfaces and cyan accents.

The two received references show: (1) broad deep teal/navy folds with narrow
magenta/champagne crests; (2) mostly colorless glass faces, dark reflective rims
and fine chromatic dispersion. The third aurora reference was described but
not attached. The initial generated metallic icon was rejected after this
comparison; the production editable vector uses pale glass instead.

## Architecture

A native, locally rendered welcome stage owns the first window presentation.
A new **append-only** macOS patch gates `BrowserView::Show` and `ShowInactive`
before the browser widget becomes visible. Repeated Show calls remain gated
until dismissal. Non-regular profiles and ordinary launches bypass the gate.
Replay uses the existing command-bar entry and `--ramosus-show-onboarding`.

Views + Skia is chosen over WebUI because the work uses native theme/import
APIs, keyboard focus and accessibility without a new renderer or privileged
JavaScript boundary. The display-sized frameless stage has no title bar or
header row. Finite compositor transforms/opacity crossfade scenes and stagger
content; three original light-current layers drift at different rates without
per-frame raster work. Reduced motion settles all of them. No video, web fonts,
network assets or new rendering library. This is a stylized optical material,
not a claim of physically based 3D glass.

## Scene blueprint

| Scene | Composition and purpose | Interaction / actual functionality | Choreography and transition | Reduced motion |
|---|---|---|---|---|
| Arrival | Asymmetric identity and large cropped chromatic folds, dark negative space | Begin immediately, or skip; no mandatory playback | Finite ribbon/typography entrance, settled readable state | Same content, immediately settled |
| Discovery / yours | Quiet miniature browser composition, clear preview label | Explore Spaces/sidebar/Peek concepts without creating user tabs; real theme choices through `SetTheme` | Interrupted transitions settle before new state; chosen material carries toward chrome | Immediate preview and theme updates |
| Bring / reveal | Installed-only browser rows with real application icons and a clear fresh-start escape | Independent Arc, Chrome, Safari, Zen and Firefox actions; every import previews or confirms before writing | Welcome relinquishes presentation, actual browser resumes in selected theme | Same handoff without entrance motion |

## Browser imports

macOS LaunchServices determines which applications are installed and supplies
their real icons. Leftover profile directories alone do not create a browser
row. The explicit Arc/Chrome file switches remain available for isolated tests
and deliberate exports. “Start fresh” is always present.

- **Arc:** the parser keeps `ImportedProfile` identities separate and matches
  the flattened `topAppsContainerIDs` `[profile, container ID]` pairs to the
  same identities used by Spaces. When an export exposes multiple Arc profiles,
  a native checkbox dialog selects any subset (all are selected initially), and
  the preview identifies every `Arc source → Ramosus destination` mapping with
  its own Space, folder, tab and top-saved-tab counts. Each selection is created
  through Chromium's `ProfileManager::CreateMultiProfileAsync`, opens an ordinary
  browser window, waits for that profile's Spaces store, and receives only its
  matching Arc data. Destination names are `Arc — <source name>`, with numeric
  suffixes for collisions. Same-named Arc Spaces therefore remain isolated, as
  do each destination's windows, bookmarks, settings and extensions. Single-
  profile and legacy unscoped exports retain the existing current-profile path.
- **Arc multi-profile lifecycle:** creation and import are sequential. Toasts
  identify the current profile and a final native dialog reports the result.
  Escape/Cancel in selection or preview creates nothing. Once confirmed, closing
  the original window does not cancel the requested imports; closing a target
  window skips that profile and continues. A creation, window or import failure
  is reported by destination name, later profiles still run, and completed
  profiles are never rolled back or deleted. The last successfully imported
  window is activated. Arc source data is always read-only.
- **Chrome:** this Chromium checkout has no Chrome importer. A native read-only
  parser reads the most recently used profile's Bookmarks JSON, preserving
  nested paths, empty folders and creation times, rejecting unsafe URLs and
  skipping existing or repeated addresses. It does not open a generic importer
  that cannot import Chrome.
- **Safari:** Chromium's native `ImporterList` and
  `ExternalProcessImporterHost` import Safari bookmarks after a confirmation.
  This checkout's direct Safari importer does not import history or passwords;
  the UI does not claim otherwise. It is not an alias for Chrome or a
  settings-page shortcut.
- **Zen / Firefox:** the existing native session import and preview remain
  independent choices.

## Shared system

`linux/ramosus/ramosus_material.h` owns the palette, 140/240/680 ms motion durations,
72 ms content stagger and 9-second ambient base duration. `ramosus_style.h`
remains the semantic interface for foreground, muted, primary and corner
geometry. Native browser controls keep platform behavior; material is not
applied as a translucent panel everywhere. Reduced motion is checked at
animation boundaries. Ambient motion uses compositor timelines, not a
persistent high-frequency repaint timer.

## Build hygiene

The existing applied patch digest was verified before adding patch 0004.
`mac/tools/append-welcome-patch.py` permits only that exact append, preserves the
old manifest and refuses unrelated patch changes. Normal fresh trees still use
`mac/fetch.sh` / `mac/build.sh`. Build/package entrypoints now use one advisory
checkout lock, also usable for the explicit append operation. No existing
patch, credential, distribution identifier or user profile is rewritten.

## Validation status

**Native E2E is paused at the user's request as of 2026-11-17.** The exact
build/branch context, latest failure artifacts, diagnosis order, and resume
commands are preserved in
[`MATERIAL_WELCOME_RESUME.md`](MATERIAL_WELCOME_RESUME.md). The suite is not
reliably green.

Latest non-E2E verification for the installed-browser/profile/motion edits:
`mac/build.sh` completes; the rebuilt `ramosus_import_tests` reports “Mori import
regressions passed”; source/patch-safety tests pass; strict deep development
signing verifies; and `git diff --check` is clean. These checks compile and test
the new paths but do not exercise their runtime browser journeys. The paused
lifecycle suite was not run.

The Arc multi-profile update also builds successfully and adds standalone
regressions for ordered subset selection, duplicate/invalid selection handling,
destination-name collisions, and per-profile Space/top-saved-tab isolation. Its
native profile/window handoff, partial-failure presentation and checkbox journey
remain runtime-unverified; no lifecycle E2E was resumed for this update.

- macOS Chromium 157.0.8103.78 builds successfully with the new stage and
  daily-browser changes. Final incremental compilation has no new warnings.
- `codesign --verify --deep --strict` passes on the development app. This is
  ad-hoc development signing, not notarization or a distribution release.
- Eleven source/patch-safety tests pass in the latest run. Windows Python tooling:
  six tests, three passed and three skipped on macOS in the earlier baseline.
  The current importer standalone regression binary was rebuilt and passes,
  including multi-profile Arc and nested Chrome bookmark fixtures.
- A real isolated-profile launch rendered Arrival. First visual review found
  header/footer controls below artwork layers; promoting them to layers fixed
  it. Reviewed output: `docs/ramosus/evidence/material-welcome/arrival.png`.
- Input interruption now explicitly settles opacity/transforms. No continuous
  animation timer, runtime network artwork or paid video request was added.
- Native E2E initially timed out at System Events activation. Accessibility
  access was subsequently enabled. The first five-test run failed: four waited
  on the HTTP fixture title (including ordinary launch without welcome), and
  one used an outdated Arc accessibility assertion. The corrected Arc-preview
  scenario passed on rerun. Completion records and failure screenshots confirm
  Start Fresh, Skip and reduced-motion Escape reached the browser and wrote
  their expected outcomes, but do not make the failed end-to-end tests passes.
  Test-only `--use-mock-keychain` avoids login-keychain prompts for disposable
  profiles. With it, ordinary launch and Back → Teal/Peek → Start Fresh both
  passed, including loaded fixture content and the completion record. The full
  run remains **2/5 passing**: Arc and Skip lost their AX controls between reads,
  and reduced-motion Escape had no completion record. These intermittent
  failures are unresolved, not waived. A separate Skip-only rerun passed (1/1),
  confirming that flow works but not explaining its earlier instability.
  Reduced-motion Escape subsequently passed in a two-test rerun; Arc still
  failed there with a missing Continue AX button. The Arc transition now saves
  process/window/AX/target state before activation and on failure for diagnosis.
  The diagnostic run at `20261117-111924` found the process alive and the fixture
  page loaded, but zero AX windows and no capturable window during failure.
  This is unresolved window disappearance, not merely a missing label.
  Separately, source review found that Arc import respected an explicit export
  switch while source probing ignored it. Probing now uses the same explicit
  export, removing dependence on installed Arc data; the fix compiled cleanly.
  Native diagnostics now also capture hidden/off-screen windows, app-hidden and
  frontmost state. This read-only probe does not retry input or change outcomes.
  Subsequent isolated runs failed before Get Started and then before observing
  Skip, so startup itself is now captured. These moving failure points are not
  attributed to one cause without evidence.
  Source assertions do not establish usability. `evidence/material-welcome/bring.png` is the real Bring
  scene from the earlier Arc assertion failure, retained for visual review.
- Completion is recorded in `<profile>/Ramosus Welcome.json`; automatic display
  remains governed by Chromium's first-run sentinel, with explicit replay via
  the command bar or `--ramosus-show-onboarding`. The completion record is not
  currently read as a separate eligibility gate.
- VoiceOver, refresh-rate smoothness, full journey recording and cross-platform
  rendering are not established by these checks. Linux/Windows require their
  own target hosts. No release was created or published.
