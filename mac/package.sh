#!/bin/bash
# Package the Views-based macOS build with its user-facing Ramosus identity.
set -euo pipefail
_mac="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
_root="$(cd "${RAMOSUS_VENDOR_ROOT:-${_mac}/../ungoogled-chromium-mac}" && pwd -P)"
if [ "${RAMOSUS_LOCKED_ROOT:-}" != "${_root}" ]; then
    exec python3 "${_mac}/tools/with-build-lock.py" "${_root}" /bin/bash "$0" "$@"
fi
# RAMOSUS_BUILD=release packages the official build (out/Release, see build.sh);
# the default is the development build in out/Default.
case "${RAMOSUS_BUILD:-dev}" in
    dev) _source="${_root}/build/src/out/Default/Ramosus.app" ;;
    release) _source="${_root}/build/src/out/Release/Ramosus.app" ;;
    *) echo "RAMOSUS_BUILD must be dev or release, not ${RAMOSUS_BUILD}" >&2; exit 2 ;;
esac
_destination="${1:-${_mac}/../dist/Ramosus.app}"
if [[ "${_destination##*/}" != Ramosus.app ]]; then
    echo 'Destination must end in Ramosus.app so Finder and the Dock use Ramosus.' >&2
    exit 1
fi
test -d "${_source}"
mkdir -p "$(dirname "${_destination}")"
if [ -e "${_destination}" ]; then
    trash "${_destination}"
fi
/usr/bin/ditto "${_source}" "${_destination}"
# Incremental Chromium links leave linker-only signatures on nested bundles.
# Sign inside out and preserve each helper's existing entitlements.
for _helper in "${_destination}"/Contents/Frameworks/"Ramosus Framework.framework"/Versions/Current/Helpers/*.app; do
    [ -d "${_helper}" ] || continue
    /usr/bin/codesign --force --sign - --preserve-metadata=entitlements,flags,runtime "${_helper}"
done
/usr/bin/codesign --force --sign - --preserve-metadata=entitlements,flags,runtime \
    "${_destination}/Contents/Frameworks/Ramosus Framework.framework"
"${_mac}/brand-app.sh" "${_destination}"
# Release signing (Hardened Runtime + entitlements) when an identity is given; see docs/ramosus/RELEASE_PROCESS.md.
if [ -n "${RAMOSUS_SIGN_IDENTITY:-}" ]; then "${_mac}/release/sign.sh" "${_destination}"; fi
/usr/bin/codesign --verify --deep --strict "${_destination}"
echo "Packaged ${_destination}"
