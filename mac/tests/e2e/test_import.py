"""A11/journey 5: import a synthetic Arc export: preview, Spaces mapping, folders,
re-import without duplicates, and rejection of damaged input.

The browser reads exactly the file named by --ramosus-import-arc-file, never Arc's
own profile."""
import json

from driver import DriverError
from test_spaces import read_store, active_name


def arc_export(fixture):
    u = fixture.url
    return {"sidebar": {"containers": [{"items": [
        "P", {"id": "P", "childrenIds": ["F"]},
        "F", {"id": "F", "title": "Reading", "data": {"list": {}}, "childrenIds": ["t1", "C"]},
        "C", {"id": "C", "title": "Deep", "data": {"list": {}}, "childrenIds": ["t2"]},
        "t1", {"id": "t1", "title": "Alpha", "data": {"tab": {"savedURL": u("alpha")}}},
        "t2", {"id": "t2", "title": "Beta", "data": {"tab": {"savedURL": u("beta")}}},
        "U", {"id": "U", "childrenIds": ["u1"]},
        "u1", {"id": "u1", "title": "Loose", "data": {"tab": {"savedURL": u("loose")}}},
        "Q", {"id": "Q", "childrenIds": ["t3"]},
        "t3", {"id": "t3", "title": "Gamma", "data": {"tab": {"savedURL": u("gamma")}}},
    ], "spaces": [
        "S1", {"title": "Work", "containerIDs": ["pinned", "P", "unpinned", "U"]},
        "S2", {"title": "Play", "containerIDs": ["pinned", "Q", "unpinned"]},
    ]}]}}


def dialog_text(app):
    return " ".join((n or d) for _, r, n, d, v in app.ax() if r == "AXStaticText")


def start_with_export(ctx, name="profile", content=None):
    app = ctx.app(name)
    export = app.profile.parent / "arc-export.json"
    export.write_text(content if content is not None else json.dumps(arc_export(ctx.fixture)))
    app.start(ctx.fixture.url("one"), extra=[f"--ramosus-import-arc-file={export}"])
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    return app


def test_arc_import_preview_spaces_and_rerun(ctx):
    app = start_with_export(ctx)
    app.command("import tabs from arc")
    app.wait(lambda: "Import from Arc?" in dialog_text(app) or "Spaces," in dialog_text(app), 15, "preview dialog")
    text = dialog_text(app)
    assert "2 Spaces, 4 tabs, 2 folders and 0 favorites from Arc" in text, text
    # Cancel changes nothing.
    app.key("escape")
    app.wait(lambda: "Spaces," not in dialog_text(app), 5, "dialog closed")
    assert app.spaces() == ["Home"], app.spaces()
    # Confirm: two new Spaces, named after the source's.
    app.command("import tabs from arc")
    app.wait(lambda: "Spaces," in dialog_text(app), 15, "preview dialog again")
    app.key("return")
    app.wait(lambda: app.spaces() == ["Home", "Work", "Play"], 15, "imported Spaces")
    store = read_store(app)
    work = next(s for s in store["spaces"] if s["name"] == "Work")
    play = next(s for s in store["spaces"] if s["name"] == "Play")
    assert sorted(t["title"] for t in work["tabs"]) == ["Alpha", "Beta", "Loose"], work["tabs"]
    assert [t["title"] for t in play["tabs"]] == ["Gamma"]
    assert sum(1 for t in work["tabs"] if t.get("folder")) == 2          # Alpha and Beta are in folders
    assert active_name(store) == "Home"                                  # The window stays where it was
    assert app.titles() == ["one"]
    # The folder hierarchy arrives with the Space.
    app.press("AXButton", "Work")
    app.wait(lambda: "Reading" in app.folders() and "Deep" in app.folders(), 15, "nested folders")

    # Importing the same export again adds nothing.
    before = json.dumps(read_store(app)["spaces"], sort_keys=True)
    app.press("AXButton", "Home")
    app.wait(lambda: app.titles() == ["one"], 15, "back on Home")
    app.command("import tabs from arc")
    app.wait(lambda: "Spaces," in dialog_text(app), 15, "preview dialog third time")
    app.key("return")
    app.wait(lambda: "Spaces," not in dialog_text(app), 10, "dialog closed")
    names = [s["name"] for s in read_store(app)["spaces"]]
    assert names == ["Home", "Work", "Play"], names
    after = json.dumps(read_store(app)["spaces"], sort_keys=True)
    assert [len(s["tabs"]) for s in json.loads(after)] == [len(s["tabs"]) for s in json.loads(before)]


def test_arc_import_rejects_damaged_input(ctx):
    app = start_with_export(ctx, content="{ not json at all")
    app.command("import tabs from arc")
    import time
    time.sleep(3)
    assert "Spaces," not in dialog_text(app)           # No preview for nothing.
    assert app.spaces() == ["Home"]
    assert app.titles() == ["one"]                     # The window is untouched.
    # And a well-formed file with nothing in it.
    app.quit()
    app = start_with_export(ctx, name="profile2", content='{"sidebar":{"containers":[]}}')
    app.command("import tabs from arc")
    time.sleep(3)
    assert "Spaces," not in dialog_text(app)
    assert app.spaces() == ["Home"]
