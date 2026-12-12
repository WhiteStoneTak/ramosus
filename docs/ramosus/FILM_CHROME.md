# The film — Ramosus's browser chrome (2026-11-18)

The browser's own interface remade to continue the welcome light
([`WELCOME_LIGHT.md`](WELCOME_LIGHT.md)): the same materials, the same thin-film
palette, calm enough to live with all day. References: the owner's glass ribbon
and holographic silk images, Arc's sidebar (`~/Desktop/arc_ui`, read locally,
never copied) and Zen Browser's (vertical tabs, essentials, workspaces).

## Idea

**One sheet of light, glass set into it.** The window's ground — the sidebar,
its toolbar and the margin around the page — is a single continuous sheet of
silk lit from the upper left: dark holographic silk at night, pearl by day. Its
crests take the thin film's colours, so the theme chosen in the welcome (or in
Settings) recolours the whole window exactly as it recoloured the welcome.

Everything you touch is glass on that sheet:

| Glass | Where | What it does |
| --- | --- | --- |
| **Lens** | the shown tab, the shown favorite, the shown Space, the chosen command-bar row | clearer glass, light along its top, and a **spectral rim** — violet and cyan where the glass begins, rose and gold where it ends (the dispersion at the turning edges of the reference ribbon) |
| **Inset** | the address field, favorites at rest, toasts | a translucent fill the silk shows through, a fine rim, light along the top |
| **Line of light** | the sidebar's edge | appears while the pointer rests on the edge, brightens and glows while dragging |

Light is the only feedback: hover brightens glass, pressing deepens it, choices
gain the spectral rim. Nothing loops; motion only follows a cause.

## The sidebar, top to bottom

1. **Window row** — the window buttons, the sidebar toggle (Lucide
   `panel-left`), and back / forward / reload at the end.
2. **Address field** — inset glass showing the page's address; **Copy link**
   (Lucide `link`) at its end, as in Arc: copies the address, morphs into a
   check for 1.5 s, says *Copied current URL* in a toast and to screen
   readers (Shift-Cmd-C does the same).
3. **Favorites** — glass tiles; with none yet, a dashed well says *Drag tabs
   here to favorite*.
4. **The Space** — the shown Space's icon (or a bead of the window's film) and
   name; hovering shows its options (rename, new Space, delete); double-click
   renames.
5. **Saved tabs** — folders and their tabs.
6. **Divider** — a hairline with **↓ Clear** (Arc's archive of today's tabs;
   they stay in History, Shift-Cmd-T reopens), shown only when there is
   something to clear.
7. **New Tab** — shows its shortcut on hover.
8. **Today's tabs** — 36 px rows, 13 px text.
9. **Footer** — Library at the start, the Spaces in the middle (icons or
   initials; the shown Space's lens *glides* to the chosen one and stretches a
   little on the way), **New…** at the end (New Tab, New Folder, New Space).

The sidebar opens 240 px wide (was 178), is resizable from 182 to 412 px, and
**never collapses or hides by dragging** (that is Cmd-S): dragging past the
narrowest width stops there. Before, a drag to the screen's edge requested a
collapse mid-drag, which Ramosus turned into hiding the sidebar while the drag
was still running.

## AI

The Codex-backed assistant is removed: its panel, sidebar button, menu item,
command, Settings section, shortcut (now inert) and the command bar's *Ask
Assistant* row and Tab behaviour (Tab now moves through the results). One
stub remains because a Chromium patch still asks whether a panel is docked
(`ramosus_assistant.h`, always "no").

## Typography and icons

13 px system text everywhere (was 15 px), Lucide icons generated from
`lucide-static` 1.75.0 at a 1.75 stroke (was 2). Lucide's ISC licence (and
Feather's MIT for the icons derived from it) is in `THIRD_PARTY_NOTICES.md`.

## Implementation

- `ramosus_film.{h,cc}` — the ground. The silk is an analytic height field
  (three folds, bent along their length) with its exact slope, lit by a
  diffuse and a specular lobe; colour comes from the welcome's
  `FilmFromPair`/`DefaultFilm`. It is computed once per palette and appearance
  on a worker thread into a 320×400 sheet (one sample per 4 DIP), drawn with
  cubic resampling through an image shader (clamped beyond its edges), and
  cross-fades over 520 ms when the theme or appearance changes. Private
  windows get the same silk in silver. The page card gets a soft shadow.
- `ramosus_glass.cc` — the three glass materials; `PaintGlassRect` paints them in
  device pixels from DIP rects; `film::PaintSpectralRim` is the dispersion.
- `ramosus_tab_list.cc` — Space header, divider/Clear, New Tab, empty favorites
  well, footer. `ramosus_spaces.cc` — chips and the gliding lens.
  `ramosus_toolbar_layout.cc` — Copy link inside the address pill.
  `ramosus_sidebar.cc` — the edge (`SidebarEdge`, a `views::ResizeArea`).
  `ramosus_toast.cc` — toasts as glass pills with an icon that glide in.
  `ramosus_command_bar.cc` — the launcher as a slab of the same glass.
- Chromium hooks, append-only patch
  `mac/patches/after-linux/0005-ramosus-film-sidebar.patch`: the resize area is
  Ramosus's, dragging never collapses, the default/min/max widths, and the
  favorites well. Recorded on an existing tree with
  `mac/tools/append-after-linux-patches.py` (no applied patch is rewritten).
- Reduced motion: no cross-fades, glides, morphs or toast glides; states
  change at once.

## Verification (2026-11-18, macOS 27.3, arm64, Chromium 157.0.8103.78)

All runs: verification tree `/Volumes/Development/ramosus-verify/root78`,
`mac/build.sh` exit 0 (patch 0005 recorded with the append tool, previous
manifest kept as `build/mori-patches.before-0005-ramosus-film-sidebar.sha256`),
isolated `--user-data-dir`, `--no-first-run`, `--use-mock-keychain`,
synthetic pages served from `127.0.0.1`. Driven only through AX on the test
process; captured window-only (screencapture `-l`, ScreenCaptureKit app mode
for the video), so nothing else on the display is recorded.

| Check | Result |
| --- | --- |
| Night and Day render (ground, glass tiles, lens, Space header, divider, footer) | PASS — `evidence/film-chrome/01-night.jpg`, `02-day.jpg`, `03-sidebar-detail.jpg` |
| Favorites (three via the tab menu), New Folder with Tab | PASS — tiles and folder appear |
| New… menu → New Space… (named through AX) → the Studio Space; back to Home | PASS — `08-new-menu.jpg`, `11-new-space.jpg` |
| Space options → Rename Space… → Cancel | PASS (button reachable by AX/keyboard; painted on hover) — `07-space-menu.jpg` |
| Copy link: clipboard write, check morph, toast | PASS — `05-copy-link-toast.jpg` |
| Edge line on hover | PASS — `04-edge-line.jpg` (pointer moves posted to the test process only) |
| Resize through the handle (AX decrement ×5, increment ×2) | PASS — stops at the narrowest width, stays docked (`06-narrowest-docked.jpg`); before the fix the 4th step requested a collapse |
| Command bar (Night/Day), centred over the page | PASS — `09-command-bar.jpg`, `10-command-bar-day.jpg` |
| `--force-prefers-reduced-motion` run | PASS — same states, no crash |
| Source contracts | `python3 -m unittest discover -s mac/tests -p 'test_*.py'` → 33 OK (15 new in `test_film_chrome_contract.py`; one caught a missing Lucide icon, `corner-up-left`, now generated) |

A 17-second demo (`dist/film-chrome/ramosus-film-chrome.mp4`, ignored by Git)
shows the edge line, Space switching, Copy link, resizing and the command bar.

## Not established

- A real **mouse** drag of the edge to the screen's edge: synthetic presses
  posted to the inactive test window are ignored by Chromium (moves are not),
  and taking over the owner's cursor is not acceptable. The drag runs the same
  `OnResize` that the AX resize exercised, and the patch makes it unable to
  request a collapse (source contract `test_drag_never_collapses`).
- The lens's glide between Spaces was not caught mid-flight in a still.
- VoiceOver reading order, keyboard-only traversal, multiple displays,
  lower-end GPUs, Linux and Windows rendering; native E2E remains paused at
  the owner's request (`mac/tests/e2e/driver.py` already knows the new names).
