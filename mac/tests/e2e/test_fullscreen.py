"""Full screen keeps the sidebar layout: the toolbar stays in the sidebar (no separate top bar)
and everything is back, unchanged, after leaving full screen."""
import subprocess
import time

import driver


def _fullscreen(app, on: bool):
    driver.osa('tell application "System Events" to tell (first process whose unix id is %d) to '
               'set value of attribute "AXFullScreen" of window 1 to %s' % (app.proc.pid, "true" if on else "false"))


def _is_fullscreen(app) -> bool:
    out = driver.osa('tell application "System Events" to tell (first process whose unix id is %d) to '
                     'get value of attribute "AXFullScreen" of window 1' % app.proc.pid)
    return out.strip() == "true"


def _controls(app):
    return sorted((role, name or desc) for _, role, name, desc, _ in app.ax() if role in ("AXButton", "AXTextField"))


def test_fullscreen_round_trip_keeps_toolbar_and_sidebar(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.wait(lambda: len(app.sidebar_rows()) == 2, 10, "two rows")
    before = _controls(app)
    assert any(r == "AXTextField" for r, _ in before), before
    _fullscreen(app, True)
    app.wait(lambda: _is_fullscreen(app), 15, "full screen")
    time.sleep(3)
    assert len(app.sidebar_rows()) == 2          # the sidebar is there
    assert any(r == "AXTextField" for r, _ in _controls(app))   # and so is the address field
    _fullscreen(app, False)
    app.wait(lambda: not _is_fullscreen(app), 15, "leave full screen")
    time.sleep(3)
    after = _controls(app)
    assert any(r == "AXTextField" for r, _ in after), after
    assert [x for x in before if x[0] == "AXTextField"] == [x for x in after if x[0] == "AXTextField"]
    assert len(app.sidebar_rows()) == 2
