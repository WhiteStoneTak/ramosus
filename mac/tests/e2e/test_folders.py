"""A07: folders: create, name, duplicates, restart persistence, and surviving a Space round trip."""
from driver import DriverError


def new_folder(app, name):
    app.command("new folder")
    app.wait(lambda: "Folder name" in app.ax_names("AXTextField"), 10, "the folder name field")
    app.type(name)
    app.key("return")


def test_folder_create_rename_and_restart(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    new_folder(app, "Research")
    app.wait(lambda: app.folders() == ["Research"], 10, "folder header")
    # An empty folder keeps a blank tab so it persists (documented in linux/README.md).
    assert "New Tab" in app.sidebar_tabs(), app.sidebar_tabs()
    app.quit()
    app.start()
    app.wait(lambda: app.folders() == ["Research"], 20, "folder after restart")


def test_duplicate_folder_names_are_allowed(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    new_folder(app, "Same")
    app.wait(lambda: app.folders() == ["Same"], 10, "first folder")
    # A new tab shows Ramosus's own new-tab page, whose search box takes Cmd+T's
    # place; go back to a page so the command bar opens.
    app.press("AXRadioButton", next(n for n in app.ax_names("AXRadioButton") if n.startswith("one")))
    new_folder(app, "Same")
    app.wait(lambda: app.folders() == ["Same", "Same"], 10, "two folders named alike")


def test_folder_survives_space_round_trip(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    new_folder(app, "Docs")
    app.wait(lambda: app.folders() == ["Docs"], 10, "folder")
    app.command("new space")
    app.type("Other")
    app.key("return")
    app.wait(lambda: app.spaces() == ["Home", "Other"], 10, "Other Space")
    assert app.folders() == [], app.folders()          # Docs belongs to Home.
    app.press("AXButton", "Home")
    app.wait(lambda: app.folders() == ["Docs"], 15, "folder back with its Space")
