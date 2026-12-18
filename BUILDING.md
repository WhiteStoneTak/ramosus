# Building Mori Browser

The main desktop browser uses Chromium Views. Its shared source is
`linux/ramosus/`, with hooks in `linux/patches/` and host scripts in `windows/`,
`linux/`, and `mac/`. The retired desktop SwiftUI overlay is no longer used.
The iOS app is a separate WKWebView build.

For hosted checks and manual Windows/Linux builds on the configured PC,
see [CI and local build runners](docs/CI.md). macOS CI is deferred.

## Windows: Chromium Views


Build it with a full Chromium **157.0.8103.38** checkout and its dependencies
synced with `depot_tools`.

Prerequisites are Visual Studio 2026 C++ Build Tools (including MFC/ATL),
Windows SDK 10.0.28000.2270 or newer with SDK Debugging Tools, Git for Windows
(including GNU `patch`), and Python 3.12 or newer. Keep `depot_tools` at the repository root
and set `DEPOT_TOOLS_WIN_TOOLCHAIN=0`. The version, source revision, and matching
ungoogled release are pinned in
`windows/chromium.json`. The ungoogled patch repository lives in the checkout's
`ungoogled-base` directory, pinned to `157.0.8103.38-1`.

Use a short checkout path to avoid Windows path-length failures. On this
machine the 157 checkout goes at `C:\mori-build-157` (not created yet); the
156 checkout at `C:\mori-build-156` and the 155 checkout at `C:\mori-build`
can serve as read-only Git object caches.
Prepare an upgrade in a separate directory with:

```powershell
python windows/prepare_checkout.py --cache-checkout C:\mori-build
```

Keep the build checkout at a real short path: some tools resolve junctions while others do
not, which can break generated-file lookup. It contains `.gclient` and the
`src` directory. For dependency updates, pin the revision by commit:

```powershell
cd C:\mori-build-157
gclient sync --no-history --revision src@a733b5afbb3ba618844ff8876b89ad1a774b2f18
```

Sync dependencies **before** applying Mori; a later sync can overwrite patched
files. Use a fresh synced checkout if patches or their application state need
to be reset. From the Mori repository root:

```powershell
python windows/build.py --setup-only   # apply patches and generate build files
python windows/build.py --jobs 12      # configure and compile chrome.exe
```

For a native per-user Windows installer:

```powershell
python -m pip install Pillow
python windows/package.py --jobs 12
```

This builds Chromium's `mini_installer` target and writes
`dist/Mori-Setup-157.0.8103.38-x64.exe`, its SHA-256 checksum, and build metadata.
The application, installer, Windows shortcuts, and browser registration use
the Mori name. The Windows icon and product images come from the original
`mac/assets/AppIcon.png`; `windows/branding.py` converts the existing artwork
to multi-resolution Windows resources. The native installer includes the
runtime DLLs, provides uninstall support, and preserves browser profile data
across application updates. Local installer builds are unsigned.

To create the visible setup wizard, with Inno Setup 6 installed, run:

```powershell
python windows/build-wizard.py
```

This writes `dist/Mori-Setup-157.0.8103.38-x64-Wizard.exe` and its checksum.
Both installer builds verify their embedded version, Mori product name, and
original Mori icon before publishing the output.

`--checkout C:\another-short-path` selects a different checkout. The script
discovers Visual Studio with `vswhere`, uses Chromium's bundled compilers and
Ninja, and builds locally with component DLLs and no debug symbols. It applies
the shared ungoogled-chromium patches, domain substitution, Mori's patches,
and Windows compatibility fixes. Unlike tarball packaging scripts, it retains
the tools and dependencies already installed by `gclient`. Its patch state
is stored beside `src` in `mori-setup-state.json`; subsequent runs resume setup.
Build and package commands share a checkout lock, so parallel tasks queue their
builds rather than writing the same outputs concurrently.
The Mori source folder is linked into Chromium, so source edits are picked up
by incremental builds.

The output is `C:\mori-build-157\src\out\Default\chrome.exe`; keep the accompanying
DLLs and runtime files together. Run with an isolated test profile:

```powershell
C:\mori-build-157\src\out\Default\chrome.exe --user-data-dir="$env:TEMP\MoriTestProfile" --no-first-run
```

The Windows build enables `proprietary_codecs=true` and
`ffmpeg_branding="Chrome"` for H.264/AAC playback in MP4 and MediaSource
players, including X videos. These codec flags do not change Mori's branding.
After changing them, rebuild the browser and installer; an existing installed
browser keeps its old codec support until it is updated and restarted.
Verify codec detection and actual MP4/MediaSource decoding with:

```powershell
npm --prefix windows run test:media
```

The suite uses Chromium's local H.264/AAC fixture and isolated profiles.
`MORI_TEST_BROWSER` selects another browser executable, including an installed
copy of Mori. Install the test dependencies as described below.


### Windows validation

Install the pinned Playwright dependency and use its CLI through the package
scripts with Node.js 20 or newer. No separate Playwright browser download is needed: these tests use the
Mori executable from the checkout pinned in `windows/chromium.json`.

```powershell
python -m unittest discover -s windows/tests -p "test_*.py" -v
npm ci --prefix windows
npm --prefix windows test
```

`MORI_TEST_BROWSER` overrides the executable path. Use a copied runtime, with
all its DLLs and data files, when other tasks may rebuild the default output.
Both suites use isolated profiles and enable Chromium's native sandbox.
The media suite uses a progressive H.264/AAC MP4 for URL playback and a
fragmented fixture for MediaSource playback.

### Picture in Picture


Settings → Tabs → Picture in Picture controls the video hover button,
automatic entry when switching tabs, and returning automatic players to their
source tab. Automatic entry is off by default. Ctrl+Shift+] and the command
bar's Picture in Picture action also toggle the active video's player.

The video controls use Chromium's native PiP API and work with HTML video,
MediaSource players such as YouTube, and permitted embedded players. They
respect fullscreen mode, a video's `disablePictureInPicture` flag, and frame
permissions. Captions rendered separately by a website are not copied into the
native video window.

Run the headless integration suite against the built Windows executable with
the pinned Playwright CLI:

```powershell
npm --prefix windows run test:pip
```

`MORI_TEST_BROWSER` overrides the executable path, and `MORI_TEST_MEDIA`
overrides the Chromium `content/test/data/media/bear-320x240.webm` fixture.
Tests use isolated temporary profiles and do not use the installed browser's
profile.


## Linux: Chromium Views

Use an upstream `ungoogled-chromium-portablelinux` checkout, including its
submodules, at `ungoogled-chromium-linux/`. Its core and Chromium source must
match the version in `windows/chromium.json` before applying Mori's shared
patches. The scripts reject mismatched versions.

```sh
linux/fetch.sh
JOBS=12 linux/build.sh
linux/run.sh
```

The build uses Python, Node/npm, Ninja, gperf, Go, clang-format, and Chromium's
LLVM, Rust, and Linux sysroot. Follow the matching upstream packaging checkout's
host dependency requirements. `linux/build.sh --setup-only` applies Mori's
patches and generates Ninja files; `--toolchain-only` prepares the toolchain.

Upstream portablelinux has no 157 release yet. Until it does, check out its
`156.0.8078.79-1` tag and apply `linux/portablelinux-157.patch` from that
checkout (`git apply ../linux/portablelinux-157.patch`). It moves the
ungoogled-chromium submodule to `157.0.8103.38-1` (then run
`git submodule update`), rebases the portable patches, keeps Chromium's Crubit
changes (157 needs them), and renames the V8 metagen flag.

The Linux Views output is
`ungoogled-chromium-linux/build/src/out/Default/chrome`. `linux/install.sh`
installs it for the current user: the runtime files Chromium lists for
`//chrome:chrome` go to `~/.local/lib/mori`, with a `mori` launcher, a desktop
entry and the Mori icon (`PREFIX` picks another location). It does not change
the default browser. Quit Mori before running it again to update. See
[linux/README.md](linux/README.md) for the headless harness and native import and
passkey test targets. The Chromium 157 patch port is built and its headless
suite passes on Linux; Windows and macOS builds of it are pending.

## macOS: Chromium Views (Ramosus)

The macOS build uses the shared `linux/ramosus/` source plus macOS patches under `mac/patches/`. Upstream
ungoogled-chromium-macos has no Chromium 157 wrapper yet, so `mac/fetch.sh` pairs the 156 wrapper checkout
(`ungoogled-chromium-mac/`, pins in `mac/vendor.json`) with the 157.0.8103.38-1 core, drops the wrapper patches that
are obsolete with Chromium's own clang/Rust toolchain, and applies `mac/patches/series.in` (curated wrapper patches plus
`ramosus-0001-chromium-157-port.patch`). Product identity is applied by `mac/tools/rebrand.py`
(`Ramosus.app`, id `com.wovol.ramosus`, profile `~/Library/Application Support/Ramosus`).

Host prerequisites: Apple Silicon, Xcode with the Metal toolchain (`xcodebuild -downloadComponent MetalToolchain`), and
Homebrew `go typescript clang-format esbuild ninja node librsvg` (`typescript` must equal Chromium's pinned 7.0.2).

```sh
mac/fetch.sh                  # source, toolchains, patches (downloads ~2 GB + toolchains)
JOBS=12 mac/build.sh          # gn gen + ninja chrome + app branding (about 1-2 h first time)
mac/package.sh                # dist/Ramosus.app, ad-hoc signed (not notarized)
open -n dist/Ramosus.app --args --user-data-dir="$TMPDIR/RamosusTest" --no-first-run
```

Two kinds of build share one tree. The default is the development build (`out/Default`: no LTO or PGO, quick
incremental rebuilds). Releases ship the release build, ungoogled-chromium's official macOS configuration:

```sh
RAMOSUS_BUILD=release JOBS=12 mac/build.sh   # out/Release: official build, ThinLTO, PGO, stripped
RAMOSUS_BUILD=release mac/package.sh         # packages out/Release/Ramosus.app
```

It fetches Chromium's PGO profile for mac-arm once (`mac/tools/fetch_pgo_profile.py`, about 89 MB from Chromium's
public `chromium-optimization-profiles` bucket, checked against the bucket's MD5 and the SHA-1 in its name). Its
binaries are stripped of local symbols; the unstripped copies stay in `out/Release/*.unstripped`, and
`mac/release/ship_release.py` keeps them per release in `~/ramosus-symbols/<version>` for symbolicating crash logs.
The first release build takes several hours and every change relinks with ThinLTO; build times and the measured
gains are in `docs/ramosus/PERFORMANCE.md`.

`mac/build.sh --setup-only` stops after `gn gen`. Mori's patches and Ramosus's `after-linux` patches are applied once per tree and
their hash is recorded in `build/mori-patches.sha256`; a changed patch set needs a fresh `mac/fetch.sh` tree
(`RAMOSUS_VENDOR_ROOT=/other/dir` builds one elsewhere). Existing bundles go to the trash.

Tests (all use isolated profiles under a run directory and localhost fixtures):

```sh
ninja -C out/Tests ramosus_spaces_tests ramosus_import_tests   # after: gn gen out/Tests --root-target=//chrome/browser/ui/views/ramosus/tests
mac/tests/e2e/run.py            # real app: needs Accessibility permission for the terminal; see mac/tests/e2e/README.md
mac/tests/e2e/visual.py         # screenshots for design review
```

Rollback: the app and its profile are separate from any Mori/Chromium install; delete `dist/Ramosus.app` and
`~/Library/Application Support/Ramosus` (use `trash`). Security and release status: `docs/ramosus/RELEASE_READINESS.md`.
The icon master is `mac/assets/Ramosus.svg` (`mac/build-icon.sh Ramosus`).

## iOS app

The independent iOS app is in `ios/`. Open
`ios/MoriBrowser.xcodeproj` on a Mac with Xcode; the `MoriBrowser` scheme includes
the application and tests. The checked-in project targets iOS 18 or newer and
uses WKWebView. Set an appropriate development team for device signing.
`ios/project.yml` is the XcodeGen project source.

This app retains SwiftUI; it does not depend on the removed desktop overlay.

## Logs and profiles

For the Views builds, pass `--enable-logging=stderr --v=0` to the executable.
Use `--user-data-dir` to keep experiments separate from normal browsing data.
On macOS the Views executable is `Mori.app/Contents/MacOS/Chromium`.
Keep all runtime DLLs/frameworks, resources, locales, and snapshots with their
executable. A new link does not update a running browser process: use a fresh
isolated process when checking a new build.
