"""Releases ship the optimised official build; development keeps the quick one.

Releases 1-4 shipped the development build (no ThinLTO, no PGO, local symbols
left in: 178 MB of the 453 MB framework). mac/build.sh now has two kinds:
RAMOSUS_BUILD=release (out/Release, ungoogled-chromium's official macOS flags,
stripped) and the default dev (out/Default, unchanged). ship_release.py builds
and packages the release kind. See docs/ramosus/PERFORMANCE.md.
"""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "mac/release"))
sys.path.insert(0, str(ROOT / "mac/tools"))


def gn_block(script: str, header: str) -> dict:
    """The key=value lines of the heredoc that starts with `header`."""
    start = script.index(header)
    end = script.index("\nGN\n", start)
    args = {}
    for line in script[start:end].splitlines():
        match = re.fullmatch(r"([a-z0-9_]+)=(.+)", line.strip())
        if match:
            args[match.group(1)] = match.group(2)
    return args


class ReleaseBuildContract(unittest.TestCase):
    def setUp(self):
        self.build = (ROOT / "mac/build.sh").read_text()
        self.release = gn_block(self.build, "# --- Ramosus release build ---")
        self.dev = gn_block(self.build, "# --- Ramosus development overrides ---")

    def test_release_is_the_official_thinlto_pgo_build(self):
        for key, value in {"is_official_build": "true", "use_thin_lto": "true",
                           "chrome_pgo_phase": "2", "is_debug": "false",
                           "is_component_build": "false",
                           "dcheck_always_on": "false"}.items():
            self.assertEqual(self.release.get(key), value, key)

    def test_release_binaries_are_stripped_without_dsyms(self):
        self.assertEqual(self.release.get("enable_stripping"), "true")
        self.assertEqual(self.release.get("enable_dsyms"), "false")
        self.assertEqual(self.release.get("symbol_level"), "0")

    def test_both_kinds_keep_licences_and_the_arm64_target(self):
        for kind in (self.release, self.dev):
            self.assertEqual(kind.get("generate_about_credits"), "true")
            self.assertEqual(kind.get("target_cpu"), '"arm64"')

    def test_dev_build_is_unchanged(self):
        for key, value in {"is_official_build": "false", "use_thin_lto": "false",
                           "chrome_pgo_phase": "0", "symbol_level": "0"}.items():
            self.assertEqual(self.dev.get(key), value, key)
        self.assertNotIn("enable_stripping", self.dev)

    def test_kinds_use_their_own_out_directories(self):
        self.assertIn('dev) _out="${_src}/out/Default" ;;', self.build)
        self.assertIn('release) _out="${_src}/out/Release" ;;', self.build)
        self.assertIn('ninja -C "${_out}"', self.build)
        self.assertIn('gn gen "${_out}"', self.build)
        package = (ROOT / "mac/package.sh").read_text()
        self.assertIn('release) _source="${_root}/build/src/out/Release/Ramosus.app" ;;', package)

    def test_release_fetches_and_checks_the_pgo_profile(self):
        self.assertRegex(self.build, re.compile(
            r'if \[ "\$\{_kind\}" = release \]; then\n(?:\s*#.*\n)*'
            r'\s*python3 "\$\{_mori\}/mac/tools/fetch_pgo_profile.py" --source "\$\{_src\}"'))

    def test_ship_release_builds_and_packages_the_release_kind(self):
        import ship_release
        env = ship_release.vendor_env({"vendor_root": "/v"})
        self.assertEqual(env, {"RAMOSUS_VENDOR_ROOT": "/v", "RAMOSUS_BUILD": "release"})


if __name__ == "__main__":
    unittest.main()
