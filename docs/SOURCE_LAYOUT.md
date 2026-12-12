# Source layout

## Main desktop implementation: Chromium Views

| Path | Responsibility |
| --- | --- |
| `linux/ramosus/` | Shared first-party desktop C++ and native macOS event adapter. |
| `linux/patches/` | Numbered patches connecting Mori to Chromium's browser and Views toolkit. |
| `windows/` | Checkout preparation, build/version pins, Windows patches, branding, installers, and tests. |
| `linux/*.sh`, `linux/harness/` | Linux Views build and isolated compositor harness. |
| `mac/*.sh`, `mac/assets/` | macOS Views build/package helpers and shared original branding artwork. |
| `sync/server/` | `mori-sync`, the single-user, Tailscale-only sync server ([Mori Sync](SYNC.md)). |
| `docs/`, `BUILDING.md` | Architecture, platform status, source map, and build workflows. |

The main desktop feature files are:

- `ramosus_command_bar.*`, `ramosus_commands.*`, `ramosus_command_ids.*`: navigation,
  autocomplete, commands, and keyboard bindings.
- `ramosus_sidebar.*`, `ramosus_tab_list.*`, `ramosus_toolbar_layout.*`: window/sidebar
  layout, the sidebar's rows and footer, the resize edge, Copy link, and tab
  presentation.
- `ramosus_session.*`: keeps the reopen-closed list consistent with session restore.
- `ramosus_folders.*`, `ramosus_folder_tree.h`, `ramosus_folder_session.h`: persistent
  folders, tab membership, unload/removal behavior, and drag-and-drop targets.
- `ramosus_settings.*`, `ramosus_themes.*`, `ramosus_color_mixer.*`, `ramosus_typography.h`:
  preferences, colours, themes, and shared UI type size.
- `ramosus_menu.*`, `ramosus_app_menu.*`, `ramosus_library.*`, `ramosus_import*`: menus,
  history/bookmarks, and importing existing browser data.
- `ramosus_picture_in_picture.*`, `ramosus_picture_in_picture_script.h`: native video
  PiP and page controls.
- `ramosus_peek.*`, `ramosus_little.*`, `ramosus_boosts.*`: Peek, external-link windows,
  and per-site customizations.
- `ramosus_film.*`, `ramosus_glass.*`: the chrome's silk ground and glass materials.
- `ramosus_tab_drop.*`: tab drag and drop with lines of light: destination
  lights, the ghost, and splitting by dragging a tab onto the page (driven by
  after-linux patch 0006; `docs/ramosus/BEYOND_ARC.md`).
- `ramosus_space_editor.cc`: the Edit Space popover (name, Lucide icon, light).
- `ramosus_assistant.h`: a stub (there is no assistant; patched layout code asks).
- `ramosus_sync*`: Mori Sync's keys and encryption, sync loop, and synced data.
- `ramosus_window_events_mac.mm`: native macOS event integration for Views.
- `tests/`: native Chromium import/passkey/sync tests; `linux/tests/` has additional
  focused tests. Windows headless suites and tooling tests are in `windows/tests/`.

### Dependency and output boundaries

Full Chromium trees, upstream packaging checkouts, downloaded toolchains,
`depot_tools/`, `.cef/`, `target/`, and `dist/` are ignored local dependencies or
outputs. The Windows build normally uses the short external checkout path in
`windows/chromium.json`. Linux and macOS use ignored platform checkouts beside
these host script directories. No first-party source needs to be kept inside a
tracked Chromium dependency tree.

The retired desktop SwiftUI and Rust/CEF implementations have been removed
from the working tree.
Their historical source remains available in Git history. Shared app icons remain
in `mac/assets/` and are also used by Windows branding.

The standalone Rust helper in `linux/harness/vptr/` supplies virtual pointer
input to headless sway tests. Its Cargo workspace is independent of the browser.

## iOS

```text
ios/project.yml                 XcodeGen project definition
ios/MoriBrowser.xcodeproj/       checked-in Xcode project and scheme
ios/MoriBrowser/Model/           workspace, session, commands, records
ios/MoriBrowser/Store/           application state
ios/MoriBrowser/UI/              SwiftUI interface
ios/MoriBrowser/Web/             WKWebView session, reader, favicon helpers
ios/MoriBrowser/Theme/           theme tokens
ios/MoriBrowser/Assets.xcassets/  iOS app artwork
ios/MoriBrowserTests/            iOS tests
```

## Historical documentation

`docs/archive/DECISIONS-linux-chromium.md` records the original migration and
feature-porting work. Use `BUILDING.md` for current build commands and versions.
