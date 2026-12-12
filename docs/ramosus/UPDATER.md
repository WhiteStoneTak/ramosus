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

1. **Signing key, once.** Run Sparkle's `bin/generate_keys` (from
   `mac/fetch-sparkle.sh`'s folder). The private key goes into your login
   Keychain. Put the printed public key in `mac/updates.json` →
   `public_ed_key`. Back the key up with `generate_keys -x <file>` somewhere
   safe. If it's lost, existing installs can no longer be updated.
2. **Host, once.** Choose an HTTPS location for `appcast.xml` and the archives
   (your own domain, or object storage with a CDN). Put the appcast URL in
   `mac/updates.json` → `feed_url`.
3. **Each release.**
   1. Bump the version.
   2. Build, then sign with your Developer ID (`RAMOSUS_SIGN_IDENTITY=… mac/package.sh`).
   3. Notarize and staple (`mac/release/notarize.sh`).
   4. Zip the app (`ditto -c -k --sequesterRsrc --keepParent Ramosus.app Ramosus-<v>.zip`).
   5. Sign the zip with `bin/sign_update Ramosus-<v>.zip`, or let `bin/generate_appcast <folder>` write the appcast.
   6. Upload the zip and `appcast.xml`.

   Every release must be signed with the same Developer ID, and its archive
   with the same EdDSA key.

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
