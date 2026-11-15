#!/bin/bash
# Build a DMG (and ZIP) of a Ramosus.app plus SHA-256 checksums.
#   mac/release/make-dmg.sh <Ramosus.app> <outdir> [version]
# Sign the DMG too when RAMOSUS_SIGN_IDENTITY is a real identity.
set -euo pipefail
app="${1:?usage: make-dmg.sh <Ramosus.app> <outdir> [version]}"; out="${2:?outdir}"; ver="${3:-dev}"
mkdir -p "$out"; arch=arm64
stage="$(mktemp -d)"; /usr/bin/ditto "$app" "$stage/Ramosus.app"; ln -s /Applications "$stage/Applications"
dmg="$out/Ramosus-$ver-$arch.dmg"; zip="$out/Ramosus-$ver-$arch.zip"
[ -e "$dmg" ] && { echo "exists: $dmg (move it first)" >&2; exit 1; }
hdiutil create -volname "Ramosus" -srcfolder "$stage" -fs APFS -format UDZO "$dmg" >/dev/null
/usr/bin/ditto -c -k --keepParent "$app" "$zip"
id="${RAMOSUS_SIGN_IDENTITY:-}"
if [ -n "$id" ] && [ "$id" != "-" ]; then codesign --force --sign "$id" --timestamp "$dmg"; fi
( cd "$out" && shasum -a 256 "${dmg##*/}" "${zip##*/}" | tee "Ramosus-$ver-$arch.sha256" )
