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
#
# Passkeys saved on this Mac (iCloud Keychain) need Apple's managed entitlement
# com.apple.developer.web-browser.public-key-credential. Once Apple approves it,
# download the Developer ID provisioning profile for com.wovol.ramosus and set
#   RAMOSUS_PROVISION_PROFILE=/path/to/Ramosus.provisionprofile
# The profile is checked (mac/release/provision.py), embedded as
# Contents/embedded.provisionprofile, and the app is signed with the passkey
# entitlements. Without the variable nothing changes.
set -euo pipefail
_here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
app="${1:?usage: sign.sh <Ramosus.app>}"
id="${RAMOSUS_SIGN_IDENTITY:?set RAMOSUS_SIGN_IDENTITY (use - for ad-hoc)}"
[ -d "$app" ] || { echo "no such app: $app" >&2; exit 1; }
ent="$_here/entitlements"
fw="$app/Contents/Frameworks/Ramosus Framework.framework"
opts=(--force --sign "$id" --options runtime)
if [ "$id" != "-" ]; then opts+=(--timestamp); else echo "NOTE: ad-hoc identity; result is NOT distributable or notarizable." >&2; fi

# Ad-hoc signatures carry no Team ID, so Hardened Runtime library validation
# would refuse to load our own framework. For ad-hoc local tests only, add
# disable-library-validation to copies of the entitlements. A Developer ID
# build shares one Team ID and never uses this.
if [ "$id" = "-" ]; then
  tmp="$(mktemp -d)"
  for n in app helper-jit helper-cdm; do
    cp "$ent/$n.plist" "$tmp/$n.plist"
    [ "$n" = helper-cdm ] || /usr/libexec/PlistBuddy -c "Add :com.apple.security.cs.disable-library-validation bool true" "$tmp/$n.plist"
  done
  ent="$tmp"
fi

app_ent="$ent/app.plist"
profile="${RAMOSUS_PROVISION_PROFILE:-}"
if [ -n "$profile" ]; then
  [ -f "$profile" ] || { echo "no such provisioning profile: $profile" >&2; exit 1; }
  bundle_id=$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$app/Contents/Info.plist")
  ptmp="$(mktemp -d)"
  python3 "$_here/provision.py" entitlements --profile "$profile" \
    --base "$ent/app.plist" --bundle-id "$bundle_id" --identity "$id" \
    --out "$ptmp/app.plist"
  app_ent="$ptmp/app.plist"
fi

sign() { /usr/bin/codesign "${opts[@]}" "$@"; }

# 1. Loose Mach-O libraries in the framework.
while IFS= read -r -d '' lib; do sign "$lib"; done < <(find "$fw/Versions/Current/Libraries" -type f -name '*.dylib' -print0)
# 2. Helper apps (renderer/GPU need allow-jit; the CDM helper alone may load a
#    library of another team, Google's Widevine; the others need none).
while IFS= read -r -d '' h; do
  case "$h" in
    *"Renderer).app"|*"GPU).app") sign --entitlements "$ent/helper-jit.plist" "$h" ;;
    *"(CDM).app") sign --entitlements "$ent/helper-cdm.plist" "$h" ;;
    *) if [ "$id" = "-" ]; then sign --entitlements "$ent/helper-jit.plist" "$h"; else sign "$h"; fi ;;
  esac
done < <(find "$fw/Versions/Current/Helpers" -maxdepth 1 -name '*.app' -print0)
# 2b. Loose helper executables (crashpad handler, app_mode_loader, ...): notarization rejects unsigned ones.
while IFS= read -r -d '' x; do
  /usr/bin/file -b "$x" | grep -q 'Mach-O' && sign "$x"
done < <(find "$fw/Versions/Current/Helpers" -maxdepth 1 -type f -print0)
# 2c. Sparkle (in-app updates): its XPC services, Autoupdate and Updater.app
#     before the framework itself; the Downloader service keeps its
#     entitlements.
sp="$app/Contents/Frameworks/Sparkle.framework/Versions/B"
if [ -d "$sp" ]; then
  for x in "$sp"/XPCServices/*.xpc; do
    [ -d "$x" ] || continue
    case "$x" in
      *Downloader.xpc) sign --preserve-metadata=entitlements "$x" ;;
      *) sign "$x" ;;
    esac
  done
  [ -f "$sp/Autoupdate" ] && sign "$sp/Autoupdate"
  [ -d "$sp/Updater.app" ] && sign "$sp/Updater.app"
fi
# 3. Any other embedded frameworks, then ours, then the app.
while IFS= read -r -d '' f; do [ "$f" = "$fw" ] || sign "$f"; done < <(find "$app/Contents/Frameworks" -maxdepth 1 -name '*.framework' -print0)
sign "$fw"
# The profile goes in before the app's own signature seals Contents/.
if [ -n "$profile" ]; then
  cp "$profile" "$app/Contents/embedded.provisionprofile"
fi
sign --entitlements "$app_ent" "$app"
echo "signed: $app (identity: $id)"
