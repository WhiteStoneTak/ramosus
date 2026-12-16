# Pulling or replacing a bad release (R06)

Releases go out through Sparkle 2.10.1: `mac/release/ship_release.py` builds,
signs, notarizes, writes `~/ramosus-releases/appcast.xml`, uploads the files to
R2 (`ramosus-updates/ramosus/`, the appcast last) and checks every URL. See
`RELEASE_PROCESS.md` and `UPDATER.md`.

## What Sparkle allows

- It offers only versions newer than the installed one, and refuses to install
  an older one during installation (`SUDowngradeError`, Sparkle's
  `SUErrors.h`). **There is no downgrade through the updater.** Going back means
  shipping the old code under a new, higher release number.
- Copies that already installed a bad release keep it until a newer release
  reaches them.
- Old archives stay on R2 (`Ramosus-<chromium>-r<N>.zip`); nothing in the
  pipeline deletes them.

## 1. Stop a bad release spreading (minutes)

1. In `~/ramosus-releases/appcast.xml`, delete the bad release's `<item>`.
   Keep the file otherwise as it is (the EdDSA signatures are per item, so the
   other items stay valid).
2. `python3 mac/release/ship_release.py --only upload` (uploads the appcast;
   archives already on R2 with the same size are skipped).
3. `python3 mac/release/ship_release.py --only verify`: the live appcast must
   equal the local one and offer the previous release.

Copies not yet updated now stay on the previous release. Copies already on the
bad release are not touched.

## 2. Replace it (hours)

Fix forward, or rebuild the last good code, as a new release:

1. `git checkout -b hotfix/r<N+1> <last good SHA>` (or the fix on top of the
   bad one).
2. Raise `release` in `mac/version.json` to N+1. It must be higher than the bad
   release, or Sparkle will not offer it to the copies that have it.
3. Write `docs/ramosus/release-notes/r<N+1>.md` (say plainly what was rolled
   back).
4. `python3 mac/release/ship_release.py --check`, then
   `python3 mac/release/ship_release.py`.

## 3. Profile data

A newer release may have written data an older build does not read:

- Ramosus's own store (`Ramosus Workspace.db`): an older build that finds a
  newer schema leaves the file untouched and runs the store in memory for that
  session (`OpenResult::kNewerVersion`): the user sees no Activities, Later,
  Archive or Rewind while on the older build, nothing they do there is saved
  to the store, and going forward again finds their data where it was. This
  is fixed after release 3 (STORE-DOWNGRADE-1): releases 1–3 instead move the
  file aside as `Ramosus Workspace.db.corrupt-<seconds>` and start empty, so a
  rollback to them hides the data until the file is put back by hand.
  Spaces also live in `Ramosus Spaces.json`, which older builds read (they
  ignore fields they do not know).
- Chromium's profile: Chromium's own handling applies when an older build opens
  a newer profile. Not tested for Ramosus.

So a rollback should keep the store schema of the bad release, or include a
step that reads it. A store schema change is a reason to ship with extra care.

## Not yet done

- Never rehearsed end to end (pull an item, then ship a replacement).
- No critical-update marking (`sparkle:criticalUpdate`) or
  `minimumAutoupdateVersion` in the appcast tooling.
