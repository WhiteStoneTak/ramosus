# Ramosus Shields: plan (ad and tracker blocking built into the browser)

Status: **plan, not started** (2026-12-21). Owner request: "reverse engineer
Brave. Plan first and integrate to this browser."

## Approach: read Brave's source, don't reverse engineer the binary

Brave's browser code (brave-core) and its blocking engine (adblock-rust) are
open source under MPL-2.0. Reading the source gives the exact design and a
clear licence; decompiling Brave.app (e.g. with REA, github.com/morluto/rea,
which needs Hopper/Ghidra/IDA) would give less, less reliably. REA is not used.
Nothing of Brave's beyond MPL-2.0 code we may reuse is copied; Brave's names,
icons, component IDs and update servers are not used.

## How Brave Shields works (read in brave-core `master`, 2026-12-21)

| Layer | Brave's implementation | Source |
| --- | --- | --- |
| Engine | adblock-rust 0.13 (Rust, MPL-2.0) behind a cxx bridge `adblock-cxx`; one `AdBlockEngineWrapper` on a dedicated sequence (`base::SequenceBound`); engines compiled on the client from plain lists and cached as serialized DAT files in the profile; rules in FlatBuffers (Brave: ~45 MB less memory, 2026) | `components/brave_shields/core/common/adblock/rs/`, `core/browser/ad_block_engine*.h`, `ad_block_dat_cache_manager.h` |
| Network | A proxying URLLoaderFactory (copy of WebRequest's) installed in `WillCreateURLLoaderFactory`; each subresource request (URL, initiator, resource type, method) is checked asynchronously on the engine sequence; a match fails with `ERR_BLOCKED_BY_CLIENT` (optionally collapsing the element), a `redirect` match is answered with a local stub `200 OK` (scriptlet/resource) without touching the network, `$removeparam` rewrites GET URLs; main frames go through a NavigationThrottle; optional CNAME uncloaking | `browser/net/brave_proxying_url_loader_factory.*`, `brave_ad_block_tp_network_delegate_helper.cc`, `content/browser/adblock_stub_response.cc` |
| Cosmetic | A RenderFrameObserver asks the browser for the page's resources at ReadyToCommitNavigation, applies them at document start from an isolated world: scriptlets (as a `<script>` in the page), site-specific hide selectors (user-origin stylesheet), procedural filters; generic class/id rules via a throttled MutationObserver that asks the engine for matching selectors, with first-party/text safeguards | `components/cosmetic_filters/renderer/*`, `resources/data/content_cosmetic.ts` |
| Resources | `resources.json`: uBO's web-accessible resources, redirect resources and builtin scriptlets (GPL-3.0) + Brave's adblock-resources (MPL-2.0) | brave-core-crx-packager `lib/adBlockRustUtils.js` |
| Lists | Component updater with Brave-signed CRXs; default-on: uBO filters/unbreak/quick-fixes/privacy, EasyList, EasyPrivacy, URLhaus, Brave unbreak/specific; regional lists optional | `brave/adblock-resources/filter_lists/list_catalog.json` |
| Exceptions | Per-site "Shields down", ad/cosmetic control types; blocked events counted per tab and shown in DevTools | `core/browser/brave_shields_utils.h` |
| YouTube | Aggressive blocking forced for youtube.com initiators; Brave-authored YouTube fix scriptlets | network helper; adblock-resources |

## What Ramosus has today

No blocking at all. Chromium 159's own `components/subresource_filter` can
block by URL from an indexed EasyList-style ruleset, but only URL rules: no
scriptlets, no redirect stubs, no cosmetic or generic filtering, and its
activation hangs off Safe Browsing, which ungoogled-chromium removes. It would
not match Brave on YouTube-class sites. **Decision: adblock-rust**, the engine
Brave ships, linked through Chromium's own Rust toolchain.

Chromium 159 already vendors most of adblock-rust's dependencies (regex,
bitflags 2, itertools 0.14, serde/serde_json, memchr 2, base64 0.23, cxx).
Missing, to vendor under `third_party/rust/chromium_crates_io` (gnrt):
`percent-encoding`, `idna` (+ `idna_adapter`), `seahash`, `rustc-hash`,
`arrayvec`, `flatbuffers`, `thiserror` 1.x. The `addr`/`psl` crates are avoided
by turning off `embedded-domain-resolver` and giving the engine Chromium's
registry-controlled-domains (eTLD+1) through `set_domain_resolver`.

## Design (the four layers)

1. **Matching engine** — `ramosus_shields` Rust static library (cxx bridge,
   our own MPL-2.0-compatible wrapper, no C++ exceptions: results in structs)
   + C++ `ShieldsEngine` on one `SequenceBound` task runner. Engine built from
   lists off the UI thread at startup; serialized to the profile and reloaded
   from it on the next launch (fast start). FlatBuffers format as upstream.
2. **Intervention, staged** — Block → Neutralize → Hide:
   - Network: a URLLoaderFactory proxy for subresources (patch to
     `ChromeContentBrowserClient::WillCreateURLLoaderFactory`), async check;
     block with `ERR_BLOCKED_BY_CLIENT`, redirect matches answered by local
     stub resources; main-frame document rules via a NavigationThrottle.
   - Scriptlets and site-specific hide selectors at document start through a
     RenderFrameObserver in an isolated world (new patch in `chrome/renderer`).
   - Generic cosmetic rules via a throttled MutationObserver, with Brave's
     safeguards (unhide first-party/text-heavy elements).
3. **Update pipeline** — Ramosus does not get Brave's components. Lists are
   fetched by the browser from their upstream URLs (EasyList, EasyPrivacy,
   uBO filters/unbreak/quick-fixes/privacy, URLhaus) at most once a day, each
   checked (size bounds, parses, rule count within ±50% of the last good one)
   before an engine is rebuilt; the last good engine is kept for rollback.
   A snapshot of the lists ships in the app so a fresh install blocks from the
   first page. Later: Ramosus-signed list bundles on updates.wovol.com (same
   EdDSA key discipline as Sparkle) instead of direct upstream fetches.
4. **Isolation and exceptions** — Shields on by default; per-site off switch
   (content-settings based, like Brave) in the page menu / site popover;
   blocked count per tab; "what was blocked" list for the current page
   (diagnostics, never sent anywhere); a clear "Shields off for this site"
   when a login or video breaks.

Privacy: list fetches carry no identifiers, go only to the list hosts named in
Settings, and can be turned off (then the shipped snapshot is used).
Security: the engine runs in the browser process on its own sequence; it
never weakens the sandbox or site isolation; parsing untrusted lists happens
in Rust; a CHECK-free failure path (a bad list leaves the last good engine).

## Phases and gates

| Phase | Work | Done when |
| --- | --- | --- |
| S0 | Vendor adblock-rust 0.13.11 + 7 missing crates with gnrt; `ramosus_shields` Rust/cxx target; C++ unit test over a synthetic list | builds in out/Tests, unit tests pass |
| S1 | Network blocking + stub redirects + per-site off + blocked count; bundled list snapshot | local fixture pages: ad URLs blocked, page works, off switch works |
| S2 | Cosmetic: scriptlets, hide selectors, generic MutationObserver path | fixture pages: hidden elements, scriptlet runs before page scripts |
| S3 | List updater with checks and rollback; Settings page (lists, on/off) | update and rollback exercised on local fixtures |
| S4 | Measurement: memory, per-request time, Speedometer with Shields on, idle cost; real sites by the owner (YouTube etc.) | numbers in PERFORMANCE.md; owner's real-site check |

Each new or changed patch means a fresh vendor tree and a full rebuild
(hours); S0–S2's patches are written together to need one.

## Licences

- adblock-rust and any brave-core code we adapt: MPL-2.0 (file-level
  copyleft: those files stay MPL-2.0 with their headers, sources public in
  this repository; Ramosus's own files keep their licence).
- EasyList/EasyPrivacy: GPLv3 or CC BY-SA 3.0 (attribution "The EasyList
  authors"); uBO lists and uBO scriptlets/resources: GPL-3.0. Shipped as
  separate data files with their licences in THIRD_PARTY_NOTICES.md and
  chrome://credits.
- Vendored crates: their own licences (MIT/Apache-2.0), listed as Chromium
  does.

## Needs the owner before it starts

- Downloads: adblock-rust 0.13.11 source and the 7 crates (crates.io, about
  2 MB), filter lists (easylist.to, github.com/uBlockOrigin/uAssets, URLhaus;
  about 10 MB), uBO resources/scriptlets (github.com/gorhill/uBlock, GPL-3.0).
- Shipping GPL-3.0 list data and scriptlets inside the app.
- Default on, and which lists are on by default.
- The machine time: one fresh vendor tree + full rebuild per patch round.

## Status (2026-12-21)

The owner approved the plan as written ("計画どおり始めて": the downloads,
GPL list data and scriptlets in the app, default on, Brave's default lists).

| Phase | State | Evidence |
| --- | --- | --- |
| S0 | Done (57e7d8e) | adblock-rust 0.13.11 and 14 crates in `linux/shields/vendor` (more than the 7 planned: Chromium's regex, aho-corasick and bitflags builds could not be reused); `ramosus_shields_engine_tests` |
| S1 | Done (3b4012d) | network blocking, uBO stand-ins, per-site off (tab menu, command bar), Settings section; `shields_check.py` |
| S2 | Done (3b4012d) | site selectors, generic class/id rules, generichide, scriptlets at document start (patch 0026: Blink forbids script in DidCreateDocumentElement) |
| S3 | Done (f509f49) | daily updates, checks, trial engine, rollback; `shields_check.py` update and rollback phases |
| S4 | Partly | engine: 177k rules compile in 76 ms, cache loads in 1 ms, ~4 µs per check (`ramosus_shields_engine_tests` with `RAMOSUS_SHIELDS_SNAPSHOT`); memory: browser process +13 MB with Shields on, renderer unchanged (two headless runs); Speedometer with Shields on and idle cost not measured; real sites (YouTube) for the owner |

Patches: 0025 (the hooks) and 0026 (document start) were appended to the
verification tree with `append-after-linux-patches.py`, so no fresh vendor
tree was needed.

How to check it:

```
python3 mac/tools/fetch_shields_lists.py          # RAMOSUS_VENDOR_ROOT set
bash mac/build.sh                                  # embeds the lists
python3 mac/tests/shields/shields_check.py out/Default/Ramosus.app
RAMOSUS_SHIELDS_SNAPSHOT=<vendor>/../shields/current out/Tests/ramosus_shields_engine_tests
```

`shields_check.py` runs a headless instance with its own profile; every host
resolves to a synthetic local HTTPS server, so nothing leaves the machine.

Known gaps:

- Procedural cosmetic filters (`:has-text()`, `:upward()` and the like) are
  not applied; Brave runs them in its content script. Brave's safeguard that
  unhides first-party elements a generic rule caught is not built either.
- Lists are not signed: they come over HTTPS from their publishers and must
  pass the checks above. Brave ships them as signed component-updater CRXs.
- Scriptlets and stand-ins update only with the app (resources.json is
  bundled); a list rule naming a newer scriptlet does nothing until then.
- A URL with a non-default port escapes `||host/path` rules (blocked only by
  broader ones); ordinary sites do not use one.
- The blocked count shows only in the tab menu's Shields item; there is no
  toolbar badge or per-page "what was blocked" list yet
  (`ShieldsBlockedUrls` keeps the last 200 for one).
- Only the development build (out/Default) has been built and checked; the
  Release build and a signed package have not.
