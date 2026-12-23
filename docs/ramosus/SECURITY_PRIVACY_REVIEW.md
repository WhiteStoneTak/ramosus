# Security and privacy review (A15, R02, R07)

Date: 2026-12-16. Reviewed: code at f112ec6 (branch feat/material-welcome) and the
shipped app `dist/Ramosus.app` (release 3, CFBundleVersion 8103.78.3, Chromium
157.0.8103.78). Each section separates what was checked from what was not.

## A15 — no test data or user data in what we ship

Checked:
- **App bundle** (576 files): no `/Users/takumi`, owner e-mail, "takumi",
  `/Volumes/Development`, private-key headers, AWS key ids, `ramosus-arc-trial`
  (the folder holding the owner's real Arc data) or the synthetic test extension's
  name (`grep -a` over every file).
- **Tracked repo files**: no owner e-mail, home path, private keys, AWS/GitHub/API
  key patterns, or browser profile files (Cookies, Login Data, Local State,
  StorableSidebar, *.db/*.log). The only hit, `aws_secret_access_key` in
  `mac/tests/test_ship_release.py`, is a test asserting that word never appears in
  release commands.
- **Git history** (all refs, `git log -S`): no home path, owner e-mail or
  private-key header was ever committed.
- **Logs**: Ramosus code has 9 `LOG()` calls. None prints a URL, page title or
  typed text: database errors, sync errors, and page/Activity ids with flags behind
  the test-only `--ramosus-workspace-log` switch.
- **Test profiles**: real-app scripts all use a fresh `--user-data-dir`,
  `--use-mock-keychain`, synthetic pages on 127.0.0.1 and synthetic import files.

Not checked:
- Compressed resources inside `resources.pak` (gzip/brotli) are not covered by a
  plain `grep -a`.
- Screenshots in `docs/ramosus/evidence/` (16 MB) were not re-read one by one; all
  were taken window-only from isolated test profiles.

Result: PASS (with the two limits above).

## R02 — sandbox, permissions, certificates

Checked (static):
- **Entitlements** of the notarized app: the main app asks only for user-facing
  device access (camera, microphone, location, photos, Bluetooth, USB, print), which
  macOS still gates with its own prompts. GPU and renderer helpers have
  `cs.allow-jit` only (as Chrome's do). No helper has `disable-library-validation`,
  `get-task-allow` or `allow-unsigned-executable-memory`. Hardened Runtime is on
  for every bundle (`verify.sh --expect-developer-id`, release 3).
- **Ramosus patches** (80 files: `linux/patches`, `mac/patches/after-linux`, the
  157 port): none adds `--no-sandbox`, turns off site isolation or web security,
  touches the certificate verifier, SSL interstitial logic or permission
  decisions. The only patched files with "certificate", "ssl" or "permission" in
  their name are string tables (`0023-ramosus-name-in-strings.patch`: the product
  name in messages).
- **Ramosus code** never grants a content setting or permission itself (no
  `CONTENT_SETTING_ALLOW`, `PermissionDecision::kGrant`) and adds no command-line
  switches that weaken security.

Checked earlier at run time: A02 (sandbox flags intact on the launched app) and
A10 (a location prompt appears and "Never allow" delivers `denied`).

Not checked:
- No run of `chrome://sandbox` on release 3, no visit to an invalid-certificate
  test page, no threat-model write-up. These need the real app (paused while the
  owner uses the Mac).

Result: PARTIAL.

## R07 — network services and user choice

What Ramosus itself connects to (from code, `mac/updates.json` and Info.plist):

| Service | When | Default | User control |
| --- | --- | --- | --- |
| Update check: `https://updates.wovol.com/ramosus/appcast.xml` (Sparkle 2.10.1) | Automatic checks only after the user says yes to Sparkle's question on the second launch (no `SUEnableAutomaticChecks` in Info.plist; Sparkle's documented default). "Check for Updates…" checks at once | Asks first. No system profile sent (`sendsSystemProfile` never set; Info.plist has no `SUEnableSystemProfiling`) | Settings switch for automatic checks |
| Search engine (Google by default; Bing, DuckDuckGo, Brave, Perplexity) | When the user searches | Typed text is not sent while typing: suggestions off (`after-linux/0002`) | Settings › Search engine, suggestions switch |
| Chrome Web Store (`chromewebstore.google.com`) | When "Get Extensions" is pressed | — | — |
| Extension updates (`clients2.google.com/service/update2/crx`) | Chromium's extension updater checks installed Web Store extensions periodically. Ramosus restores the real store URLs that ungoogled-chromium replaces (`linux/patches/0027-ramosus-web-store.patch`) so extensions install and update | Only with an extension installed | Remove the extension |
| Component updates (`update.googleapis.com`, downloads from Google's hosts) | A minute after start, then every 5 hours; or from `chrome://components` | On since 8154.58.7 (`after-linux/0027`; before that ungoogled-chromium dropped every check). Eight components: CRLSet, PKI Metadata, Certificate Error Assistant, Safety Tips, Crowd Deny, Origin Trials, Zxcvbn, Widevine (proprietary, fetched from Google, not shipped). HTTPS only. Sent: component IDs and versions, browser and macOS version, architecture, memory size, language, server-assigned cohort, random IDs made anew for each check. Not sent: install ID, install date, usage pings, result reports, management state | Settings › Privacy › Browser components |
| Web Store extension updates, second path (`update.googleapis.com`) | With the extension updater's checks | On since 8154.58.7, same limits. Before that, installed Web Store extensions never updated | Remove the extension |
| Shields lists (uBlock Origin, EasyList, EasyPrivacy, URLhaus hosts) | Once a day | On; see `SHIELDS_PLAN.md` | Settings › Privacy › Shields |
| Mori Sync / Workspace Sync | Only with a server the user sets up (their own, e.g. on a tailnet); end-to-end encrypted, the server sees ciphertext | Off (`kRamosusWorkspaceSync` disabled by default; Sync needs setup) | Settings |
| Trails, Reflex | No network: local data only | Off (`kRamosusTrails`, `kRamosusReflex` disabled by default) | Settings |

Chromium underneath is ungoogled-chromium: Google service endpoints are removed or
replaced by its domain substitution. Measured earlier (A10): no remote connections
at idle or while typing in the command bar (`lsof`).

Not checked:
- Whether Chromium fetches search-engine icons, or update checks for installed
  extensions, without a user action. Not re-measured on release 3.
- A privacy notice for users does not exist yet. The table above is the draft.

Result: PARTIAL (review done; user-facing notice and a fresh network capture still
to do).
