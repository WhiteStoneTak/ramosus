"""Native welcome journeys against an isolated Ramosus profile.

The synthetic Arc export is the only imported user data. Requires macOS
Accessibility permission for the Python test runner. These tests exercise the
native Views stage, not a web page or a browser-modal sheet.

The stage opens with a short intro (a light that becomes the card); while it
plays only "Skip Intro" is exposed. Five steps follow: Welcome, Choose your
light, the three ideas, Bring your things and All set ("Open Ramosus").
"""
import json
from pathlib import Path
import subprocess
import time

from test_import import arc_export, dialog_text


def names(app, role):
    return [(n or d) for _, r, n, d, v in app.ax() if r == role]


def start(ctx, *, show=True, export=True, reduced_motion=False):
    app = ctx.app()
    # These disposable profiles contain no real passwords. Avoid prompting for
    # the user's login keychain when running an ad-hoc signed development app.
    extra = ["--use-mock-keychain"]
    if show:
        extra.append("--ramosus-show-onboarding")
    if export:
        path = app.profile.parent / "arc-export.json"
        path.write_text(json.dumps(arc_export(ctx.fixture)))
        extra.append(f"--ramosus-import-arc-file={path}")
    if reduced_motion:
        extra.append("--force-prefers-reduced-motion")
    app.start(ctx.fixture.url("one"), extra=extra)
    diagnostic(app, "startup")
    return app


def welcome(app):
    """Waits for the stage, fast-forwards its intro, and returns at Welcome."""
    app.wait(lambda: {"Skip Intro", "Skip Welcome"} & set(names(app, "AXButton")),
             20, "welcome")
    if "Skip Welcome" not in names(app, "AXButton"):
        app.press("AXButton", "Skip Intro")
    app.wait(lambda: "Get Started" in names(app, "AXButton"), 10, "welcome card")


def diagnostic(app, label):
    """Capture state without issuing input or retrying a failed action."""
    state = {"pid": app.proc.pid, "exit_code": app.proc.poll()}
    for key, read in (("windows", app.window_count), ("ax", app.ax),
                      ("tabs", app.tabs)):
        try:
            state[key] = read()
        except Exception as error:
            state[key] = str(error)
    try:
        result = subprocess.run(
            ["swift", str(Path(__file__).with_name("window_state.swift")),
             str(app.proc.pid)], capture_output=True, text=True, timeout=20,
            check=True)
        state["native"] = json.loads(result.stdout)
    except Exception as error:
        state["native"] = str(error)
    (app.profile.parent / f"{label}.json").write_text(
        json.dumps(state, indent=2))
    try:
        app.screenshot(app.profile.parent / f"{label}.png")
    except Exception as error:
        (app.profile.parent / f"{label}-capture-error.txt").write_text(str(error))


def evidence(app, label):
    """A window capture for the record; a missing capture is not a failure."""
    try:
        app.screenshot(app.profile.parent / f"{label}.png")
    except Exception as error:
        (app.profile.parent / f"{label}-capture-error.txt").write_text(str(error))


def bring(app):
    diagnostic(app, "before-get-started")
    try:
        app.press("AXButton", "Get Started")
    except Exception:
        diagnostic(app, "get-started-failed")
        raise
    app.wait(lambda: "Night" in names(app, "AXRadioButton"), 10, "light")
    app.press("AXButton", "Continue")
    app.wait(lambda: "Peek" in names(app, "AXRadioButton"), 10, "three ideas")
    diagnostic(app, "before-continue")
    try:
        app.press("AXButton", "Continue")
    except Exception:
        diagnostic(app, "continue-failed")
        raise
    app.wait(lambda: "Start fresh" in names(app, "AXRadioButton"), 10, "bring")
    diagnostic(app, "after-continue")


def outcome(app):
    path = app.profile / "Default" / "Ramosus Welcome.json"
    app.wait(lambda: path.exists(), 10, "completion record")
    return json.loads(path.read_text())


def test_not_shown_without_first_run(ctx):
    app = start(ctx, show=False, export=False)
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    time.sleep(3)
    assert "Skip Welcome" not in names(app, "AXButton")


def test_welcome_skip_persists_and_reveals_browser(ctx):
    app = start(ctx, export=False)
    welcome(app)
    app.press("AXButton", "Skip Welcome")
    app.wait(lambda: "Skip Welcome" not in names(app, "AXButton"), 10,
             "welcome closed")
    app.wait(lambda: app.titles() == ["one"], 15, "real browser")
    record = outcome(app)
    assert record["version"] == 2
    assert record["outcome"] == "skipped"
    assert record["completed"] is False


def test_welcome_back_and_start_fresh(ctx):
    app = start(ctx, export=False)
    welcome(app)
    app.press("AXButton", "Get Started")
    app.wait(lambda: "Night" in names(app, "AXRadioButton"), 10, "light")
    app.press("AXButton", "Back")
    app.wait(lambda: "Get Started" in names(app, "AXButton"), 10, "back")
    app.press("AXButton", "Get Started")
    app.press("AXRadioButton", "Teal")
    app.press("AXButton", "Continue")
    app.press("AXRadioButton", "Peek")
    evidence(app, "three-ideas-peek-teal")
    app.press("AXButton", "Continue")
    app.press("AXRadioButton", "Start fresh")
    evidence(app, "bring")
    app.press("AXButton", "Continue")
    app.wait(lambda: "Open Ramosus" in names(app, "AXButton"), 10, "all set")
    app.press("AXButton", "Open Ramosus")
    app.wait(lambda: app.titles() == ["one"], 15, "real browser")
    record = outcome(app)
    assert record["outcome"] == "finished"
    assert record["completed"] is True
    assert record["bring"] == "fresh"


def test_welcome_reduced_motion_has_same_escape_path(ctx):
    app = start(ctx, export=False, reduced_motion=True)
    welcome(app)
    app.key("escape")
    app.wait(lambda: "Skip Welcome" not in names(app, "AXButton"), 10,
             "reduced-motion welcome closed")
    app.wait(lambda: app.titles() == ["one"], 15, "real browser")
    assert outcome(app)["outcome"] == "skipped"


def test_welcome_continue_imports_arc_with_preview(ctx):
    app = start(ctx)
    welcome(app)
    bring(app)
    try:
        app.wait(lambda: "Arc" in names(app, "AXRadioButton"), 10,
                 "synthetic Arc source listed")
    except Exception:
        diagnostic(app, "arc-selection-failed")
        raise
    app.press("AXRadioButton", "Arc")
    app.press("AXButton", "Continue")
    app.wait(lambda: "Open Ramosus" in names(app, "AXButton"), 10, "all set")
    app.press("AXButton", "Open Ramosus")
    app.wait(lambda: "2 Spaces · 4 tabs" in dialog_text(app), 15,
             "import preview")
    record = outcome(app)
    assert record["completed"] is True
    assert record["bring"] == "arc"
