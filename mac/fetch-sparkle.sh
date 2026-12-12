#!/bin/bash
# Downloads the Sparkle release pinned in mac/vendor.json, checks its SHA-256,
# and unpacks it next to the vendor root (where mac/tools/embed_sparkle.py
# looks): <vendor root>/../sparkle/<version>/x/.
#
#   RAMOSUS_VENDOR_ROOT=/path/to/root mac/fetch-sparkle.sh
set -euo pipefail
_mac="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
_root="$(cd "${RAMOSUS_VENDOR_ROOT:?set RAMOSUS_VENDOR_ROOT}" && pwd -P)"
read -r _version _sha < <(python3 -c 'import json,sys; v=json.load(open(sys.argv[1])); print(v["sparkle_version"], v["sparkle_sha256"])' "${_mac}/vendor.json")
_dir="$(dirname "${_root}")/sparkle/${_version}"
_tar="${_dir}/download/Sparkle-${_version}.tar.xz"
mkdir -p "${_dir}/download"
if [ ! -f "${_tar}" ]; then
    curl -fsSL -o "${_tar}" "https://github.com/sparkle-project/Sparkle/releases/download/${_version}/Sparkle-${_version}.tar.xz"
fi
echo "${_sha}  ${_tar}" | shasum -a 256 -c -
if [ ! -d "${_dir}/x/Sparkle.framework" ]; then
    mkdir -p "${_dir}/x"
    tar -C "${_dir}/x" -xf "${_tar}"
fi
echo "Sparkle ${_version}: ${_dir}/x"
