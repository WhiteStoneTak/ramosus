"""A06/A09: favorites (pinned tabs) unload instead of vanishing, and recovery after a crash."""
import time

from driver import DriverError


def rows(app):
    return {r["title"]: r for r in app.sidebar_rows()}


def test_favorite_unload_is_not_delete(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.wait(lambda: len(app.sidebar_rows()) == 2, 10, "two rows")
    app.press("AXRadioButton", next(r for r in app.ax_names("AXRadioButton") if r.startswith("two")))
    app.key("p", "command", "shift")                      # Add to Favorites
    app.wait(lambda: rows(app).get("two", {}).get("pinned"), 10, "two is a favorite")
    # Closing the favorite unloads its page but keeps the sidebar entry.
    app.key("w", "command")
    time.sleep(1.5)
    assert rows(app).get("two", {}).get("pinned"), app.sidebar_rows()
    assert rows(app)["one"]["selected"], "selection should move to another tab"
    # Restart: still there.
    app.quit()
    app.start()
    app.wait(lambda: rows(app).get("two", {}).get("pinned"), 20, "favorite after restart")
    # Explicit removal: unfavorite, then close for real.
    app.press("AXRadioButton", next(r for r in app.ax_names("AXRadioButton") if r.startswith("two")))
    app.key("p", "command", "shift")
    app.wait(lambda: "two" in rows(app) and not rows(app)["two"]["pinned"], 10, "unfavorited")
    app.key("w", "command")
    app.wait(lambda: "two" not in rows(app), 10, "closed for real")


def test_recovers_open_tabs_after_a_crash(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.open_tab(ctx.fixture.url("three"))
    app.wait(lambda: len(app.sidebar_rows()) == 3, 10, "three rows")
    time.sleep(8)                                          # Let the session write land.
    app.kill()                                             # SIGKILL: a crash
    app.start()
    app.wait(lambda: sorted(r["title"] for r in app.sidebar_rows() if r["title"] != "New Tab") ==
             ["one", "three", "two"], 25, "tabs back after a crash")
