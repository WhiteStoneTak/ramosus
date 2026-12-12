# Mori architecture

## Desktop: Chromium Views

The main desktop implementation compiles Mori's C++ interface into
ungoogled-chromium's browser. `linux/ramosus/` is shared by Windows, Linux, and
macOS despite its directory name.

```text
linux/ramosus/               Mori sidebar, commands, folders, settings, themes,
                          library, imports, PiP integration, and the film chrome
linux/patches/            Chromium build hooks and shared browser adaptations
windows/patches/          Windows-specific compatibility and window integration
Chromium + ungoogled      tabs/WebContents, renderer, network, extensions,
                          profiles, permissions, downloads, media, and DevTools
```

### Ownership and state

Chromium owns browser windows, `TabStripModel`, tab interfaces, WebContents,
sessions, and browser services. Mori uses those objects through Views and
browser observers rather than embedding a second web engine.

- `ramosus_toolbar_layout`, `ramosus_sidebar`, and `ramosus_tab_list` lay out the sidebar,
  toolbar, and page surfaces. The region's public tab-strip accessor avoids
  depending on Chromium's internal child-view hierarchy.
- `ramosus_command_bar`, `ramosus_commands`, and `ramosus_command_ids` route shortcuts,
  navigation, autocomplete, and named actions.
- `ramosus_folders` and the folder session/tree helpers persist folder membership
  and integrate tab close, unload, restore, and drag-and-drop behavior. An
  explicit removal is distinct from unloading a persistent tab's page.
- `ramosus_settings`, `ramosus_themes`, and the colour mixer own Mori preferences and
  interface styling. Native browser services continue to enforce permissions.
- `ramosus_picture_in_picture` observes pages and tabs, installs the video controls,
  and uses Chromium's native video PiP API. Preferences control hover controls,
  automatic entry, and returning automatic players to their source tab.
- Ramosus has no assistant (removed 2026-11-18). `ramosus_assistant.h` only answers
  patched layout code that no panel is docked. The chrome's materials are in
  `ramosus_film` and `ramosus_glass` (`docs/ramosus/FILM_CHROME.md`).
- Tab drags inside a window never tear off: Chromium's drag controller asks
  `ramosus_tab_drop` (patch 0006) whether its tab list handles the point, the rows
  wait in place (headers, favorites, the page), or the pointer has left the
  window. The drop is resolved once, from the last point, by
  `ramosus_folders` (`ResolveSidebarDrop`), which also drives the lights; a drop on
  the page splits the tab beside the page shown before the drag
  (`docs/ramosus/BEYOND_ARC.md`).

### Build boundary

First-party source stays in this repository. Host scripts link `linux/ramosus`
into a separate Chromium checkout and apply the numbered patches. Chromium
sources, downloaded tools, profiles, and build outputs remain local.

`windows/chromium.json` pins the shared patch baseline and Windows source/base
revisions. Windows setup records patch hashes and rejects changed applied
patches. Its build/package scripts lock the checkout, wait for older Ninja
processes, and serialize writers through compilation and installer creation.
Packaging verifies engine version, product names, and the original Mori icon.

Windows uses `windows/`; the Linux/macOS wrappers use matching upstream
platform packaging checkouts. Host verification status is in `BUILDING.md`.
macOS uses the shared Views interface plus a small Objective-C++ event adapter.
The retired desktop SwiftUI bridge and store are no longer part of the runtime.

## iOS

`ios/MoriBrowser` is a separate SwiftUI application around WKWebView. Its store,
workspace/session model, and interface are implemented inside the iOS project.
It does not link the desktop Views implementation.

## Historical design

The earlier migration rationale is retained in
[the archived decision record](archive/DECISIONS-linux-chromium.md). References
there to the previous desktop SwiftUI bridge describe historical work.
