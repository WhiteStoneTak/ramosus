# The welcome light — first-run onboarding (2026-11-18)

Replaces the stage and artwork described in
[`MATERIAL_WELCOME.md`](MATERIAL_WELCOME.md) (its browser-import design and
Arc multi-profile behaviour are unchanged and still apply). Reference material:
the iridescent glass ribbon / holographic silk images supplied by the owner and
the Dia onboarding screenshots (for pacing: cinematic takeover of the screen,
then a card; no Dia artwork, type or copy is reused).

## Idea

**Ramosus means branching.** The whole welcome is one continuous piece of
light that tells that in a few seconds, then becomes the place where choices
are made:

1. The desktop dims; a point of light appears and stretches into a filament.
2. "Ramosus" rises letter by letter out of the filament, as out of a horizon,
   with a band of film-coloured light passing through it.
3. The filament **branches** into twisting glass ribbons (clear glass, dark
   refracting edges, spectral dispersion, a glint where each turns edge-on).
4. Holographic silk opens up and down from the filament along a living seam.
5. The silk **condenses into the card**; the desktop is given back.
6. Five steps in the card (Welcome · Choose your light · Three ideas · Bring
   your things · All set). The art in the card changes with each step:
   ribbons, calmer ribbons, the glass preview, a thread of light from the
   chosen browser into a node, and finally all branches as one line.
7. **Hand-over:** the card's glass glides to the browser window's exact
   bounds, the browser is shown beneath it and the light dissolves into the
   real window.

Every choice changes the material itself: Night (holographic silk) / Day
(clear glass on a pale ground) / Auto, and the eight theme colours, spread as
a ripple with a dispersed ring from the control that made them — while the
real browser setting (`ThemeService::SetBrowserColorScheme`, `SetTheme`) is
applied immediately.

## Architecture

- **One SkSL runtime shader** (`linux/ramosus/ramosus_welcome_shader.h`) draws the
  entire stage: silk (procedural "matcap" lighting of an analytic height field;
  colour rings of a thin film around each highlight), day ground, glass
  ribbons, spark, seam, card (rounded-rect SDF with a dispersed glass rim,
  scrim for the words, soft shadow and spilled light), ripples and the Bring
  thread. It is rasterised by the GPU process exactly like Glic's animated
  border (`cc::PaintShader::MakeSkSLCommand`, cached effect). The source is
  part of the binary; its only input is 27 numeric uniforms.
- **`LightView`** (`ramosus_welcome_light.{h,cc}`) paints it, falls back to a
  still approximation when the UI is not GPU-rasterised (and follows GPU
  changes), and supplies `Tweened` values, film palettes and the display
  serif (New York via `NSFontDescriptorSystemDesignSerif` on macOS,
  `ramosus_welcome_mac.mm`; Georgia elsewhere).
- **`StageView`** (`ramosus_onboarding.cc`) is the frame clock
  (`ui::CompositorAnimationObserver`, active-duration check disabled because
  the stage is long-lived): the intro is a pure function of its own time, so
  "Skip Intro" (button or Return) fast-forwards the same light 7×, and Esc
  skips the welcome. All words and controls are real Views (labels, radio
  groups, pills) with accessible names, roles and checked states.
- **The stage window** is a frameless, translucent, floating-level widget the
  size of the display during the intro (the menu bar and Dock stay above it).
  When the card has formed, the dim lifts and the window **shrinks to the card**
  (plus margin for its rim, shadow and spilled light); it grows back to the
  display only for the hand-over. It is **not native fullscreen** any more: no
  Space switch, which removes the likeliest cause of the paused E2E's window
  disappearances (unverified until the suite is resumed). While another app is
  active the stage drops to normal window level (deactivations in the first
  1.5 s of a launch are ignored).
- The pre-show gate (`mac/patches/after-linux/0004`) is unchanged:
  `MaybeShowOnboarding` keeps the browser hidden while the stage owns it; a 3 s
  safety timer guarantees the browser is shown however the light ends.
- Completion record `<profile>/Ramosus Welcome.json`, now `version: 2` with
  `appearance` (`night`/`day`/`system`).

## Motion and cost

- Ambient flow runs at ≤60 fps even on 120 Hz displays, ≤30 fps once nothing
  has changed or been touched for 1.5 s, and rests completely after 45 s
  without input (any input wakes it). While only the card is alive only the
  card's rect is invalidated; under the words' scrim a cheap stand-in replaces
  the silk.
- Reduced motion (`gfx::Animation::PrefersReducedMotion()`, or
  `--force-prefers-reduced-motion`): no intro, no flow, no ripples (changes
  apply at once), nothing repaints unless something changed.
- Measured on M4 Pro, 5K display, while the system was otherwise busy (noisy):
  settled card ≈ 11–14 % CPU in the GPU process + ≈ 8–10 % in the browser
  process; GPU device utilisation dropped from ≈ 55–60 % (first native build,
  full-display window, 60 fps) to ≈ 27–43 % after the changes above. Intro
  (full display, 60 fps) is the most expensive part and lasts ~7 s.

## Verification (2026-11-18, macOS 27.3, arm64, Chromium 157.0.8103.78)

All runs: verification tree `/Volumes/Development/ramosus-verify/root78`,
`mac/build.sh` exit 0, isolated `--user-data-dir`, `--use-mock-keychain`,
synthetic Arc export (`--ramosus-import-arc-file`), driven only through
AXPress on the test process (no keystrokes). Recorded with ScreenCaptureKit
restricted to the test process's own windows, so no desktop or other
application is captured.

| Journey | Result | Record |
| --- | --- | --- |
| Intro → Get Started → Day → Teal → Night → Continue → Peek → Continue → Start fresh → Continue → Open Ramosus | PASS: every control found and pressed; card glides to the browser bounds and the real window (Teal theme) appears beneath | `finished`, `bring: fresh`, `appearance: night` |
| Skip Intro (fast-forward) → Skip Welcome | PASS: browser shown | `skipped`, `appearance: system` |
| `--force-prefers-reduced-motion`: Get Started → Day → Continue → Skip Welcome | PASS: no intro, instant changes, only 12 frames delivered in 6 s | `skipped`, `appearance: day` |

- Source contracts: `python3 -m unittest discover -s mac/tests -p 'test_*.py'`
  → 18 tests OK (11 existing + 7 new in `test_welcome_light_contract.py`:
  uniform names/types/counts match between C++ and SkSL, no native
  fullscreen, reduced motion, GPU fallback, guaranteed hand-back).
- Frames: [`evidence/welcome-light/`](evidence/welcome-light/) (stage windows
  only, composited over a neutral generated backdrop).
- `mac/tests/e2e/test_onboarding.py` is updated to the new flow and names
  ("Skip Intro", five steps, "Open Ramosus", record version 2) but was **not
  run**: native E2E remains paused at the owner's request
  (see `MATERIAL_WELCOME_RESUME.md`).

## Not established

VoiceOver reading order, keyboard-only traversal (Tab/arrow/Return/Esc are
implemented, not exercised here), smaller and multiple displays, Linux and
Windows rendering, and performance on lower-end Macs. The single real Arc
installation on the build machine was probed once by an earlier run (before
the synthetic export was used); it opened Arc's profile chooser, read-only,
and nothing was imported.
