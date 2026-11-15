#!/bin/bash
# Ramosus: prepare the Chromium 157 macOS source tree (no build).
#
#   mac/fetch.sh
#
# 1. aligns the ungoogled-chromium-mac wrapper (156 tag) with the pinned 157
#    core (mac/prepare-vendor.sh, pins in mac/vendor.json),
# 2. downloads and unpacks the Chromium source tarball (hash-verified by
#    ungoogled's downloader), prunes binaries, applies the core patches, the
#    wrapper patches listed in mac/patches/series, and Ramosus's own port
#    patches (mac/patches/ramosus-*.patch), then domain substitution,
# 3. installs Chromium's own clang and rust (they ship bindgen and crubit),
#    Node, the pinned TypeScript, and host-tool shims.
#
# Host prerequisites (Homebrew): go, typescript (must equal Chromium's pin),
# clang-format, esbuild, ninja, node; Xcode with the Metal toolchain
# (`xcodebuild -downloadComponent MetalToolchain`).
# RAMOSUS_VENDOR_ROOT selects another checkout location (used to verify that this
# script reproduces a tree); the default is ungoogled-chromium-mac/.
set -euo pipefail
_mori="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="/opt/homebrew/bin:${PATH}"

for _tool in go tsc clang-format esbuild ninja node trash; do
    command -v "${_tool}" >/dev/null || { echo "missing host tool: ${_tool}" >&2; exit 1; }
done
xcrun -find metal >/dev/null 2>&1 || {
    echo "Metal toolchain missing: xcodebuild -downloadComponent MetalToolchain" >&2; exit 1; }

if [ ! -x "${_mori}/.venv-build/bin/python3" ]; then
    python3 -m venv "${_mori}/.venv-build"
    "${_mori}/.venv-build/bin/pip" install -q PySocks httplib2
fi
export PATH="${_mori}/.venv-build/bin:${PATH}"

if [ -n "${RAMOSUS_VENDOR_ROOT:-}" ]; then
    _root="${RAMOSUS_VENDOR_ROOT}"
    # The wrapper repo is a local clone in the alternate root.
    mkdir -p "${_root}"
    [ -d "${_root}/.git" ] || git clone -q --local "${_mori}/ungoogled-chromium-mac" "${_root}"
    _prepare_root="${_root}"
else
    _root="${_mori}/ungoogled-chromium-mac"
fi
RAMOSUS_VENDOR_ROOT="${_root}" "${_mori}/mac/prepare-vendor.sh"
_src="${_root}/build/src"
_main="${_root}/ungoogled-chromium"
[ -d "${_main}/utils" ] || git -C "${_root}" submodule update --init

mkdir -p "${_root}/build/download_cache"
"${_root}/retrieve_and_unpack_resource.py" -d -g arm64
python3 "${_mori}/linux/tools/check_chromium_version.py" --manifest "${_mori}/mac/vendor.json" --base "${_main}" --source "${_src}"

python3 "${_main}/utils/prune_binaries.py" "${_src}" "${_main}/pruning.list"
python3 "${_main}/utils/patches.py" apply "${_src}" "${_main}/patches"

# Wrapper patches (curated) and Ramosus's port patches, in one series.
_series="${_root}/build/ramosus-series"
mkdir -p "${_series}"
sed -e "s#@WRAPPER@#${_root}/patches#" "${_mori}/mac/patches/series.in" \
    | sed -E "s#^([^#@/][^ ]*\.patch)\$#${_mori}/mac/patches/\1#" > "${_series}/series"
python3 "${_main}/utils/patches.py" apply "${_src}" "${_series}"

# Toolchains: Chromium's own, for Mac arm64. These must be fetched BEFORE domain
# substitution, which rewrites the googleapis URLs inside the downloader scripts.
(cd "${_src}" && python3 tools/clang/scripts/update.py && python3 tools/rust/update_rust.py)
_bin="${_src}/third_party/llvm-build/Release+Asserts/bin"
# Chromium's minimal clang package has no otool/nm; Apple's do the same job.
ln -sf /usr/bin/otool "${_bin}/llvm-otool"
ln -sf /usr/bin/nm "${_bin}/llvm-nm"
# The style formatter path patched in by mac/patches (clang-format from Homebrew).
ln -sf "$(command -v clang-format)" "${_bin}/clang-format"

# Domain substitution, once the downloaders have run.
python3 "${_main}/utils/domain_substitution.py" apply \
    -r "${_main}/domain_regex.list" -f "${_main}/domain_substitution.list" "${_src}"

# Node (version and hash from the wrapper's pinned ini).
_nv=24.12.0
_nf="node-v${_nv}-darwin-arm64.tar.xz"
_nsha=cd6b64563c73c4b482b557ab6715f513a1edde1fd05c33718d3bc0ab2361701b932953334c7fa07246f935dc5e36e74c10cb86d98ef59a6ac745b9f889e3bdcd
[ -f "${_root}/build/download_cache/${_nf}" ] || \
    curl -sSfL -o "${_root}/build/download_cache/${_nf}" "https://nodejs.org/dist/v${_nv}/${_nf}"
echo "${_nsha}  ${_root}/build/download_cache/${_nf}" | shasum -a 512 -c -
_nd="${_src}/third_party/node/mac_arm64/node-darwin-arm64"
mkdir -p "${_nd}"
tar -xf "${_root}/build/download_cache/${_nf}" -C "${_nd}" --strip-components=1
grep -q "NODE_VERSION=\"v${_nv}\"" "${_src}/third_party/node/update_node_binaries" || \
    { echo "Chromium wants a different Node than ${_nv}" >&2; exit 1; }

# TypeScript (tsgo) and Go for Dawn's source generator.
python3 "${_mori}/mac/tools/patch_typescript_lib.py" "${_src}"
mkdir -p "${_src}/third_party/dawn/tools/golang/mac-arm64"
ln -sfn "$(brew --prefix go)/libexec/bin" "${_src}/third_party/dawn/tools/golang/mac-arm64/bin"
echo "FETCH DONE"
