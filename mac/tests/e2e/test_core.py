"""A02/A03/A04: launch, isolation, navigation, tabs. Synthetic localhost pages only."""
import os
import subprocess
from pathlib import Path

from driver import DriverError


def test_launch_is_isolated_and_sandboxed(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    version = app._json("/json/version")["Browser"]
    import json, pathlib
    pinned = json.loads((pathlib.Path(__file__).resolve().parents[2] / "vendor.json").read_text())["chromium_version"]
    assert version == "Chrome/" + pinned, (version, pinned)
    # Our own helper processes: a sandbox flag must never be off.
    ps = subprocess.run(["ps", "-axo", "args"], capture_output=True, text=True).stdout.splitlines()
    ours = [l for l in ps if str(app.app) in l and "--type=" in l]
    assert ours, "no helper processes found"
    bad = [l for l in ours if "--no-sandbox" in l or "--disable-gpu-sandbox" in l]
    assert not bad, bad[:1]
    # The profile lives where we said, with Ramosus's own files in it.
    assert (app.profile / "Local State").exists()
    assert (app.profile / "Default" / "Ramosus Spaces.json").exists()
    # The window carries the product name.
    titles = [n for _, r, n, _, _ in app.ax() if r == "AXWindow" and n]
    assert titles and titles[0].endswith("Ramosus"), titles


def test_bundle_identity(ctx):
    plist = find = None
    from driver import find_app
    app = find_app()
    def key(k):
        return subprocess.run(["/usr/libexec/PlistBuddy", "-c", f"Print :{k}", str(app / "Contents/Info.plist")],
                              capture_output=True, text=True).stdout.strip()
    assert key("CFBundleName") == "Ramosus"
    assert key("CFBundleDisplayName") == "Ramosus"
    assert key("CFBundleIdentifier") == "com.wovol.ramosus"
    assert key("CFBundleExecutable") == "Ramosus"
    assert "mori" not in key("CFBundleIdentifier").lower()


def test_navigation_back_forward_reload(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    app.navigate("one", ctx.fixture.url("two"))
    app.wait(lambda: app.titles() == ["two"], 15, "second page")
    # The toolbar buttons, through accessibility: Cmd+[ and Cmd+] are bound to
    # physical keys, which differ on non-ANSI keyboards (a JIS layout sends the
    # "[" character from the key Chromium reads as "]").
    app.press("AXButton", "Back")
    app.wait(lambda: app.titles() == ["one"], 15, "back to the first page")
    app.press("AXButton", "Forward")
    app.wait(lambda: app.titles() == ["two"], 15, "forward")
    before = app.evaluate("two", "performance.timeOrigin")
    app.key("r", "command")          # Reload
    app.wait(lambda: app.evaluate("two", "performance.timeOrigin") != before, 15, "reload")


def test_open_close_reopen_tab(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.open_tab(ctx.fixture.url("three"))
    app.wait(lambda: app.titles() == ["one", "three", "two"], 15, "three tabs")
    app.wait(lambda: len(app.sidebar_tabs()) == 3, 10, "three sidebar rows")
    app.key("w", "command")          # Close the active tab
    app.wait(lambda: len(app.titles()) == 2, 10, "tab closed")
    app.key("t", "command", "shift")  # Reopen it
    app.wait(lambda: len(app.titles()) == 3, 10, "tab reopened")


def test_new_window(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    assert app.window_count() == 1
    app.command("new window")
    app.wait(lambda: app.window_count() == 2, 10, "second window")
