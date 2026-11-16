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
  case "$cid" in "$want"|"$want".*) ;; *) bad "$b has identifier $cid";; esac
  flags=$(codesign -dvv "$b" 2>&1 | grep -E '^CodeDirectory' || true)
  case "$b" in *.app|*.framework) echo "$flags" | grep -q 'runtime' && ok "hardened runtime: ${b##*/} ($cid)" || bad "no hardened runtime: $b";; esac
done < <(find "$app" \( -name '*.app' -o -name '*.framework' \) -not -path '*/Versions/[A-Z]*/*/*/*/*' -print0)
if [ "$mode" = "--expect-developer-id" ]; then
  info=$(codesign -dvv "$app" 2>&1 || true)
  grep -q 'Authority=Developer ID Application' <<<"$info" && ok "Developer ID authority" || bad "not Developer ID signed"
  grep -q 'Timestamp=' <<<"$info" && ok "secure timestamp" || bad "no timestamp"
  spctl --assess --type execute --verbose=2 "$app" 2>&1 && ok "Gatekeeper accepts" || bad "Gatekeeper rejects (not notarized/stapled?)"
  xcrun stapler validate "$app" && ok "notarization ticket stapled" || bad "no stapled ticket"
fi
exit $fail
