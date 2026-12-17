"""A14/R03: the app shows Chromium's real third-party notices at
chrome://credits (releases 1-3 shipped Chromium's placeholder page)."""


def test_credits_page_is_the_real_one(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    app.wait(lambda: app.titles() == ["one"], 15, "first page")
    app.navigate("one", "chrome://credits")
    app.wait(lambda: any(t["url"].startswith("chrome://credits") for t in app.tabs()), 15, "credits page")
    count = lambda: app.evaluate("credits", "document.querySelectorAll('.product').length")
    app.wait(lambda: (count() or 0) > 100, 15, "the list of notices")
    text = app.evaluate("credits", "document.body.innerText")
    assert "sample credits page" not in text.lower(), "placeholder page"
    for name in ("Chromium", "Skia", "V8"):
        assert name in text, name
