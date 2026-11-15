#!/bin/bash
# Sign Ramosus.app inside-out with Hardened Runtime and the entitlements
# Chromium's open-source build uses (JIT for renderer/GPU helpers only).
#
#   mac/release/sign.sh <Ramosus.app>            # identity from RAMOSUS_SIGN_IDENTITY
#   RAMOSUS_SIGN_IDENTITY=- mac/release/sign.sh X.app   # ad-hoc + hardened runtime (local test only)
#
# RAMOSUS_SIGN_IDENTITY is a certificate name or SHA-1 from
# `security find-identity -v -p codesigning`, e.g. "Developer ID Application: NAME (TEAMID)".
# Nothing secret is read or stored here; the private key stays in the Keychain.
set -euo pipefail
_here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
app="${1:?usage: sign.sh <Ramosus.app>}"
id="${RAMOSUS_SIGN_IDENTITY:?set RAMOSUS_SIGN_IDENTITY (use - for ad-hoc)}"
[ -d "$app" ] || { echo "no such app: $app" >&2; exit 1; }
ent="$_here/entitlements"
fw="$app/Contents/Frameworks/Ramosus Framework.framework"
opts=(--force --sign "$id" --options runtime)
if [ "$id" != "-" ]; then opts+=(--timestamp); else echo "NOTE: ad-hoc identity; result is NOT distributable or notarizable." >&2; fi

sign() { /usr/bin/codesign "${opts[@]}" "$@"; }

# 1. Loose Mach-O libraries in the framework.
while IFS= read -r -d '' lib; do sign "$lib"; done < <(find "$fw/Versions/Current/Libraries" -type f -name '*.dylib' -print0)
# 2. Helper apps (renderer/GPU need allow-jit; the others need none).
while IFS= read -r -d '' h; do
  case "$h" in
    *"(Renderer).app"|*"(GPU).app") sign --entitlements "$ent/helper-jit.plist" "$h" ;;
    *) sign "$h" ;;
  esac
done < <(find "$fw/Versions/Current/Helpers" -maxdepth 1 -name '*.app' -print0)
# 3. Any other embedded frameworks, then ours, then the app.
while IFS= read -r -d '' f; do [ "$f" = "$fw" ] || sign "$f"; done < <(find "$app/Contents/Frameworks" -maxdepth 1 -name '*.framework' -print0)
sign "$fw"
sign --entitlements "$ent/app.plist" "$app"
echo "signed: $app (identity: $id)"
