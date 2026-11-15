"""A05: Spaces: create, switch, rename, delete with confirmation, undo, shortcuts,
persistence across restart, and a damaged Spaces file. Synthetic pages only."""
import json
import time

from driver import DriverError


def spaces_file(app):
    return app.profile / "Default" / "Ramosus Spaces.json"


def read_store(app):
    return json.loads(spaces_file(app).read_text())


def active_name(store):
    return next(s["name"] for s in store["spaces"] if s["id"] == store["active"])


def new_space(app, name):
    app.command("new space")
    app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "the Space name dialog")
    app.type(name)
    app.key("return")


def test_create_switch_and_restart(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.wait(lambda: app.titles() == ["one", "two"], 15, "two pages")
    assert app.spaces() == ["Home"]

    new_space(app, "Work")
    app.wait(lambda: app.spaces() == ["Home", "Work"], 10, "Work chip")
    # The new Space shows one blank tab; Home's tabs were saved, not lost.
    app.wait(lambda: app.titles() == [], 10, "Home's pages closed")
    store = read_store(app)
    assert active_name(store) == "Work"
    home = next(s for s in store["spaces"] if s["name"] == "Home")
    assert sorted(t["url"].rsplit("/", 1)[1] for t in home["tabs"]) == ["one.html", "two.html"], home

    app.press_space("Home")
    app.wait(lambda: app.titles() == ["one", "two"], 15, "Home's pages are back")
    assert active_name(read_store(app)) == "Home"

    # Persistence: leave on Work, quit normally, start again.
    app.press_space("Work")
    app.wait(lambda: active_name(read_store(app)) == "Work", 10, "Work active")
    app.quit()
    app.start()
    app.wait(lambda: app.spaces() == ["Home", "Work"], 15, "Spaces after restart")
    assert active_name(read_store(app)) == "Work"
    app.press_space("Home")
    app.wait(lambda: app.titles() == ["one", "two"], 15, "Home's pages after restart")


def test_keyboard_switching(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    new_space(app, "Second")
    app.wait(lambda: app.spaces() == ["Home", "Second"], 10, "two Spaces")
    app.key("left", "command", "option")
    app.wait(lambda: active_name(read_store(app)) == "Home", 10, "previous Space")
    app.wait(lambda: app.titles() == ["one"], 10, "Home's page")
    app.key("right", "command", "option")
    app.wait(lambda: active_name(read_store(app)) == "Second", 10, "next Space")
    # Wraps around. (Give the switch above a moment to settle: a key sent while
    # the previous Space's tabs are still being swapped can be dropped.)
    time.sleep(1.5)
    app.key("right", "command", "option")
    app.wait(lambda: active_name(read_store(app)) == "Home", 10, "wrapped to the first Space")


def test_rename_delete_and_undo(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    new_space(app, "Temp")
    app.wait(lambda: app.spaces() == ["Home", "Temp"], 10, "Temp chip")
    app.command("rename space temp")
    app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "the rename dialog")
    app.type("Scratch")
    app.key("return")
    app.wait(lambda: app.spaces() == ["Home", "Scratch"], 10, "renamed")
    assert [s["name"] for s in read_store(app)["spaces"]] == ["Home", "Scratch"]

    # Delete asks first: Escape cancels and changes nothing.
    app.command("delete space scratch")
    app.key("escape")
    app.wait(lambda: app.spaces() == ["Home", "Scratch"], 5, "cancel keeps the Space")
    # Confirming deletes it (it was the active one, so Home is shown again).
    app.command("delete space scratch")
    app.key("return")
    app.wait(lambda: app.spaces() == ["Home"], 10, "deleted")
    app.wait(lambda: app.titles() == ["one"], 10, "Home shown")
    assert [s["name"] for s in read_store(app)["spaces"]] == ["Home"]

    # Undo brings it back.
    app.command("undo delete space")
    app.wait(lambda: app.spaces() == ["Home", "Scratch"], 10, "restored")


def test_damaged_spaces_file_is_repaired(ctx):
    app = ctx.app()
    (app.profile / "Default").mkdir(parents=True)
    spaces_file(app).write_text("{ this is not json")
    app.start(ctx.fixture.url("one"))
    app.wait(lambda: app.spaces() == ["Home"], 15, "a fresh Home Space")
    app.wait(lambda: json.loads(spaces_file(app).read_text())["version"] == 1, 10, "file rewritten")
    app.wait(lambda: app.titles() == ["one"], 10, "tabs unaffected")
