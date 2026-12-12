# Ramosus — Release-readiness report (macOS arm64)

Date: 2026-11-15. Status of the three claims in PRD §8:

| Claim | Status |
| --- | --- |
| Development prototype | **Yes** — builds, launches, isolated-profile browsing works |
| Feature-complete macOS beta candidate | **Not claimed** — see "Beta gaps"; P0 items mostly pass, several P1 items are partial |
| Public-release-ready | **No** — blocked by the engine baseline, signing/notarization, and owner approval |

## Security baseline (F-10) — BLOCKER for public release

- Built engine: Chromium **157.0.8103.38** with ungoogled-chromium core **157.0.8103.38-1** (`de09e0c`).
- Chrome Releases announced Stable **157.0.8103.50/.51** (2026-11-09) and **157.0.8103.78/.79** (2026-11-11), and
  ungoogled-chromium already tags `157.0.8103.50-1` and `157.0.8103.78-1`. The pinned build is therefore **behind two stable
  updates**. I could not retrieve those releases' CVE lists, so *which* fixes are missing is **unverified**; assume the gap
  includes security fixes until the "Security Fixes" sections are read.
- Upgrade path (tracked, not done): change `windows/chromium.json` and `mac/vendor.json` to `157.0.8103.78`/`-1`, run
  `mac/fetch.sh` into a fresh tree (the 59 Mori patches, the wrapper series and `ramosus-0001` must be re-checked against the
  newer sources), rebuild, rerun `mac/tests/e2e/run.py` and the unit tests. `mac/fetch.sh` makes this a scripted change;
  `windows/chromium.json` is shared with the Windows build, so that platform needs its own check.
- Build state: sandbox flags present on all helper processes (`test_launch_is_isolated_and_sandboxed`); the effectiveness of the
  seatbelt sandbox was not independently tested. Crashpad's handler is disabled (no crash upload; also no local crash reports).
- Not verified: Safe Browsing is compiled out (ungoogled); certificate revocation / component updater behaviour; an in-app updater
  now exists (Sparkle 2.10.1, `docs/ramosus/UPDATER.md`) but is off until the owner sets the signing key and the HTTPS feed; until then users would not receive fixes automatically.
- Other third-party code: LLVM/Rust toolchains are Chromium's own prebuilt for this revision; Node v24.12.0 (sha512-pinned);
  TypeScript 7.0.2 from Homebrew with local `lib.dom.d.ts` adjustments (build-time only, not shipped).

## Privacy (F-10)

Verified by test (`test_privacy`): no remote TCP/UDP peers at idle or while typing in the command bar; downloads stay where the
profile says; a location prompt is shown and denial is honoured; cookies are isolated per site.
Changed vs Mori: search suggestions are **off by default** (`mac/patches/after-linux/0002`); Mori had them on.
The Assistant (Codex CLI) was removed on 2026-11-18 (`docs/ramosus/FILM_CHROME.md`).
Still to verify/decide (not done): Sync
(`ramosus_sync*`, Tailscale server) must stay opt-in with no default traffic — only the "no remote connections" idle test covers
this indirectly. Web Store integration (`ramosus_web_store`) can reach the Chrome Web Store when the user opens it.
The default search engine is DuckDuckGo (a user-initiated search sends the query there).

## Signing / distribution — OWNER ACTION

Status (2026-11-16): the owner installed `Developer ID Application: Takumi Shiraishi (RLGU65PCTU)`. `dist/signed/Ramosus.app` is **Developer ID signed**
with Hardened Runtime and a secure timestamp (`mac/release/sign.sh`; `verify.sh --expect-developer-id`: signature, runtime, identifiers, authority, timestamp PASS).
It is **not notarized**: `spctl` reports "Unnotarized Developer ID" and no ticket is stapled, so Gatekeeper still rejects it. Signed DMG/ZIP are in
`dist/signed-out/` (checksums in the `.sha256` file). The `ramosus-notary` notarytool profile now exists and the dry run passes, but nothing has been uploaded (awaiting owner approval).
Still needed from the owner: approval of the first `RAMOSUS_NOTARY_PROFILE=ramosus-notary mac/release/notarize.sh --submit`,
an update-channel decision, and name/trademark clearance for "Ramosus". Full E2E on the signed build: 24/24 PASS (AGENT_STATE Checkpoint 7).

## Licensing

Mori (MIT) notices are preserved (`LICENSE`, `THIRD_PARTY_NOTICES.md` untouched; Mori's legacy artwork under `mac/assets/AppIcon.*`
and `mori-mark.svg` kept for the other platforms). Chromium (BSD-3), ungoogled-chromium (BSD-3), and bundled third-party
components retain their notices inside the app bundle's resources as built by Chromium (`chrome://credits` content). The Ramosus
icon (`mac/assets/Ramosus.svg`) and the new-tab mark are original. No Arc assets or names are used; the importer reads a user-provided
Arc export read-only. **Not done:** a full redistribution audit of the packaged binary (e.g. proprietary codecs flags
`proprietary_codecs=true`, `ffmpeg_branding=Chrome` carry patent-licensing implications for distribution).

## Beta gaps (honest list)

- Drag-and-drop of tabs/folders and nested-folder editing are not runtime-tested (A07).
- History and bookmarks UIs not runtime-tested (A10). Extensions/Web Store compatibility not claimed.
- Two windows on one profile share the Space store: last switch wins (documented limitation).
- Dock/Finder/About screenshots, coexistence with an installed Mori, and a VoiceOver walkthrough were not done (A12, F-09).
- Keyboard shortcuts bound to physical keys (Cmd+[ / Cmd+]) differ on non-ANSI layouts; e2e uses toolbar buttons instead.
- One e2e test (`test_keyboard_switching`) failed once in ~14 runs (timing); no root cause found.
- Reproducibility: a fresh tree from `mac/fetch.sh` + `mac/build.sh --setup-only` reaches `gn gen`; a second *full compile* from that
  fresh tree was not run.
- Linux/Windows builds share `linux/ramosus`; they were not built after the Ramosus string/Spaces changes (Windows/Linux tests
  edited for renamed strings but not run).
