# In-app updates (macOS)

Ramosus updates itself from inside the app, without sending anyone to a
download page. It uses [Sparkle](https://sparkle-project.org) 2.10.1 (MIT),
the standard updater for macOS apps outside the App Store.

## How it fits

| Piece | Where | What it does |
|---|---|---|
| Sparkle.framework | `Contents/Frameworks/` of the app | Checks the feed, downloads, verifies the EdDSA signature, installs, relaunches |
| `linux/ramosus/ramosus_updater_mac.mm` | browser | Loads Sparkle at run time (not linked), starts it once per launch, adds **Ramosus › Check for Updates…** |
| Settings › About › Updates | browser | **Check automatically** toggle and **Check for Updates…** button |
| Command bar | browser | **Check for Updates** action |
| `mac/updates.json` | repo | The feed URL and the public EdDSA key (both empty = no updater) |
| `mac/version.json` | repo | The Ramosus release number, the last part of `CFBundleVersion` |
| `mac/release/updater_setup.py`, `publish_update.py` | release | One-time key/feed setup; each release's archive and appcast |
| `mac/tools/embed_sparkle.py` | build (`brand-app.sh`) | Copies the framework and its license, writes `SUFeedURL` / `SUPublicEDKey` |
| `mac/release/sign.sh` | release | Signs Sparkle's XPC services, Autoupdate and Updater.app before the framework |
| `mac/fetch-sparkle.sh` | setup | Fetches the release pinned in `mac/vendor.json` and checks its SHA-256 |

Rules kept by contract tests (`mac/tests/test_updater_contract.py`):

- No updater unless **both** the feed and the public key are set. Without the
  key, Sparkle would install unsigned updates served over HTTPS.
- The feed must be `https://`. Plain HTTP is accepted only for the loopback
  test server.
- Sparkle is loaded, not linked: a build without it runs normally, with no
  updater.
- The private signing key never enters the repository.
- Automatic checks follow Sparkle's default. It asks the user on the second
  launch, and the Settings toggle changes the answer later.

## What only the release owner can do

Tools: `mac/release/updater_setup.py` (once) and
`mac/release/publish_update.py` (each release). Neither reads or prints the
private key; Sparkle's own tools use it from your login Keychain (account
`ramosus`).

1. **Signing key, once.**
   ```bash
   python3 mac/release/updater_setup.py key
   ```
   Runs Sparkle's `generate_keys --account ramosus`; macOS may ask you to
   allow Keychain access. The public key is written to `mac/updates.json`.
   It refuses to replace a different key already there: installed copies
   trust only that one. Then back the private key up and keep the file
   offline:
   `<sparkle>/bin/generate_keys --account ramosus -x <file>`. If it is lost,
   existing installs can never be updated again.
2. **Host, once.** Choose an HTTPS location for `appcast.xml` and the
   archives. The feed URL is built into every copy and can't be changed for
   them later, so prefer a URL you control (your own domain can redirect
   wherever the files end up).
   ```bash
   python3 mac/release/updater_setup.py feed https://<host>/<path>/appcast.xml
   python3 mac/release/updater_setup.py status
   ```
   Chosen (2026-12-13): `https://updates.wovol.com/ramosus/appcast.xml`.
   wovol.com's DNS is on Cloudflare, so the simplest host is a Cloudflare R2
   bucket with `updates.wovol.com` as its custom domain (static files, HTTPS
   and CDN included); upload into its `ramosus/` folder. Any static HTTPS host
   works if the URLs stay the same. Until the host serves the appcast,
   updater-enabled builds just find no update.
3. **Each release.**
   1. Raise `release` in `mac/version.json` by one. The app's
      `CFBundleVersion` becomes `<Chromium build>.<patch>.<release>`
      (`mac/tools/set_bundle_version.py`, run by `brand-app.sh`), e.g.
      `8103.78.3`. Chromium's own `8103.78` would make every Ramosus release
      on the same Chromium look identical to Sparkle. The visible version
      (`157.0.8103.78`) stays Chromium's.
   2. Build the release kind, then sign with your Developer ID
      (`RAMOSUS_BUILD=release mac/build.sh`, then
      `RAMOSUS_BUILD=release RAMOSUS_SIGN_IDENTITY=… mac/package.sh`;
      `mac/release/ship_release.py` does both and keeps the unstripped
      binaries in `~/ramosus-symbols/<version>`).
   3. Run the end-to-end tests on that signed app:
      `RAMOSUS_APP=dist/Ramosus.app caffeinate -d python3 mac/tests/e2e/run.py`.
      The release kind (official, ThinLTO, PGO) is not the build anyone runs
      day to day, so this is the one end-to-end check of what ships. It takes
      about an hour (32/32 took 63 min for release 5) and opens test
      windows: keep the Mac unlocked, leave the keyboard and mouse alone, and
      give the terminal Accessibility permission. `caffeinate -d` keeps the
      display on until the tests end (asleep, it hides the windows and the
      screen locks; the 50-minute run of 2026-12-17 had a display-sleep assertion from
      another `caffeinate`). On a locked screen it stops at once (exit 2)
      rather than failing every test.
   4. Notarize and staple (`mac/release/notarize.sh`).
   5. Make the update:
      ```bash
      python3 mac/release/publish_update.py dist/Ramosus.app <release folder> --notes notes.md
      ```
      It checks the feed and key are in the app, the Developer ID
      signature, the stapled ticket, that your Keychain key matches the
      public key, and that the version is newer than the appcast's. Then it
      zips the app, runs `generate_appcast` (EdDSA signatures and deltas),
      verifies the new entry, and lists the files to upload. Keep the
      release folder between releases.
   6. Upload the listed files, `appcast.xml` last.

   Every release must be signed with the same Developer ID, and its archive
   with the same EdDSA key.

**The copy you use must be an installed release.** A build-tree app
(`out/Default/Ramosus.app`) or any ad-hoc-signed copy never updates: Sparkle
installs only updates signed with the running app's certificate. Install a
Developer-ID-signed, notarized build in `/Applications` once; from then on it
updates itself.

## One command: `mac/release/ship_release.py`

The steps of "Each release" above, end to end:

```bash
python3 mac/release/ship_release.py --check        # preflight, changes nothing
python3 mac/release/ship_release.py                # build → package → e2e → notarize → publish → upload → verify
python3 mac/release/ship_release.py --from upload  # resume after a failure
```

A failed end-to-end test stops the release before anything goes to Apple; fix
it and resume with `--from e2e`. Skipping the stage takes a deliberate
`--from notarize` after the package stage.

Before it: raise `release` in `mac/version.json` and write
`docs/ramosus/release-notes/r<release>.md` (users read it in the update
window: head it `# Ramosus <Chromium version>` only, with no internal release
number, and mention no internal numbers in the text; owner's rule from release
6 on). The release owner runs it (it uses
the Developer ID, the `ramosus-notary` profile, the Sparkle key and the R2
credentials; it sends the app to Apple and the files to the bucket). It reads
no secret itself.

Preflight refuses to start a new release while the live appcast differs from
`~/ramosus-releases/appcast.xml` (the last upload is unfinished), or when the
release is not newer than the live one. Upload skips files already served with
the same size and sends `appcast.xml` last with `Cache-Control: no-cache`.
Verify compares every served size and the live appcast's bytes with the local
files.

One-time setup (outside the repository):

1. Cloudflare dashboard › R2 › Manage API tokens: a token with **Object Read &
   Write** on the bucket behind `updates.wovol.com`.
2. `aws configure --profile ramosus-r2`: the token's Access Key ID and Secret,
   region `auto`.
3. `~/.config/ramosus/release.json`:
   ```json
   {"vendor_root": "/Volumes/Development/ramosus-verify/root78",
    "endpoint": "https://<account id>.r2.cloudflarestorage.com",
    "bucket": "<bucket name>", "aws_profile": "ramosus-r2"}
   ```

## Checking it locally

```bash
RAMOSUS_SIGN_IDENTITY="Developer ID Application: NAME (TEAMID)" \
  python3 mac/tests/updater/make_test_update.py /tmp/ramosus-upd
python3 mac/tests/updater/check_updater.py /tmp/ramosus-upd
```

Sparkle installs an update only if it is signed with the **same certificate**
as the running app. Ad-hoc signatures never match one another, so an
ad-hoc-signed test update is refused by design. Sparkle's own message is
"Code signature of new version doesn't match the old version". The real check
therefore signs both copies with your Developer ID, through
`mac/release/sign.sh`, as a release is signed (`security find-identity -v -p
codesigning` lists the name).

The first command builds a throwaway test key (openssl, never the Keychain),
an "old" app pointed at `http://127.0.0.1:8765/`, and a "new" one, version +1,
zipped and signed into an appcast. The second serves that feed, runs the old
app on an isolated profile, chooses **Check for Updates…** through
accessibility, presses Sparkle's Install buttons, and checks that the app on
disk is now the new version and still signed.

The test launch passes `--ramosus-updater-test-no-relaunch`. Sparkle's
relaunch drops the command line, so the relaunched app would open the default
profile.
