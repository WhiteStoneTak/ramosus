#!/usr/bin/env python3
"""Capture the UI states reviewed for PRD F-08 (screenshots at several sizes, light and
dark, interaction states) into an output directory. Not a pass/fail test: a person
(or reviewer) looks at the images.

    mac/tests/e2e/visual.py [outdir]     (default docs/ramosus/evidence/ui)

Light/dark come from the profile's own colour-scheme preference, so nothing about
the Mac's appearance is changed. Only the app's own window is captured.
"""
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import driver  # noqa: E402

OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else driver.REPO / "docs/ramosus/evidence/ui"


def seed(profile: Path, scheme: int, extra: dict | None = None):
    (profile / "Default").mkdir(parents=True, exist_ok=True)
    prefs = {"browser": {"theme": {"color_scheme2": scheme}}}
    if extra:
        prefs.update(extra)
    (profile / "Default" / "Preferences").write_text(json.dumps(prefs))


def shot(app, name: str):
    OUT.mkdir(parents=True, exist_ok=True)
    raw = Path(tempfile.gettempdir()) / f"{name}.png"
    app.screenshot(raw)
    subprocess.run(["sips", "-Z", "1500", str(raw), "--out", str(OUT / f"{name}.png")], capture_output=True, check=True)
    raw.unlink()
    print("captured", name)


def populate(app, fx):
    app.open_tab(fx.url("research-notes"))
    app.open_tab(fx.url("a-rather-long-page-title-that-must-truncate-gracefully-in-the-sidebar"))
    app.wait(lambda: len(app.sidebar_rows()) >= 3, 15, "tabs")
    app.command("new folder"); app.wait(lambda: "Folder name" in app.ax_names("AXTextField"), 10, "field")
    app.type("Reading"); app.key("return"); time.sleep(1)
    app.press("AXRadioButton", next(n for n in app.ax_names("AXRadioButton") if n.startswith("one")))
    app.command("new space"); app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "dialog")
    app.type("Work"); app.key("return"); time.sleep(1.5)
    app.press_space("Home"); time.sleep(1.5)


def run_scheme(scheme_name: str, scheme: int):
    root = Path(tempfile.mkdtemp(prefix="ramosus-visual-"))
    fx = driver.Fixture()
    app = driver.App(root, "p", 9480 + scheme)
    seed(app.profile, scheme)
    try:
        app.start(fx.url("one"))
        populate(app, fx)
        for label, (w, h) in {"small": (820, 560), "medium": (1280, 860), "large": (1900, 1200)}.items():
            app.set_window_size(w, h)
            shot(app, f"main-{scheme_name}-{label}")
        app.set_window_size(1280, 860)
        # Interaction states.
        app.key("t", "command"); app.type("new"); time.sleep(0.8)
        shot(app, f"command-bar-{scheme_name}")
        app.key("escape")
        app.command("new space"); app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "dialog"); time.sleep(0.5)
        shot(app, f"dialog-new-space-{scheme_name}")
        app.key("escape")
        app.command("delete space work"); time.sleep(1.0) if False else None
    finally:
        app.quit()
        fx.stop()


if __name__ == "__main__":
    for name, scheme in (("dark", 2), ("light", 1)):
        run_scheme(name, scheme)
