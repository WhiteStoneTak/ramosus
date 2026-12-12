"""Source-level contracts for the welcome's light (ramosus_welcome_shader.h and
ramosus_welcome_light.cc); no browser or build checkout needed.

Run: python3 -m unittest discover -s mac/tests -p 'test_*.py' -v

The shader is SkSL compiled at runtime by Skia, so a uniform that the C++ side
names but the shader does not declare (or declares with another type) is not a
compile error anywhere: Skia's builder silently ignores it in release builds
and the stage simply stops animating that property. These checks keep the two
sides in step and guard the stage's presentation and motion choices.
"""
from pathlib import Path
import re
import unittest


REPO = Path(__file__).resolve().parents[2]
MORI = REPO / "linux/ramosus"
SHADER = MORI / "ramosus_welcome_shader.h"
LIGHT = MORI / "ramosus_welcome_light.cc"
WELCOME = MORI / "ramosus_onboarding.cc"

# cc::PaintShader::kMaxNumUniformsPerType in Chromium 157.
MAX_PER_TYPE = 16


def sksl_source():
    text = SHADER.read_text()
    match = re.search(r'R"SKSL\((.*?)\)SKSL"', text, re.S)
    if not match:
        raise AssertionError("no SkSL raw string in ramosus_welcome_shader.h")
    return match.group(1)


def without_comments(source):
    return re.sub(r"//[^\n]*|/\*[\s\S]*?\*/", " ", source)


def shader_uniforms():
    declared = {}
    for kind, name in re.findall(r"^\s*uniform\s+(\w+)\s+(\w+)\s*;",
                                 without_comments(sksl_source()), re.M):
        declared[name] = kind
    return declared


def light_uniforms():
    """Uniform names the C++ side sets, grouped by the vector they go in."""
    source = LIGHT.read_text()
    groups = {}
    for kind, body in re.findall(
            r"std::vector<cc::PaintShader::(Float|Float2|Float4|Int)Uniform>\s+\w+\s*=\s*\{(.*?)\n\s*\};",
            source, re.S):
        groups[kind] = re.findall(r'SkString\("(\w+)"\)', body)
    return groups


class WelcomeLightContractTest(unittest.TestCase):
    def test_every_uniform_set_is_declared_with_the_same_type(self):
        declared = shader_uniforms()
        groups = light_uniforms()
        expected_type = {"Float": "float", "Float2": "float2", "Float4": "float4",
                         "Int": "int"}
        set_names = set()
        for kind, names in groups.items():
            for name in names:
                set_names.add(name)
                self.assertIn(name, declared, f"{name} is set but not declared")
                self.assertEqual(declared[name], expected_type[kind],
                                 f"{name}: C++ {kind} vs SkSL {declared[name]}")
        self.assertEqual(set(declared) - set_names, set(),
                         "declared uniforms the stage never sets")

    def test_uniform_counts_fit_the_paint_shader_limit(self):
        groups = light_uniforms()
        self.assertEqual(set(groups), {"Float", "Float2", "Float4", "Int"} & set(groups))
        self.assertGreaterEqual(sum(len(v) for v in groups.values()), 20)
        for kind, names in groups.items():
            self.assertLessEqual(len(names), MAX_PER_TYPE, kind)
            self.assertEqual(len(names), len(set(names)), f"duplicate {kind}")

    def test_shader_is_self_contained(self):
        sksl = sksl_source()
        self.assertRegex(sksl, r"half4\s+main\s*\(\s*float2\s+\w+\s*\)")
        # Runtime effects take no textures or children here, and nothing
        # outside the binary can reach the source.
        self.assertNotRegex(sksl, r"\b(shader|colorFilter|blender)\s+\w+\s*;")
        self.assertNotRegex(without_comments(SHADER.read_text()),
                            r"https?://|file://")
        self.assertIn("MakeSkSLCommand(\n      kLightShader", LIGHT.read_text())

    def test_light_falls_back_without_gpu_rasterisation(self):
        light = without_comments(LIGHT.read_text())
        self.assertIn("IsGpuRasterizationForUIEnabled", light)
        self.assertIn("PaintStill", light)
        self.assertIn("OnGpuInfoUpdate", light)

    def test_stage_is_an_overlay_not_native_fullscreen(self):
        welcome = without_comments(WELCOME.read_text())
        # Native fullscreen moves the stage to its own Space; the browser
        # would then be shown in another Space at the hand-over.
        self.assertNotIn("SetFullscreen(true)", welcome)
        self.assertIn("WindowOpacity::kTranslucent", welcome)
        self.assertIn("ZOrderLevel::kFloatingWindow", welcome)
        self.assertIn("ZOrderLevel::kNormal", welcome)

    def test_motion_respects_reduced_motion_and_never_times_out(self):
        welcome = without_comments(WELCOME.read_text())
        self.assertIn("gfx::Animation::PrefersReducedMotion()", welcome)
        self.assertIn("still_", welcome)
        # The stage's frame clock runs as long as it is on screen; Chromium's
        # one-minute observer check is for transient animations.
        self.assertIn("set_check_active_duration(false)", welcome)
        self.assertIn("RemoveAnimationObserver", welcome)

    def test_browser_is_always_handed_back(self):
        welcome = without_comments(WELCOME.read_text())
        self.assertRegex(welcome, r"safety_\.Start\(FROM_HERE,\s*base::Seconds\(\d+\)")
        self.assertIn("browser->GetWindow()->Show()", welcome)
        self.assertIn("owning_ = false;", welcome)


if __name__ == "__main__":
    unittest.main()
