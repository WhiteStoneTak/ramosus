#!/bin/bash
# Verify signature, Hardened Runtime, identifiers and (when signed with a real
# identity) Gatekeeper assessment. Exit non-zero on any failure.
#   mac/release/verify.sh <Ramosus.app> [--expect-developer-id]
set -euo pipefail
app="${1:?usage: verify.sh <Ramosus.app> [--expect-developer-id]}"; mode="${2:-}"
want=com.wovol.ramosus; fail=0
ok(){ echo "PASS  $*"; }; bad(){ echo "FAIL  $*"; fail=1; }
codesign --verify --deep --strict --verbose=2 "$app" 2>/dev/null && ok "codesign --verify --deep --strict" || bad "codesign verify"
while IFS= read -r -d '' b; do
  info="$b/Contents/Info.plist"; [ -f "$info" ] || info="$b/Resources/Info.plist"
  [ -f "$info" ] || continue
  cid=$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$info")
  # Sparkle keeps its own identifiers (its XPC services and Updater.app rely on them).
  case "$b:$cid" in *"/Sparkle.framework"*:org.sparkle-project.Sparkle*) ;;
    *:"$want"|*:"$want".*) ;; *) bad "$b has identifier $cid";; esac
  flags=$(codesign -dvv "$b" 2>&1 | grep -E '^CodeDirectory' || true)
  case "$b" in *.app|*.framework) echo "$flags" | grep -q 'runtime' && ok "hardened runtime: ${b##*/} ($cid)" || bad "no hardened runtime: $b";; esac
done < <(find "$app" \( -name '*.app' -o -name '*.framework' \) -not -path '*/Versions/[A-Z]*/*/*/*/*' -print0)
# Passkeys on this Mac: with an embedded profile, the app must carry the
# managed entitlement (and the profile must grant it).
if [ -f "$app/Contents/embedded.provisionprofile" ]; then
  ents=$(codesign -d --entitlements - --xml "$app" 2>/dev/null || true)
  grep -q 'com.apple.developer.web-browser.public-key-credential' <<<"$ents" \
    && ok "passkey entitlement (iCloud Keychain)" || bad "embedded profile but no passkey entitlement"
  security cms -D -i "$app/Contents/embedded.provisionprofile" 2>/dev/null \
    | grep -q 'com.apple.developer.web-browser.public-key-credential' \
    && ok "profile grants the passkey entitlement" || bad "profile does not grant the passkey entitlement"
fi
if [ "$mode" = "--expect-developer-id" ]; then
  info=$(codesign -dvv "$app" 2>&1 || true)
  grep -q 'Authority=Developer ID Application' <<<"$info" && ok "Developer ID authority" || bad "not Developer ID signed"
  grep -q 'Timestamp=' <<<"$info" && ok "secure timestamp" || bad "no timestamp"
  # Every Mach-O (not only bundles) needs the same: this is what notarization checks.
  bad_macho=0
  while IFS= read -r -d '' f; do
    /usr/bin/file -b "$f" | grep -q 'Mach-O' || continue
    mi=$(codesign -dvv "$f" 2>&1 || true)
    if ! { grep -q 'Authority=Developer ID Application' <<<"$mi" && grep -q 'Timestamp=' <<<"$mi" && grep -q 'flags=.*runtime' <<<"$mi"; }; then
      bad "Mach-O not Developer ID/timestamp/runtime: ${f#"$app"/}"; bad_macho=1
    fi
  done < <(find "$app" -type f -perm -u+x -print0; find "$app" -type f -name '*.dylib' -print0)
  [ "$bad_macho" = 0 ] && ok "all Mach-O files Developer ID + timestamp + runtime"
  spctl --assess --type execute --verbose=2 "$app" 2>&1 && ok "Gatekeeper accepts" || bad "Gatekeeper rejects (not notarized/stapled?)"
  xcrun stapler validate "$app" && ok "notarization ticket stapled" || bad "no stapled ticket"
fi
exit $fail
