#!/bin/bash
# Apply Ramosus's Dock/Finder identity after Chromium assembles the app bundle.
set -euo pipefail
_mac="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
_app="${1:?Usage: mac/brand-app.sh /path/to/Ramosus.app}"
_plist="${_app}/Contents/Info.plist"

test -f "${_plist}"
/usr/libexec/PlistBuddy -c 'Set :CFBundleDisplayName Ramosus' "${_plist}"
/usr/libexec/PlistBuddy -c 'Set :CFBundleName Ramosus' "${_plist}"
/usr/libexec/PlistBuddy -c 'Set :CFBundleIconFile app.icns' "${_plist}"
/usr/bin/plutil -replace CFBundleIconName -string AppIcon "${_plist}"
# Original Mori and Ramosus artwork remains untouched in assets/.
cp "${_mac}/assets/material/RamosusMaterial.icns" "${_app}/Contents/Resources/app.icns"
cp "${_mac}/assets/material/RamosusMaterial.car" "${_app}/Contents/Resources/Assets.car"
for _strings in "${_app}"/Contents/Resources/*.lproj/InfoPlist.strings; do
    [ -f "${_strings}" ] || continue
    /usr/bin/plutil -convert binary1 "${_strings}"
    /usr/bin/plutil -replace CFBundleDisplayName -string Ramosus "${_strings}"
    /usr/bin/plutil -replace CFBundleName -string Ramosus "${_strings}"
done

# A version Sparkle can compare: <Chromium build>.<patch>.<Ramosus release>.
python3 "${_mac}/tools/set_bundle_version.py" "${_app}"

# In-app updates: Sparkle and its feed (off unless mac/updates.json has one).
python3 "${_mac}/tools/embed_sparkle.py" "${_app}"

# Shields: the filter lists it starts with (mac/shields_lists.json).
python3 "${_mac}/tools/embed_shields_lists.py" "${_app}"

# Licence notices that must travel with the app: Ramosus/Mori (MIT) and the
# third-party code built into the Ramosus UI (Lucide, Feather). Chromium's own
# notices are chrome://credits (generate_about_credits in mac/build.sh).
_repo="$(cd "${_mac}/.." && pwd)"
cp "${_repo}/LICENSE" "${_app}/Contents/Resources/Ramosus-LICENSE.txt"
cp "${_repo}/THIRD_PARTY_NOTICES.md" "${_app}/Contents/Resources/THIRD_PARTY_NOTICES.md"

# Resource/plist changes invalidate a previously signed bundle. Re-sign nested
# frameworks/helpers first so strict deep verification also sees valid seals.
/usr/bin/codesign --force --deep --sign - --preserve-metadata=entitlements,flags,runtime "${_app}"
/usr/bin/touch "${_app}"
