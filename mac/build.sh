#!/bin/bash
# Mori: build ungoogled-chromium for macOS with Mori's Views code in it. Run
# after fetch.sh. Two kinds, each in its own out directory:
#
#   dev (default)  out/Default: no symbols, no LTO or PGO; quick to rebuild,
#                  and function names stay in the binary for stack traces.
#   release        out/Release: ungoogled-chromium's official macOS build
#                  (ThinLTO, PGO with Chromium's mac-arm profile), stripped.
#                  Slow to build from scratch (hours); releases ship this.
#
# Not a component build: with the prebuilt Rust toolchain only one shared
# library gets Rust's allocator shim, and the others fail to link
# (undefined __rust_alloc).
#
#   JOBS=10 mac/build.sh                 # build `chrome` (out/Default/Ramosus.app)
#   RAMOSUS_BUILD=release mac/build.sh   # out/Release/Ramosus.app
#   mac/build.sh --setup-only            # Mori's patches and gn gen, no compile
set -euo pipefail
_mori="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
_root="${RAMOSUS_VENDOR_ROOT:-${_mori}/ungoogled-chromium-mac}"
_root="$(cd "${_root}" && pwd -P)"
if [ "${RAMOSUS_LOCKED_ROOT:-}" != "${_root}" ]; then
    exec python3 "${_mori}/mac/tools/with-build-lock.py" "${_root}" /bin/bash "$0" "$@"
fi
_src="${_root}/build/src"
_main="${_root}/ungoogled-chromium"
_kind="${RAMOSUS_BUILD:-dev}"
case "${_kind}" in
    dev) _out="${_src}/out/Default" ;;
    release) _out="${_src}/out/Release" ;;
    *) echo "RAMOSUS_BUILD must be dev or release, not ${_kind}" >&2; exit 2 ;;
esac

[ -x "${_mori}/.venv-build/bin/python3" ] && export PATH="${_mori}/.venv-build/bin:${PATH}"
export PATH="/opt/homebrew/bin:${PATH}"
python3 "${_mori}/linux/tools/check_chromium_version.py" \
    --manifest "${_mori}/mac/vendor.json" --base "${_main}" --source "${_src}"
JOBS=${JOBS:-10}

# Mori's sources are linked into the tree; linux/patches/*.patch hook them
# into Chromium (the macOS paths are in the same patches, and 0025).
apply_mori_patches() {
    ln -sfn "${_mori}/linux/ramosus" "${_src}/chrome/browser/ui/views/ramosus"
    # Shields: adblock-rust and its crates, beside Chromium's own crates.
    ln -sfn "${_mori}/linux/shields" "${_src}/third_party/rust/ramosus_shields"
    ln -sfn "${_mori}/linux/shields_page" "${_src}/components/ramosus_shields"
    # Patches are applied once per source tree, in order; later patches build on
    # earlier ones, so a per-patch "already applied" probe is unreliable. The hash
    # of the applied set is recorded; a changed set needs a fresh mac/fetch.sh tree.
    local marker="${_root}/build/mori-patches.sha256"
    local want
    want="$(python3 "${_mori}/mac/tools/patch_set.py" --digest)"
    if [ -f "${marker}" ]; then
        if [ "$(cat "${marker}")" = "${want}" ]; then
            return
        fi
        echo "Mori patches changed since they were applied to this tree." >&2
        echo "Run mac/fetch.sh into a fresh tree (a patch already applied is never rewritten)." >&2
        exit 1
    fi
    local p
    for p in "${_mori}"/linux/patches/*.patch; do
        [ -e "${p}" ] || continue
        patch -d "${_src}" -p1 -N -s --no-backup-if-mismatch < "${p}"
    done
    # Ramosus's macOS patches that build on Mori's.
    for p in "${_mori}"/mac/patches/after-linux/*.patch; do
        [ -e "${p}" ] || continue
        patch -d "${_src}" -p1 -N -s --no-backup-if-mismatch < "${p}"
    done
    # Ramosus identity (names, profile directory, bundle id) on top of Mori's,
    # and the product name in Chromium's strings (linux/tools/product_strings.py).
    python3 "${_mori}/mac/tools/rebrand.py" "${_src}"
    echo "${want}" > "${marker}"
}

# ungoogled-chromium's flags plus the macOS ones, as a development build or
# as the official (ThinLTO/PGO) build releases ship. Ramosus builds with
# Chromium's own Rust toolchain, which ships Crubit and a complete std, so the
# wrapper's rust_crubit_root and added_rust_stdlib_libs (for the official
# nightly) are left out.
write_gn_args() {
    mkdir -p "${_out}"
    {
        cat "${_main}/flags.gn" "${_root}/flags.macos.gn" \
            | grep -v -E '^(is_official_build|symbol_level|blink_symbol_level|chrome_pgo_phase|use_thin_lto|v8_use_metagen_instance_types|v8_use_metagen|rust_crubit_root|added_rust_stdlib_libs)='
        if [ "${_kind}" = release ]; then
            cat <<'GN'
# --- Ramosus release build ---
# ungoogled-chromium's official macOS configuration: ThinLTO (cross-module
# inlining, whole-program devirtualisation) and PGO with Chromium's profile
# for mac-arm (mac/tools/fetch_pgo_profile.py). Linked binaries are stripped of
# local symbols; the unstripped copies stay in out/Release for symbolicating
# (save_unstripped_output). No DWARF at symbol_level 0, so no dSYMs.
v8_use_metagen=false
is_official_build=true
is_debug=false
is_component_build=false
use_thin_lto=true
chrome_pgo_phase=2
enable_stripping=true
enable_dsyms=false
symbol_level=0
blink_symbol_level=0
v8_symbol_level=0
dcheck_always_on=false
generate_about_credits=true
# The prebuilt clang reads Chromium's precompile.h as a C++20 module
# interface; official builds use no precompiled headers either.
enable_precompiled_headers=false
# The SDK is newer than the Chromium release was built against.
treat_warnings_as_errors=false
target_cpu="arm64"
GN
        else
            cat <<'GN'
# --- Ramosus development overrides ---
v8_use_metagen=false
is_official_build=false
is_debug=false
is_component_build=false
symbol_level=0
blink_symbol_level=0
v8_symbol_level=0
dcheck_always_on=false
use_thin_lto=false
chrome_pgo_phase=0
# Chromium ties the real chrome://credits page (third-party licence notices)
# to official builds; a distributed app must carry them.
generate_about_credits=true
# The prebuilt clang reads Chromium's precompile.h as a C++20 module
# interface; official builds use no precompiled headers either.
enable_precompiled_headers=false
# The SDK is newer than the Chromium release was built against.
treat_warnings_as_errors=false
target_cpu="arm64"
GN
        fi
    } > "${_out}/args.gn.new"
    # Unchanged args keep gn from regenerating everything.
    if ! cmp -s "${_out}/args.gn.new" "${_out}/args.gn"; then
        mv "${_out}/args.gn.new" "${_out}/args.gn"
    else
        trash "${_out}/args.gn.new"
    fi
}

apply_mori_patches
if [ "${_kind}" = release ]; then
    # PGO reads the profile chrome/build/mac-arm.pgo.txt names; the source
    # tarball carries only Linux's. Downloaded once, checked (size, MD5, SHA-1).
    python3 "${_mori}/mac/tools/fetch_pgo_profile.py" --source "${_src}"
fi
write_gn_args
cd "${_src}"

# Without CXX, GN (159+) fetches its own pinned clang through cipd.
# A release build can come first in a fresh tree, so its folder may be missing.
mkdir -p out/Default
[ -x out/Default/gn ] || CXX=clang++ ./tools/gn/bootstrap/bootstrap.py -o out/Default/gn --skip-generate-buildfiles
./out/Default/gn gen "${_out}" --fail-on-unused-args

if [ "${1:-}" = "--setup-only" ]; then
    echo "SETUP DONE"
    exit 0
fi

# -l keeps ninja from starting jobs while the Mac is already busy.
nice -n 10 ninja -C "${_out}" -j "${JOBS}" -l "${JOBS}" chrome
"${_mori}/mac/brand-app.sh" "${_out}/Ramosus.app"
echo "BUILD DONE"
