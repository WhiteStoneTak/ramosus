# Ramosus macOS release process

Identity: app name `Ramosus`, bundle id **`com.wovol.ramosus`** (helpers `com.wovol.ramosus.helper[.renderer]`,
framework `com.wovol.ramosus.framework`, derived from `MAC_BUNDLE_ID` in Chromium's BRANDING by `mac/tools/rebrand.py`).
Distribution: outside the Mac App Store (Developer ID), e.g. GitHub Releases. Apple Silicon only.

## Four different states — do not conflate
| State | How | Runs on other Macs? |
| --- | --- | --- |
| Ad-hoc signed | `mac/package.sh` (default) | Only with quarantine removed; **not distributable** |
| Developer ID signed + Hardened Runtime | `RAMOSUS_SIGN_IDENTITY="Developer ID Application: …" mac/package.sh` | Gatekeeper still warns until notarized |
| Notarized + stapled | `mac/release/notarize.sh <app> --submit` | Yes, offline-verifiable |
| Public release | owner publishes the DMG/ZIP + checksums | Owner decision |

## Steps
1. Build: `mac/fetch.sh && RAMOSUS_BUILD=release JOBS=… mac/build.sh` (pins in `mac/vendor.json`; the release kind is
   the official ThinLTO + PGO build, see BUILDING.md). Test: unit tests here; the end-to-end tests
   (`mac/tests/e2e/run.py`, about 50 minutes, Mac unlocked and left alone) run on the signed app after step 2 —
   `ship_release.py`'s e2e stage, before anything goes to Apple.
2. Package: `RAMOSUS_BUILD=release mac/package.sh` (ad-hoc) — or with `RAMOSUS_SIGN_IDENTITY` set, signs inside-out via `mac/release/sign.sh`
   (`--options runtime --timestamp`; `allow-jit` only on Renderer/GPU helpers; main app gets the device entitlements in
   `mac/release/entitlements/app.plist`).
3. Verify: `mac/release/verify.sh <app> --expect-developer-id` (identifiers all `com.wovol.ramosus*`, hardened runtime on every bundle,
   Developer ID authority + timestamp, Gatekeeper, stapled ticket).
4. Notarize (needs owner approval to upload): once, the owner stores credentials in their own Keychain:
   `xcrun notarytool store-credentials <profile> --apple-id … --team-id … --password <app-specific password>`;
   then `RAMOSUS_NOTARY_PROFILE=<profile> mac/release/notarize.sh <app> --submit` (without `--submit` it is a dry run).
5. Artifacts: `mac/release/make-dmg.sh <app> dist/release <version>` → DMG, ZIP, `.sha256`. Sign + notarize/staple the DMG too before publishing.
6. Publish: owner only (GitHub Release with checksums). Nothing in this repo publishes or uploads.

## Entitlements (why these)
Chromium's open-source set: `com.apple.security.cs.allow-jit` for the V8 renderer/GPU helpers; device/personal-information
entitlements on the main app so camera/microphone/location/USB prompts work under Hardened Runtime.
**Not used:** `chrome/app/app-entitlements-chrome.plist` (application-identifier, keychain-access-groups, passkey/web-browser
entitlements): those are *restricted* entitlements that require an Apple provisioning profile for `com.wovol.ramosus`.
Consequence: iCloud Keychain passkeys need that profile; `sign.sh` now embeds one when `RAMOSUS_PROVISION_PROFILE` is set (see "Passkeys on this Mac" below).

## Passkeys on this Mac (iCloud Keychain)

Chromium offers the passkeys saved on this Mac only when the app carries Apple's
managed entitlement `com.apple.developer.web-browser.public-key-credential`
(`device/fido/mac/icloud_keychain_sys.mm`, `ProcessHasEntitlement`). Without it
only "another device / QR code" appears. Ad-hoc builds can never have it.

1. Owner: request "macOS Web Browser Public Key Credential" for the App ID
   `com.wovol.ramosus` (submitted 2026-12-13, awaiting Apple).
2. Owner, after approval: in Certificates, IDs & Profiles, enable the capability
   on the explicit App ID and create a **Developer ID** provisioning profile for
   it (regenerate it if it was made before approval). Download it.
3. Sign with it (the profile is checked first; a mismatch stops before anything
   is signed):
   `RAMOSUS_SIGN_IDENTITY="Developer ID Application: … (TEAMID)" RAMOSUS_PROVISION_PROFILE=/path/Ramosus.provisionprofile mac/release/sign.sh Ramosus.app`
4. `mac/release/verify.sh Ramosus.app --expect-developer-id` checks the
   entitlement and that the embedded profile grants it; then notarize.
5. Check by hand on a site with a saved passkey: the sheet offers "this Mac"
   (Touch ID) rather than only QR.

`mac/release/provision.py` adds only `com.apple.application-identifier`,
`com.apple.developer.team-identifier` and the passkey entitlement to
`entitlements/app.plist` (as `chrome/app/app-entitlements-chrome.plist` does);
it refuses expired, development-only, wildcard, wrong-team or non-macOS
profiles. Not verified yet: a real approved profile (none exists until Apple
approves), and whether Sparkle's updates keep the profile (they replace the
whole signed bundle, so they should).

## Bundle-id change impact (`io.github.whitestonetak.ramosus` → `com.wovol.ramosus`)
- Profile dir `~/Library/Application Support/Ramosus`, Keychain item "Ramosus Safe Storage": keyed by the *product name*, unchanged → existing profiles keep working, nothing migrated or deleted.
- Only per-bundle-id macOS state is new: NSUserDefaults domain (`~/Library/Preferences/<id>.plist`: window-frame autosave etc.), TCC permission grants (camera/mic/location re-prompt), default-browser registration, Launch Services record. All are re-created; the old plist (dev test residue) is left in place.
- Historical references to the old id remain only in git history.

## Update strategy (not implemented, nothing enabled)
No auto-updater ships in v1. Recommended path: Sparkle 2 (EdDSA-signed appcast over HTTPS) hosted on `wovol.com` or GitHub Releases, added in a
later change with an owner-generated EdDSA key kept outside the repo; until then updates are manual downloads, and the About page should
link the release page. Chromium security updates must be re-merged (see `mac/vendor.json`) and re-released for every upstream stable security release.

## Owner-only actions / current blockers
- **No `Developer ID Application` certificate is installed on this Mac** (`security find-identity -v -p codesigning` lists only an *Apple Development* identity, which cannot be used for distribution). Create one in Xcode → Settings → Accounts → Manage Certificates → “+ Developer ID Application” (or developer.apple.com), then set `RAMOSUS_SIGN_IDENTITY`.
- Create the notarytool keychain profile (above) and approve the first `--submit`.
- Decide on the update channel and publication.
