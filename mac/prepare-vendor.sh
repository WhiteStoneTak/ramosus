#!/bin/bash
# Ramosus: align the local ungoogled-chromium-mac checkout (wrapper 156) with
# the Chromium 157 core pinned in mac/vendor.json. Idempotent and fail-fast:
# it refuses to run if the wrapper or core commits are not the pinned ones.
# Local edits to the (ignored) vendor tree are only made via mac/wrapper-overlay.
set -euo pipefail
_mori="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
_root="${RAMOSUS_VENDOR_ROOT:-${_mori}/ungoogled-chromium-mac}"
_pin() { python3 -c "import json,sys;print(json.load(open(sys.argv[1]))[sys.argv[2]])" "${_mori}/mac/vendor.json" "$1"; }

[ -d "${_root}/.git" ] || git clone "$(_pin wrapper_repo)" "${_root}"
git -C "${_root}" fetch -q --tags origin
git -C "${_root}" checkout -q "$(_pin wrapper_commit)"
[ "$(git -C "${_root}" rev-parse HEAD)" = "$(_pin wrapper_commit)" ] || { echo "wrapper commit mismatch" >&2; exit 1; }

_core="${_root}/ungoogled-chromium"
if [ ! -d "${_core}/.git" ] && [ ! -f "${_core}/.git" ]; then
    git -C "${_root}" submodule update --init
fi
git -C "${_core}" fetch -q --tags origin
git -C "${_core}" checkout -q "$(_pin core_tag)"
[ "$(git -C "${_core}" rev-parse HEAD)" = "$(_pin core_commit)" ] || { echo "core commit mismatch" >&2; exit 1; }
[ "$(cat "${_core}/chromium_version.txt")" = "$(_pin chromium_version)" ] || { echo "core chromium_version mismatch" >&2; exit 1; }

# Overlay: files here replace the same path in the wrapper checkout.
if [ -d "${_mori}/mac/wrapper-overlay" ]; then
    cp -R "${_mori}/mac/wrapper-overlay/." "${_root}/"
fi
echo "VENDOR ALIGNED: wrapper $(_pin wrapper_tag) + core $(_pin core_tag) (Chromium $(_pin chromium_version))"
