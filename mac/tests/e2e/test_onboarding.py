"""First-run welcome: shown on request (--ramosus-show-onboarding), skippable, offers the
sources, and "Continue" starts the same import with its preview. A synthetic Arc export is
read, never Arc's own data. With --no-first-run (every other test) it does not appear."""
import json
import time

from driver import DriverError
from test_import import arc_export, dialog_text


def names(app, role):
    return [(n or d) for _, r, n, d, v in app.ax() if r == role]


def start(ctx, *, show=True, export=True):
    app = ctx.app()
    extra = []
    if show:
        extra.append("--ramosus-show-onboarding")
    if export:
        path = app.profile.parent / "arc-export.json"
        path.write_text(json.dumps(arc_export(ctx.fixture)))
        extra.append(f"--ramosus-import-arc-file={path}")
    app.start(ctx.fixture.url("one"), extra=extra)
    return app


def test_not_shown_without_first_run(ctx):
    app = start(ctx, show=False, export=False)
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    time.sleep(3)
    assert "Start Fresh" not in names(app, "AXButton")


def test_welcome_skip_then_start_fresh(ctx):
    app = start(ctx)
    app.wait(lambda: "Skip Intro" in names(app, "AXButton") or "Start Fresh" in names(app, "AXButton"), 20, "welcome")
    if "Skip Intro" in names(app, "AXButton"):
        app.press("AXButton", "Skip Intro")
    app.wait(lambda: "Start Fresh" in names(app, "AXButton"), 10, "choices")
    rows = {n.split(",")[0] for n in names(app, "AXRadioButton")
            if n.startswith(("Arc", "Zen", "Firefox", "Chrome"))}
    assert rows == {"Arc", "Zen", "Firefox", "Chrome"}, rows
    app.press("AXButton", "Start Fresh")
    app.wait(lambda: "Start Fresh" not in names(app, "AXButton"), 10, "welcome closed")
    assert app.titles() == ["one"]          # nothing changed


def test_welcome_continue_imports_arc_with_preview(ctx):
    app = start(ctx)
    app.wait(lambda: "Skip Intro" in names(app, "AXButton") or "Continue" in names(app, "AXButton"), 20, "welcome")
    if "Skip Intro" in names(app, "AXButton"):
        app.press("AXButton", "Skip Intro")
    app.wait(lambda: "Continue" in names(app, "AXButton"), 10, "choices")
    # Arc is found (the export is read through the test switch) and is the default choice.
    app.wait(lambda: any(n.startswith("Arc") and "Spaces, folders" in n for n in names(app, "AXRadioButton")), 10, "arc found")
    app.press("AXButton", "Continue")
    app.wait(lambda: "2 Spaces, 4 tabs" in dialog_text(app), 15, "import preview")
