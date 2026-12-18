# Performance and size

Owner request, 2026-12-18: "Make Ramosus 100x faster and 100x lighter."

## What 100x can and cannot mean here

Ramosus is Chromium with a Views layer on top. In release 4 the Chromium
engine is about 99% of the framework binary and almost all of each tab's
memory and CPU time; Ramosus's own code is about 77k lines. A Chromium-based
browser cannot be made 100 times smaller or 100 times faster overall: the
engine sets the floor, and removing it would mean another browser. What can be
done, and what this work does:

1. Ship the engine built the way Chromium and ungoogled-chromium ship it
   (official build: ThinLTO, PGO, stripped), instead of the quick development
   build releases 1–4 used.
2. Stop Chromium work that only serves Google services Ramosus never uses.
3. Measure, on this Mac, with tools in the repo, and record the numbers here
   and in ACCEPTANCE_MATRIX B07. No number below is an estimate unless it says so.

## Baseline (release 4, 2026-12-17, Chromium 159.0.8154.58)

Measured with `mac/tests/perf/app_size.py dist/Ramosus.app --zip <dir>`
(MB = 10^6 bytes):

| | release 4 |
| --- | --- |
| App bundle | 604.0 MB |
| Framework binary | 453.0 MB |
| — of which `__TEXT` | 259.3 MB |
| — of which `__LINKEDIT` | 179.9 MB |
| Local symbols left in the binary | 1,298,929 |
| Framework resources (paks, ICU, locales) | 117.4 MB (locales 79.3 MB, with 2 pseudo-locales) |
| Update zip (`ditto -c -k --keepParent`) | 201.4 MB |

Findings:

- **Releases are development builds.** `mac/build.sh` dropped
  ungoogled-chromium's official macOS flags (`is_official_build`,
  `use_thin_lto`, `chrome_pgo_phase=2`) to keep rebuilds quick, and
  `ship_release.py` shipped that build. So releases ran without cross-module
  inlining, whole-program devirtualisation or profile-guided optimisation —
  slower code than Chrome or ungoogled-chromium's own macOS builds.
- **Symbols ship in the binary.** Without `enable_stripping` (an
  official-build default) the framework keeps 1.3 M local symbols: 178 MB of
  its 453 MB. `strip -x` on a copy: 453.0 → 275.4 MB; gzip -6 of the
  binary 139.2 → 114.8 MB.
- **A stack-sampling profiler runs in every session.** Chromium treats any
  build without Google's Chrome branding as a local developer build and turns
  on its UMA call-stack profiler for 100% of sessions: 10 samples a second
  for 30 s after each process starts, then a random 30 s window every
  25 minutes (2% of the time), in the browser, GPU and network processes and
  a fifth of the renderers (`chrome/common/profiler/thread_profiler_configuration.cc`,
  `components/sampling_profiler/thread_profiler.cc`). The profiles are for
  UMA uploads, which Ramosus never makes. The owner's own session (release 3)
  shows four helpers started with `--start-stack-profiler`.
- **The "Gemini in Chrome" extension starts at every launch** (new with
  Chromium 159, so release 4). `kApiGlicPrivate` is on by default; its
  component extension is loaded for the profile and its service worker
  starts in a renderer of its own, only to answer messages from Gemini pages.
  The worker stops after Chrome's 30 s service-worker idle timeout and the
  renderer exits, so the cost is launch work and a process for the first
  half-minute, not memory for the whole session. Ramosus has no AI features.
- **The omnibox's suggestion popup is built at every launch and never
  shown.** Chromium 159 draws the address-bar dropdown as a WebUI page
  (`chrome://omnibox-popup.top-chrome/`) in a renderer of its own, created
  eagerly with each window. Ramosus opens its command bar for a click on the
  address, ⌘L and Focus Location (`OpensCommandBarFromAddressField`,
  `linux/patches/0004`), so a normal window's omnibox is never focused and
  that popup never opens. Chromium already has the lazy mode
  (`kOmniboxWebUIPopupDeferCreation` with `create_on_focus`, on by default only
  on ChromeOS): "windows whose omnibox is never focused never create it".
- **Not waste: WebUI preloading.** `kPreloadTopChromeWebUI` preloads only a
  WebUI the profile actually uses (site-engagement above "minimal", smart
  preload) so that it opens at once; a fresh profile preloads nothing. A first
  draft turned it off (patch 0023 of this work); that was taken back before
  any release.
- **Ramosus's own layer is not where the cost is.** The owner's real session
  (release 3, 14.6 h, 15 renderers): browser process 0.68% average CPU, GPU
  process 0.48%, total RSS 1.47 GB across 20 processes, mostly web pages.
  Ramosus's repeating timers are 60 s and 10 min (100 ms only while the
  address actions are revealed under the pointer); the silk ground is one
  1280×1600/step sheet made off-thread and cached per palette; file I/O runs
  on the thread pool.

## Changes

| Change | Where | Effect |
| --- | --- | --- |
| Release kind of the build: official, ThinLTO, PGO (Chromium's mac-arm profile), stripped; unstripped copy kept in `out/Release` | `mac/build.sh` (`RAMOSUS_BUILD=release`), `mac/package.sh`, `mac/release/ship_release.py` | faster engine code, smaller binary |
| PGO profile fetched from Chromium's public bucket and checked (size, MD5, SHA-1 in its name) | `mac/tools/fetch_pgo_profile.py` | reproducible release builds |
| No stack-sampling profiler without an uploader | patch `0022-ramosus-no-stack-profiler` | no 10 Hz thread-suspension bursts |
| No Gemini component extension | patch `0023-ramosus-no-gemini-extension` | one renderer fewer at launch |
| Omnibox popup made only when the omnibox is focused | patch `0024-ramosus-omnibox-popup-on-focus` | one renderer fewer at launch |

The development build (`out/Default`, default `mac/build.sh`) is unchanged:
quick incremental builds, function names in stack traces.

## Results

In short, the release build against release 4 (details below): Speedometer
3.1 1.38× (41.5 → 57.2); app bundle 0.65× (604.0 → 394.8 MB); update zip
0.86× (201.4 → 173.7 MB); background CPU 0.48× and wakeups 0.51× with
10 tabs; one process and 25 MB less; tab switches 0.83× (mean); launch the
same headless and 15–20% quicker to the first window in windowed runs (on a
locked screen, see below).

### Each patch, measured on release 4 with the matching Chromium switch

`mac/tests/perf/launch.py --headless`, fresh profile, 3 local pages, 3 runs
per variant, medians; 2026-12-18 while the release build ran (load about 9),
so CPU figures are indicative and are repeated on a quiet Mac below.
Footprint is phys_footprint of the browser and all its helpers.

20–40 s after the pages loaded:

| Variant | Processes | Footprint | CPU | Wakeups/s |
| --- | --- | --- | --- | --- |
| release 4 | 10 | 215.9 MB | 0.73% | 38.2 |
| + `--disable-stack-profiler` (0022) | 10 | 216.2 MB | 0.04% | 2.8 |
| + `--disable-features=ApiGlicPrivate` (0023) | 9 | 199.2 MB | 0.99% | 28.3 |

45–105 s after the pages loaded (the Gemini worker has stopped by then):

| Variant | Processes | Footprint | CPU | Wakeups/s |
| --- | --- | --- | --- | --- |
| release 4 | 9 | 197.6 MB | 0.19% | 8.0 |
| + omnibox popup on focus (0024) | 8 | 173.8 MB | 0.11% | 5.9 |
| + all three | 8 | 174.6 MB | 0.10% | 4.7 |

The profiler again on a quiet Mac (1-minute load under 3; 3 runs each,
3 pages, about 10–30 s after they loaded; 2026-12-18 15:56–16:39): release 4
1.42% CPU and 58.8 wakeups/s, with `--disable-stack-profiler` 0.27% and
2.7/s; footprint the same (220 MB).

So: the profiler is nearly all of the background CPU and wakeups in its
30 s windows; the Gemini extension is one more process and 17 MB for the
first half-minute; the omnibox popup is a process and 24 MB for as long as
the window is open (measured with one window; each window makes its own popup
page, as `kOmniboxWebUIPopupShareAcrossWindows` is off by default).
`waste_check.py` fails release 4 on all three and passes it with the three
switches.

### Release build

root159 (Chromium 159.0.8154.58, all 56 linux patches and after-linux
0001–0024), `RAMOSUS_BUILD=release mac/build.sh`, packaged with
`RAMOSUS_BUILD=release mac/package.sh` (ad-hoc signed) to a scratch folder,
2026-12-18. Checked:

- `ninja` ended without errors; building from scratch took about 5 h 20 min
  on this Mac (`JOBS=10`, the Mac in use: 30 min, then 4 h 52 min after the
  final patches went in). Each later change relinks with ThinLTO.
- 0 local symbols in the packaged framework (`nm -m`); its LC_UUID matches
  `out/Release/Ramosus Framework.unstripped`, and `ship_release.py`'s
  `symbol_plan` pairs all 16 shipped Mach-O binaries with their unstripped
  copies.
- `codesign --verify --deep --strict` passes; the 17 unit-test binaries
  (`out/Tests`) pass.
- `waste_check.py` passes: no Gemini extension, no omnibox popup page, no
  `--start-stack-profiler` in any helper.

Size (`app_size.py`, MB = 10^6 bytes):

| | release 4 | release build | Change |
| --- | --- | --- | --- |
| App bundle | 604.0 MB | 394.8 MB | −209.2 MB (−34.6%) |
| Framework binary | 453.0 MB | 253.7 MB | −199.3 MB (−44.0%) |
| — `__TEXT` (code and constants) | 259.3 MB | 239.5 MB | −19.8 MB (−7.6%) |
| — `__LINKEDIT` (symbols) | 179.9 MB | 0.7 MB | −179.2 MB |
| Local symbols | 1,298,929 | 0 | |
| Framework resources | 117.4 MB | 115.1 MB | −2.4 MB: no pseudo-locales |
| Libraries (`.dylib`) | 22.9 MB | 17.3 MB | −5.6 MB |
| Helpers | 5.4 MB | 3.7 MB | −1.7 MB |
| Update zip | 201.4 MB | 173.7 MB | −27.7 MB (−13.7%) |

Most of the bundle saving is the stripped symbol table; symbol names
compress well, so the update zip shrinks by less. ThinLTO and PGO make the code
itself 7.6% smaller. Development builds also carry two pseudo-locales
(`ar_XB`, `en_XA`: `enable_pseudolocales = !is_official_build` in
`build/config/locales.gni`).

Speed, memory and idle cost: headless, the two apps alternating, each run
started only when the Mac was quiet (1-minute load under 3).

Speedometer 3.1 (`speedometer.py`, 5 runs of 10 iterations each,
2026-12-18 20:08–21:53):

| | release 4 | release build | Change |
| --- | --- | --- | --- |
| Score, median (range) | 41.5 (40.8–41.7) | 57.2 (57.0–57.4) | +37.8% |

Launch, memory, idle cost and tab switches (`launch.py --headless`, fresh
profile, 10 local pages, 5 runs each, medians; idle window 45–105 s after
the pages loaded; 2026-12-18 16:39–20:08):

| | release 4 | release build | Change |
| --- | --- | --- | --- |
| Processes | 16 | 15 | −1 (no omnibox popup page) |
| Footprint, all processes | 318.0 MB | 292.9 MB | −25.1 MB (−7.9%) |
| Background CPU | 0.67% | 0.32% | −52% |
| Wakeups | 14.3/s | 7.3/s | −49% |
| Tab switch, mean (`Browser.Tabs.TotalSwitchDuration3`, 30 a run) | 16.6 ms | 13.8 ms | −17% |
| Tab switch, 95th percentile (histogram bucket bound) | 32 ms | 20 ms | |
| Main loop start (`Startup.BrowserMessageLoopStartTime`) | 680 ms | 685 ms | same |
| First window paint (`Startup.BrowserWindow.FirstPaint`) | 727 ms | 714 ms | same |
| Hard page faults until the main loop starts | 7,113 | 5,038 | −29% |

So: page work is about 38% faster. The three patches change no page code
(the profiler sampled at most a fifth of the renderers, at 10 Hz), so that
gain is the official build's (ThinLTO, PGO, official optimisation settings);
inferred, not measured apart. Launch time is unchanged: the smaller binary
shows only as fewer page faults. Background CPU and wakeups halve, and with
10 tabs there is one process and 25 MB less. Tab switches are a little
faster.

Limits: headless (no window on screen). One release 4 run recorded no tab
switches (cause not found), so its tab-switch medians are over 4 runs.
`Startup.FirstWebContents.NonEmptyPaint3` is not recorded headless.

Windowed, but on a locked screen (`launch.py --min-idle 600`, 5 runs each,
10 pages, 2026-12-18 21:53–22:20). The idle-only run started 21 minutes after
the owner left, when the screen was already locked and the display off
(display sleep is 10 minutes, the same as the idle wait). Windows were made
and Chromium recorded its startup metrics, but nothing was presented, so no
tab switches were recorded. `wait_until_quiet` and the e2e `--wait-idle` gate
now also wait for an unlocked screen and an awake display.

| | release 4 | release build | Change |
| --- | --- | --- | --- |
| Window up (`window_s`) | 0.63 s | 0.54 s | −15% |
| Main loop start | 493 ms | 393 ms | −20% |
| First window paint | 532 ms | 452 ms | −15% |
| First page's first paint (`NonEmptyPaint3`) | 821 ms | 540 ms | −34% |
| Hard page faults until the main loop starts | 891 | 845 | |
| Footprint, all processes | 352.2 MB | 327.5 MB | −24.7 MB (−7.0%) |
| Background CPU | 0.62% | 0.36% | −42% |
| Wakeups | 12.2/s | 7.7/s | −37% |

Here launch is faster; headless it was the same. These runs came back to back
on a quiet night with about 850 hard page faults before the main loop; the
headless runs, spread over an afternoon of other work, had 5,000–7,000 and
waited on the disk. Likely (inferred, not tested): with the files already in
memory, launch is CPU work, and the official build does it faster.

The e2e suite on the release build ran on the same locked screen: 1 of 32
passed (bundle identity) and 31 found no window, because System Events sees no
windows behind the lock screen. The browser started in every test (DevTools
listening; no crash or failed CHECK in its logs). This is not a result: the suite has to be run
again on an unlocked screen.

## How to measure

```
# Size, including the update zip
python3 mac/tests/perf/app_size.py A.app B.app --zip <scratch>/zips --json <scratch>/size.json

# Speedometer 3.1, headless, interleaved, waiting for a quiet Mac
python3 mac/tests/perf/speedometer.py --app A.app --app B.app --runs 5 --root <scratch>/speedo --json <scratch>/speedo.json

# Launch, memory, idle cost, tab-switch latency (windows appear: waits until
# nobody has used the Mac for 10 minutes)
python3 mac/tests/perf/launch.py --app A.app --app B.app --runs 5 --root <scratch>/launch --json <scratch>/launch.json
# ... or headless, any time
python3 mac/tests/perf/launch.py --headless --min-idle 0 --app A.app --app B.app --root <scratch>/launch

# One app with and without a Chromium switch: APP::FLAGS
python3 mac/tests/perf/launch.py --headless --min-idle 0 --root <scratch>/attr \
    --app A.app --app 'A.app::--disable-stack-profiler'

# A build still does none of the launch work turned off here (exit 1 if it does)
python3 mac/tests/perf/waste_check.py A.app --root <scratch>/waste
```

Each patch's effect can be measured on a build without it, because each
matches a Chromium switch: `--disable-stack-profiler` (the same code path as
0022), `--disable-features=ApiGlicPrivate` (0023) and
`--enable-features=OmniboxWebUIPopupDeferCreation:create_on_focus/true` (0024).

## Not done (owner decisions)

- **Locales.** The 82 UI languages are 76.9 MB of the release build's
  bundle; English (US and UK) and Japanese alone are 2.0 MB. Shipping fewer
  languages is a product decision (Plane RAMOS-10).
- **Memory Saver on by default.** Discarding background tabs saves the most
  memory of anything here, but tabs reload when revisited; Ramosus's Archive
  already closes tabs left unused for 24 hours (the default of its setting).
