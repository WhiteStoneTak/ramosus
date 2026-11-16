#!/bin/bash
# Notarize a Developer-ID-signed Ramosus.app with Apple's notarytool, then staple.
#
#   mac/release/notarize.sh <Ramosus.app> [--submit]
#
# Without --submit this only checks preconditions and prints what would be sent
# (nothing leaves the machine). With --submit the zipped app is uploaded to
# Apple's notary service: do that only with the owner's approval.
# Credentials: a notarytool keychain profile created once by the owner with
#   xcrun notarytool store-credentials "$RAMOSUS_NOTARY_PROFILE" ...
# so no password/API key is ever in this repository or on a command line here.
set -euo pipefail
_here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
app="${1:?usage: notarize.sh <Ramosus.app> [--submit]}"; submit="${2:-}"
"$_here/verify.sh" "$app"   # signature + hardened runtime + identifiers first
info=$(codesign -dvv "$app" 2>&1 || true)
grep -q 'Authority=Developer ID Application' <<<"$info" \
  || { echo "refusing: app is not signed with a Developer ID Application identity" >&2; exit 2; }
profile="${RAMOSUS_NOTARY_PROFILE:-}"
zip="$(mktemp -d)/Ramosus-notarize.zip"
/usr/bin/ditto -c -k --keepParent "$app" "$zip"
echo "prepared $zip ($(du -h "$zip" | cut -f1))"
if [ "$submit" != "--submit" ]; then echo "dry run: pass --submit (and set RAMOSUS_NOTARY_PROFILE) to upload"; exit 0; fi
[ -n "$profile" ] || { echo "set RAMOSUS_NOTARY_PROFILE" >&2; exit 2; }
xcrun notarytool submit "$zip" --keychain-profile "$profile" --wait --output-format json | tee "${zip%.zip}.json"
grep -q '"status" *: *"Accepted"' "${zip%.zip}.json" || { echo "notarization not accepted; fetch the log with: xcrun notarytool log <id> --keychain-profile $profile" >&2; exit 3; }
xcrun stapler staple "$app"
xcrun stapler validate "$app"
spctl --assess --type execute --verbose=2 "$app"
echo "notarized and stapled: $app"
