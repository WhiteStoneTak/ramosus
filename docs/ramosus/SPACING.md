# Spacing by meaning

Ramosus spaces things by how closely they belong together, not by one
uniform gap. The rules come from the owner's spacing analysis of 2026-12-12:
Gestalt proximity, visual clutter, processing fluency, and Refactoring UI's
micro and macro whitespace. Settings was the first screen to follow them
(`linux/ramosus/ramosus_settings.cc`, the `kSpace…` constants).

## Rules

1. **Relative distance carries meaning.** Things inside one group sit
   closer than the group sits to its neighbours. The gap between sections
   is at least three times the gap between a section's title and its card
   (24 vs 8).
2. **Space before lines.** A hint or a row of buttons explains the row above
   it. It gets no hairline, and hugs that row (2px above, 10px below) rather
   than the next one.
3. **One scale.** Use 4 / 8 / 12 / 16 / 24 / 32 (48+ for whole layouts).
   Every value should have a stated reason.
4. **Optical alignment.** A section title starts where its card's text starts
   (16px), not at the card's edge.
5. **Targets, not just looks.** Rows are at least 44pt high (Apple HIG),
   whatever the size of the text in them.
6. **Density follows purpose.** Settings is read and changed occasionally,
   so it uses medium density. The sidebar is used constantly, so it stays
   denser. Don't copy one screen's spacing onto another.

## Settings values

| Meaning | Value |
|---|---|
| Section title → its card | 8 |
| Card edge → its text (and title indent) | 16 |
| Label → control | 16 |
| Row: inset / minimum height | 6 / 44 |
| Hint after a row: above / below | 2 / 10 |
| Button row: above / below | 4 / 12 |
| Between sections | 24 |
| Column: top / bottom / sides | 24 / 32 / 24 |

## Checking

Render the screen and look at the whole of it. Check that each group reads
as one thing and that the eye lands on the section titles first. When
comparing alternatives, change only the spacing between them.
