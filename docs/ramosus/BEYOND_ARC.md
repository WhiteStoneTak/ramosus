# Beyond Arc — brainstorm and design (2026-11-18)

The owner's verdict after the film chrome: *better, but it is becoming an Arc
look-alike.* The aim is a browser that is better than Arc in a few ways people
feel every day, with Ramosus's own identity (branching; light through glass),
and without AI.

## What still felt wrong (owner, 2026-11-18)

1. Space icons look cheap; use Lucide everywhere; no frame around them.
2. History / Bookmarks / Archive look cheap; open them Arc-style from the
   library icon, inside the sidebar (Spaces and Downloads too).
3. Drag and drop: reordering doesn't work, splitting by drag doesn't, pinning
   by drag works but isn't smooth, dropping into a Space's folder doesn't.
4. Settings look cheap (Arc's are the bar).
5. Beyond Arc: a few "god" interactions, not just parity.

## Brainstorm

Judged on: felt daily, Ramosus's identity, no AI / no data leaving the Mac,
buildable in Views on Chromium 157 now.

| Idea | Better than Arc because | Identity | Cost | Verdict |
| --- | --- | --- | --- | --- |
| **Living Spaces** — each Space carries its own light (silk colours) and icon; moving between Spaces *changes the light of the whole window*, the lens glides | Arc's space colours are static paint; here the material itself changes, so you always know where you are without reading | light / film | M | **Now** |
| **Edit Space** — one glass popover: name, a Lucide icon grid, the Space's light | Arc splits this over several menus | glass | S | **Now** (answers ask 1) |
| **Library in the sidebar** — Spaces, Downloads, History, Bookmarks, Archive, one search | Arc's Library is a separate page; here it never leaves the sidebar you are in | sidebar | M | **Now** (ask 2) |
| **Clear you can take back** — Clear and auto-archive put tabs in the Archive, the toast offers Undo, the Library restores any of them | Arc archives silently; undo is buried | — | S–M | **Now** |
| **Copy as…** — click copies the URL; ⌥-click a Markdown link `[title](url)`; ⇧-click title and URL | Arc copies the URL only | — | S | **Now** |
| **Lines of light for drag and drop** — an insertion line of light between rows, folders glow when a tab is over them, favorites open a glass slot, the page shows two glass halves for split | Arc shows ghosts; light makes the target unambiguous | light | M–L | **Now**, with the drag fixes (ask 3) |
| Branches — tabs opened from a page grow under it as a tree, joined by a line of light; collapse or close a branch | Arc has no lineage; "Ramosus" means branching | branching | L (row indentation, opener persistence, drag interplay) | Next round |
| Swipe between Spaces with two fingers, the light following the fingers | Arc has the swipe, not the light | light | M | Next round |
| Resting tabs — sleeping tabs dim; "8 resting · 1.2 GB returned" in the Library | Arc hides memory work | — | S–M | Next round |
| Hover previews of a tab | Chromium has hover cards; the sidebar would cover the page | — | M | Later |
| Sidebar type-to-filter | the command bar already finds open tabs | — | M | Dropped |
| AI summaries, tidy-by-AI | owner removed AI on purpose | — | — | Never |

## Design

### Living Spaces and Edit Space

- A Space has an icon (Lucide name; the Space's first letter only when it has
  none) and an optional **light** (one of the eight theme pairs). The window's
  palette is the shown Space's light, else the profile theme, else the default
  film. Switching Spaces re-asks the film for its palette, which dissolves the
  silk to the new light in 520 ms (reduced motion: at once) — the light of a
  Space is where you are.
- Footer: Space icons with no frame; the shown Space's icon is bright with a
  small bead of its light under it, the others are quiet; the bead glides.
- **Edit Space…** (Space menu, double-click the Space's name, or right-click
  its icon): a glass popover with the name field, a grid of 40 Lucide icons and
  the nine lights (Window, then the eight). Changes apply live; Esc closes.
- New Spaces get the next unused icon and light, so a fresh Space is already
  distinct.

### The Library in the sidebar

- The footer's library icon turns the sidebar (below the address field, above
  the footer) into the Library, sliding in over the tabs; the icon, Esc or ←
  return. Sections as a row of Lucide icons: **Spaces** (each with its icon,
  light and tab count; click to switch), **Downloads** (recent, with progress;
  click to open, ⌥-click to show in Finder), **History** (grouped by day),
  **Bookmarks**, **Archive** (cleared and auto-archived tabs, grouped by day,
  each restorable). One search field filters the section.
- Same materials as the sidebar: rows on the silk, the chosen section a lens.

### Clear you can take back

- Clear (and auto-archive) close the tabs with a history entry, so the
  Library's Archive lists them (from Chromium's recently-closed list, grouped
  by day, each restorable) and the toast's **Undo** reopens them in place.
  Undo also takes away the blank tab Clear left on screen, if it was never
  used.

### Copy as…

- Click: URL. ⌥-click: `[title](url)`. ⇧-click: `title — url`. The toast names
  the format; the tooltip lists the three.

### Lines of light for drag and drop

What was wrong (2026-11-18 investigation): Chromium's vertical tab strip only
claims a drag inside its own bounds, so a pointer that strayed even a pixel
past the sidebar's edge (or onto the page) tore the tab off into a new
window. That is why reordering and splitting "didn't work"; Chromium's split
target only appeared after the tab had become a window and was brought back
to the page's edge. Dropping onto folders and favorites worked but gave no
sign of where the tab would land, and the dragged row was drawn over the
header it was dropped on.

Built (`ramosus_tab_drop.{h,cc}`, after-linux patch 0006):

- **Nothing tears off inside the window.** The drag controller asks Ramosus
  where the pointer is: over the tab list Chromium moves the rows as before;
  anywhere else in the window the rows wait in place; only outside the window
  does Chromium tear the tab off (multi-window use is unchanged).
- **The destination lights up**, using one resolution for the lights and the
  drop (`ResolveSidebarDrop`): a folder's header (and, softly, the folder a
  tab is moving into between its rows), the favorites well, or the Space's
  name (a drop there moves the tab out of any folder to the top of the
  Space). Lit targets are clear glass tinted by the window's light, with a
  halo and the spectral rim; the light glides from one target to the next.
- **A line of light** marks the slot between favorites, and where a favorite
  dragged back into the list will land (with a small ring where it begins).
- **A glass ghost** of the tab (icon, title, "+N" for several) follows the
  pointer while the rows wait in place.
- **Split by drag.** Over the page, the page frosts (a backdrop blur) under
  two glass halves; the half under the pointer holds the light. The page
  shows the tab you were on before the drag (pressing a tab shows it at
  once, so Ramosus brings back the most recently shown other tab), and each
  half carries a glass card: the dragged tab with "Opens here", the other
  "The page you were on". Dropping opens the split with the dragged tab in
  that half (it joins the page's favorites or folder).
- Everything fades where it is when the drag ends; reduced motion skips the
  animations.

### Settings

- Arc's model, Ramosus's material: a compact glass window over the dimmed
  page with a row of Lucide tab icons at the top (General, Appearance, Tabs,
  Profiles, Sync, Sites, Privacy, Passwords, Import, About), grouped rows of
  label + control, quiet hints under rows, the chosen tab a lens. Each tab is
  as wide as its name (none is cut short); the title above names the
  category in full ("About Ramosus").

## Verification (2026-11-18)

Isolated profiles, synthetic pages on 127.0.0.1, the test window only:
accessibility actions on the test PID, and for drags in-process events
through UI DevTools (`--enable-ui-devtools`, synthetic events), injected into
the window's root view so Chromium's own drag controller runs. Window-only
captures in `evidence/beyond-arc/`.

| Check | Result | Evidence |
| --- | --- | --- |
| Edit Space: name, icon grid, light; the silk follows the light | PASS | 01, 02 |
| Library in the sidebar: History, Spaces, Downloads, Bookmarks, Archive | PASS | 03, 04, 05 |
| Clear → toast "Cleared 8 tabs · Undo" → Undo restores all 8, removes the blank tab | PASS | 06, 07 |
| Archive lists the cleared tabs | PASS | 05 |
| Settings: tab row, every category opens, names fit | PASS | 08, 09 |
| Drop on a folder's header: header lights, ghost follows, tab joins the folder | PASS | 10 |
| Drop on favorites: well lights, tab becomes a favorite | PASS | 11 |
| Drop on the Space's name: lights, tab moves to the top of the Space | PASS | 12 |
| Favorite dragged back into the list: line of light, lands there unpinned | PASS | 13 |
| Reorder within a folder (folder lights softly); reorder in the list | PASS | (dnd14 run) |
| Past the sidebar's edge and back: no new window, reordering resumes | PASS | (dnd14 run) |
| Split by drag: frosted halves, cards, split opens on the chosen side | PASS | 14, 15 |
| Source contracts (`test_beyond_arc_contract.py`, 16) and all suites (49) | PASS | — |
| `ramosus_spaces_tests` (icons and lights added) | PASS | — |

Not established: a real mouse (the test window is inactive, so synthetic
presses go through UI DevTools instead of the window server), tearing a tab
off by dragging out of the window (Chromium's nested move loop needs real
input), Copy as… end to end (pressing it writes the owner's clipboard, so it
is checked at the source level only), VoiceOver, light appearance for the
drag lights, other displays.
