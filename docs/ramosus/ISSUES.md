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
