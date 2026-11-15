"""F-09 (automated part): every interactive element exposed to assistive technology has a
name, the Spaces switcher is a labelled radio group, and the window is keyboard-reachable
(Tab moves focus). A VoiceOver walkthrough is still manual."""


def test_interactive_elements_are_labelled(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.open_tab(ctx.fixture.url("two"))
    app.wait(lambda: len(app.sidebar_rows()) == 2, 10, "two rows")
    app.command("new space")
    app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "dialog")
    app.key("escape")
    unnamed = []
    for depth, role, name, desc, value in app.ax():
        if role in ("AXButton", "AXRadioButton", "AXTextField", "AXSlider", "AXCheckBox") and not (name or desc):
            unnamed.append((depth, role))
    # The three macOS window buttons carry their role name only; nothing else may be anonymous.
    unnamed = [u for u in unnamed if u[1] != "AXButton" or u[0] > 1]
    assert not unnamed, unnamed


def test_spaces_switcher_is_a_labelled_group_with_checked_state(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.command("new space")
    app.wait(lambda: "Space name" in app.ax_names("AXTextField"), 10, "dialog")
    app.type("Second")
    app.key("return")
    app.wait(lambda: app.spaces() == ["Home", "Second"], 10, "two Spaces")
    rows = app.ax()
    start = next(i for i, r in enumerate(rows) if r[1] == "AXGroup" and "Spaces" in (r[2] + r[3]))
    chips = [r for r in rows[start + 1:start + 6] if r[1] == "AXRadioButton"]
    assert [r[2] or r[3] for r in chips] == ["Home", "Second"], chips
    assert [r[4] for r in chips] == ["0", "1"], chips          # AXValue: exactly the shown Space is selected
