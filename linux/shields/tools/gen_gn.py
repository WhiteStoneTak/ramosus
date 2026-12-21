#!/usr/bin/env python3
"""Writes linux/shields/BUILD.gn: GN targets for adblock-rust and the crates it
needs that Chromium does not already build for production code.

The tree links linux/shields at //third_party/rust/ramosus_shields (mac/build.sh),
so these targets may use Chromium's own crates (visible to //third_party/rust/*).
Run after changing vendor/: python3 linux/shields/tools/gen_gn.py
"""
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
ROOT = "//third_party/rust/ramosus_shields"
CHROMIUM_VENDOR = "//third_party/rust/chromium_crates_io/vendor"
CR = "//third_party/rust"

# name, epoch, package dir, edition, crate type, features, deps, allow_unsafe
# (libraries always may: these crates are written to use it),
# source root (None: vendor/<dir> in this repository).
CRATES = [
    ("adblock", "0_13", "adblock-0.13.11", "2024", "rlib",
     ["full-regex-handling", "single-thread"],
     [":arrayvec", f"{CR}/base64/v0_23:lib", ":bitflags", ":flatbuffers",
      ":idna", f"{CR}/itertools/v0_14:lib", f"{CR}/memchr/v2:lib",
      ":percent_encoding", ":regex", ":rustc_hash", ":seahash",
      f"{CR}/serde/v1:lib", f"{CR}/serde_json/v1:lib", ":thiserror"],
     True, None),
    ("arrayvec", "0_7", "arrayvec-0.7.9", "2018", "rlib", ["default", "std"],
     [], True, None),
    # Chromium's bitflags is built without serde, which adblock-rust needs.
    ("bitflags", "2", "bitflags-2.13.2", "2021", "rlib", ["serde", "serde_core"],
     [f"{CR}/serde_core/v1:lib"], False, None),
    ("flatbuffers", "25", "flatbuffers-25.12.19", "2018", "rlib",
     ["default", "std"], [":bitflags"], True, None),
    ("idna", "1", "idna-1.1.0", "2018", "rlib",
     ["alloc", "compiled_data", "default", "std"],
     [":idna_adapter", f"{CR}/smallvec/v1:lib", f"{CR}/utf8_iter/v1:lib"],
     False, None),
    ("idna_adapter", "1", "idna_adapter-1.2.2", "2024", "rlib",
     ["compiled_data"],
     [f"{CR}/icu_normalizer/v2:lib", f"{CR}/icu_properties/v2:lib"],
     False, None),
    ("percent_encoding", "2", "percent-encoding-2.3.2", "2018", "rlib",
     ["alloc", "default", "std"], [], False, None),
    # Chromium's regex is test-only and its aho_corasick and regex_syntax
    # targets refuse unsafe code, so the regex stack is built here.
    ("regex", "1", "regex-1.13.2", "2021", "rlib",
     ["default", "perf", "perf-backtrack", "perf-cache", "perf-dfa",
      "perf-inline", "perf-literal", "perf-onepass", "std", "unicode",
      "unicode-age", "unicode-bool", "unicode-case", "unicode-gencat",
      "unicode-perl", "unicode-script", "unicode-segment"],
     [":aho_corasick", f"{CR}/memchr/v2:lib", ":regex_automata", ":regex_syntax"],
     True, None),
    ("regex_automata", "0_4", "regex-automata-0.4.19", "2021", "rlib",
     ["alloc", "dfa-onepass", "hybrid", "meta", "nfa-backtrack", "nfa-pikevm",
      "nfa-thompson", "perf-inline", "perf-literal",
      "perf-literal-multisubstring", "perf-literal-substring", "std", "syntax",
      "unicode", "unicode-age", "unicode-bool", "unicode-case",
      "unicode-gencat", "unicode-perl", "unicode-script", "unicode-segment",
      "unicode-word-boundary"],
     [":aho_corasick", f"{CR}/memchr/v2:lib", ":regex_syntax"], True, None),
    ("regex_syntax", "0_8", "regex-syntax-0.8.12", "2021", "rlib",
     ["default", "std", "unicode", "unicode-age", "unicode-bool",
      "unicode-case", "unicode-gencat", "unicode-perl", "unicode-script",
      "unicode-segment"], [], True, None),
    ("aho_corasick", "1", "aho-corasick-1.1.5", "2021", "rlib",
     ["perf-literal", "std"], [f"{CR}/memchr/v2:lib"], True, None),
    ("rustc_hash", "2", "rustc-hash-2.1.5", "2021", "rlib",
     ["default", "std"], [], False, None),
    ("seahash", "4", "seahash-4.1.0", "2015", "rlib", [], [], True, None),
    ("thiserror", "1", "thiserror-1.0.69", "2021", "rlib", [],
     [":thiserror_impl"], False, None),
    ("thiserror_impl", "1", "thiserror-impl-1.0.69", "2021", "proc-macro", [],
     [f"{CR}/proc_macro2/v1:lib", f"{CR}/quote/v1:lib", f"{CR}/syn/v2:lib"],
     False, None),
]

CONFIG_TWEAKS = """
  library_configs -= [
    "//build/config/coverage:default_coverage",
    "//build/config/compiler:chromium_code",
  ]
  proc_macro_configs -= [
    "//build/config/coverage:default_coverage",
    "//build/config/compiler:chromium_code",
  ]
  executable_configs -= [
    "//build/config/coverage:default_coverage",
    "//build/config/compiler:chromium_code",
  ]"""


def gn_list(items, indent="    "):
    if not items:
        return "[]"
    return "[\n" + "".join(f'{indent}"{i}",\n' for i in items) + "  ]"


def sources_of(base, pkg, vendor_root):
    if vendor_root is None:
        files = sorted((HERE / "vendor" / pkg / "src").rglob("*.rs"))
        return [f"vendor/{pkg}/src/" + str(f.relative_to(HERE / "vendor" / pkg / "src"))
                for f in files]
    return None  # Chromium's source: only the crate root is listed.


def crate_target(name, epoch, pkg, edition, kind, features, deps, unsafe,
                 vendor_root):
    if vendor_root is None:
        root = f"vendor/{pkg}/src/lib.rs"
        sources = sources_of(HERE, pkg, None)
    else:
        root = f"{vendor_root}/{pkg}/src/lib.rs"
        sources = [root]
    return f"""
cargo_crate("{name}") {{
  crate_name = "{name}"
  epoch = "{epoch}"
  rustc_metadata = "ramosus_shields-{name}-{epoch}"
  crate_type = "{kind}"
  crate_root = "{root}"
  sources = {gn_list(sources)}
  inputs = []
  build_native_rust_unit_tests = false
  edition = "{edition}"
  cargo_pkg_name = "{name}"
  cargo_pkg_version = "{pkg.rsplit("-", 1)[1]}"
  allow_unsafe = {"true" if unsafe or kind == "rlib" else "false"}
  deps = {gn_list(deps)}
  features = {gn_list(features)}
  visibility = [ "{ROOT}/*" ]
{CONFIG_TWEAKS}
}}
"""


def main():
    out = ["""# Copyright 2026 The Ramosus Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

# @generated by linux/shields/tools/gen_gn.py. Edit that, not this.

import("//build/rust/cargo_crate.gni")
import("//build/rust/rust_static_library.gni")

# The C++ side of the engine's domain lookups (Chromium's public suffix list).
source_set("domain_resolver") {
  sources = [
    "ffi/domain_resolver.cc",
    "ffi/domain_resolver.h",
  ]
  public_deps = [ "//build/rust:cxx_cppdeps" ]
  deps = [
    "//base",
    "//net",
    "//url",
  ]
}

# What Ramosus calls: chrome/browser/ui/views/ramosus/ramosus_shields*.
rust_static_library("ffi") {
  crate_root = "ffi/src/lib.rs"
  sources = [ "ffi/src/lib.rs" ]
  cxx_bindings = [ "ffi/src/lib.rs" ]
  allow_unsafe = true
  deps = [
    ":adblock",
    ":domain_resolver",
    "//third_party/rust/serde_json/v1:lib",
  ]
}
"""]
    for spec in CRATES:
        out.append(crate_target(*spec))
    (HERE / "BUILD.gn").write_text("".join(out))


if __name__ == "__main__":
    main()
