"""F-05/journey 4: Peek (Alt+click): open, dismiss without losing context, promote to a
tab, split view, with and without reduced motion (--force-prefers-reduced-motion)."""
import time


def peek_open(app):
    names = app.ax_names("AXButton")
    return "Open as Tab" in names and "Open in Split View" in names


def open_peek(app, ctx):
    app.click_in_page("peeklink", 60, 40, alt=True)
    app.wait(lambda: peek_open(app), 10, "the Peek card")


def exercise(ctx, extra):
    app = ctx.app()
    app.start(ctx.fixture.url("peeklink"), extra=extra)
    app.wait(lambda: app.titles() == ["peeklink"], 15, "page")

    # Open and dismiss: nothing joins the tab list; the page behind is intact.
    # (While the card is open the sidebar is hidden from accessibility, so the
    # tab list is checked once it is closed.)
    open_peek(app, ctx)
    app.press("AXButton", "Close")
    app.wait(lambda: not peek_open(app), 10, "Peek closed")
    assert app.sidebar_tabs() == ["peeklink"]
    assert app.evaluate("peeklink", "document.title") == "peeklink"

    # Promote to a regular tab.
    open_peek(app, ctx)
    app.press("AXButton", "Open as Tab")
    app.wait(lambda: sorted(app.sidebar_tabs()) == ["peeklink", "target"], 10, "target is a tab")
    assert not peek_open(app)

    # Resize while Peek is open: the card must survive and stay closable.
    app.press("AXRadioButton", next(n for n in app.ax_names("AXRadioButton") if n.startswith("peeklink")))
    app.wait(lambda: app.titles().count("peeklink") == 1, 10, "back on the first page")
    open_peek(app, ctx)
    app.set_window_size(700, 520, match="peeklink")
    assert peek_open(app)
    app.set_window_size(1200, 800, match="peeklink")
    app.press("AXButton", "Close")
    app.wait(lambda: not peek_open(app), 10, "Peek closed after resizing")

    # Split view from Peek.
    open_peek(app, ctx)
    app.press("AXButton", "Open in Split View")
    app.wait(lambda: not peek_open(app), 10, "Peek handed over to split view")
    assert len(app.titles()) >= 2


def test_peek_open_dismiss_promote_split(ctx):
    exercise(ctx, [])


def test_peek_with_reduced_motion(ctx):
    exercise(ctx, ["--force-prefers-reduced-motion"])


def test_peek_page_gets_no_permission_until_promoted(ctx):
    """PEEK-159-HELPERS: on Chromium 159 a peeked page has no per-tab helpers.
    It must not be granted anything, must not crash the browser, and once
    promoted to a tab its permission request is asked as usual."""
    app = ctx.app()
    app.start(ctx.fixture.url("peekperm"))
    app.wait(lambda: app.titles() == ["peekperm"], 15, "page")
    app.click_in_page("peekperm", 60, 40, alt=True)
    app.wait(lambda: peek_open(app), 10, "the Peek card")
    app.wait(lambda: any(t["title"] == "perm" for t in app.tabs()), 10, "the peeked page loaded")
    time.sleep(3)
    assert app.proc.poll() is None, "browser exited"
    assert app.evaluate("perm", "window.result") in ("pending", "denied:1"), "nothing granted in Peek"
    # Reported, not asserted: 157 showed a prompt in Peek, 159 is expected not to.
    print("prompt shown in Peek:", "Never allow" in app.ax_names("AXButton"))
    app.press("AXButton", "Open as Tab")
    app.wait(lambda: "perm" in app.sidebar_tabs(), 10, "perm is a tab")
    app.evaluate("perm", "window.result='pending';navigator.geolocation.getCurrentPosition("
                 "function(){window.result='granted'},function(e){window.result='denied:'+e.code});1")
    app.wait(lambda: "Never allow" in app.ax_names("AXButton"), 15, "a permission prompt for the tab")
    app.press("AXButton", "Never allow")
    app.wait(lambda: str(app.evaluate("perm", "window.result")).startswith("denied"), 10, "page told: denied")
