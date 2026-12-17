# Open issues (local)

GitHub Issues are disabled on WhiteStoneTak/ramosus; until the owner enables
them, open items are tracked here.

## STUDIO-AI-1 — AI-assisted diagnoses in Why Inspector (deferred)

- **Status:** deferred — not to be built until the owner approves (same rule as D-16 for the LLM layers).
- **What:** STUDIO_SPEC.md §5.2 — after the rule-based diagnoses (overflow, z-index, centering, unclickable, CSS not applying), problems the rules cannot decide would be explained with a language model.
- **Open questions for approval:** local model (Ollama) or a hosted API; what page data may leave the device (DOM snippets, computed styles, screenshots — none of it by default); how the user turns it on per Space or per tab; how answers are marked as guesses.
- **Until then:** the Why Inspector shows only rule-based results, and says "no rule matched" when none does.

## ICLOUD-1 — iCloud Passwords can't reach its helper (needs Apple)

- **Status:** open — requested from Apple (PR apple/password-manager-resources#1977, opened 2026-12-15 with the owner's approval; template check passed). Then wait for a macOS update that ships the new list.
- **Symptom (owner, 2026-12-15):** the iCloud Passwords extension says "iCloud Passwords couldn't connect to a helper application on your Mac… using a supported web browser."
- **Cause (public sources, see AGENT_STATE checkpoint 54):** the extension talks to the native messaging host `com.apple.passwordmanager`, a helper inside macOS. Since macOS 15.5 that helper only answers browsers listed in `apple/password-manager-resources` → `quirks/web-browser-extension-distribution-information.json` (bundle id, code signing id, team id), enforced by launch constraints shipped with macOS. Ramosus (`com.wovol.ramosus`, team `RLGU65PCTU`) is not listed.
- **Done in Ramosus:** `ramosus_native_hosts.cc` writes the host manifest into Ramosus's own `NativeMessagingHosts` folder once per launch (only if the helper exists and no manifest is there; never overwrites), so the extension finds the helper as soon as Apple allows Ramosus.
- **Request:** https://github.com/apple/password-manager-resources/pull/1977 — entry `com.wovol.ramosus` / `com.wovol.ramosus` / `RLGU65PCTU`, Chrome Web Store, extensions in `Application Support/Ramosus/Default/Extensions`; signing taken from the public r2 download (notarized Developer ID, zip SHA-256 08eceda2…dc00). Fork branch `WhiteStoneTak/password-manager-resources:add-ramosus`.
- **Check when it lands:** `codesign -d -vvvv /System/Cryptexes/App/System/Library/CoreServices/PasswordManagerBrowserExtensionHelper.app/Contents/MacOS/PasswordManagerBrowserExtensionHelper` → Launch Constraints should list `com.wovol.ramosus`. Answer reviewer questions on the PR. Never work around it by impersonating another browser's signature.

## STORE-DOWNGRADE-1 — an older build sets the workspace store aside

- **Status:** fixed in code 2026-12-16 (not in a release yet): `OpenResult::kNewerVersion` leaves the file as it is and runs the store in memory for that session; unit test `TestNewerVersionLeftAlone` in `ramosus_workspace_store_tests` PASS. Releases 1–3 still have the old behaviour.
- **What happens:** `WorkspaceStore::Open` treats a store with a newer compatible version like a damaged file: it moves it to `Ramosus Workspace.db.corrupt-<seconds>` and creates an empty one. Nothing is deleted, but after a rollback the user's Activities, Later, Archive and Rewind are gone from view, and upgrading again opens the new empty store, not the kept one.
- **Fix to make:** return a distinct result for "newer version" and run without the store (in memory, read-only UI) instead of moving the file; keep the move only for real corruption. Add a unit test in `ramosus_workspace_store_tests`.

## PEEK-159-HELPERS — a peeked page has no per-tab helpers on Chromium 159

- **Status:** checked in the real app 2026-12-17 (e2e `test_peek_page_gets_no_permission_until_promoted` PASS): no prompt and nothing granted in Peek, no crash; after Open as Tab the prompt appears and Never allow delivers `denied`. Kept open as a behaviour change from 157 (157 prompted in Peek); `alert()` in Peek not checked.
- **What changed:** Chromium 159 removed `TabHelpers::AttachTabHelpers` (and Link Preview's `PreviewTab`, which Peek borrowed). Per-tab helpers are now created by `TabFeatures::Init` when a page becomes a tab. Peek's page is not a tab, so until it is promoted ("Open as tab", docking) it has none.
- **Effect (from source, not yet seen in the app):** no permission prompt in Peek; `PermissionContextBase` answers ASK when there is no `PermissionRequestManager`, so nothing is granted. Also no autofill/passwords, translate, find-in-page helpers or zoom controller in Peek. Promoting the page creates all of them.
- **To check in the real app:** a page opens and navigates in Peek; a permission request from it is not granted and nothing crashes; `alert()` in Peek; promote to a tab, then the permission prompt works.
- **Possible follow-up:** attach a short, safe list of helpers (content settings, zoom) in `PeekView::Open` if the check shows a page that misbehaves.

## CHECK-SEVERITY-1 — non-fatal Chromium checks crash Ramosus builds

- **Status:** fixed on `build/chromium-159` 2026-12-17 (patch `mac/patches/after-linux/0021-ramosus-not-fatal-checks-as-official.patch`); releases 1–3 (157) still have the old behaviour.
- **Cause:** Ramosus builds use `is_official_build=false`. There, `base/check.cc` makes `DUMP_WILL_BE_CHECK` and `CHECK(..., base::NotFatalUntil::Mxxx)` fatal; in Chrome's official builds they only log. Chromium 159 turned a `Label` DCHECK (subpixel text must sit on an opaque layer) into `CHECK(..., NotFatalUntil::M163)`, and every Ramosus page sheet (Space name dialog, import preview, folders…) crashed the browser on open. Seen in the real app: `FATAL:ui/views/controls/label.cc:1009`, 14 of 30 e2e tests failed (16/30 passed).
- **Fix:** patch 0021 gives release builds (DCHECK off) official-build severity, an ERROR in the log; real `CHECK`s without a milestone stay fatal. The e2e runner fails a test whose browser log has `Check failed`, so such paths are still found. Root cause in Ramosus: page sheets paint to a transparent layer; `ramosus_overlay.cc` now turns off subpixel text for every label in a sheet (`SheetHost`).
- **Releases 1–3:** the same code is there (`root78/base/check.cc`), so any such check a user reaches crashes the browser. Not known to be reached on 157 (24/24 e2e there).

## STRINGS-MORI-1 — component strings still say "Mori"

- **Status:** fixed on `build/chromium-159` 2026-12-17 (`linux/tools/product_strings.py`, `mac/tools/rebrand.py`); releases 1–4 have it.
- **Cause:** patch 0023 wrote "Mori" into Chromium's strings; `rebrand.py` renamed it to "Ramosus" only under `chrome/app`. 29 `components/*.grdp`/`.grd` files kept "Mori": autofill and password prompts, page info, security interstitials, policy, permissions and others.
- **Seen in release 4:** `en.lproj/locale.pak` of the shipped app contains "This page has been blocked by Mori", "Allow Mori to access the network", "Mori is made possible by" (grep, 2026-12-17).
- **Fix:** strings now get the product name by rule (`docs/ramosus/ENGINE_UPDATES.md`), and `rebrand.py` also renames `components/`. Verified on the 159 tree: no `components/*.grd*` file has the word "Mori"; the rest is byte-identical to the old result. Ships with the next build (release 5); not yet checked in the running app.

