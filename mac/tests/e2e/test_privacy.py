"""A10 and journey 6: network calls, permission denial, downloads, site isolation.

Downloads go to a directory inside the run root (seeded into the test profile's
preferences), never the user's Downloads folder."""
import json
import re
import subprocess
import time
from pathlib import Path

from driver import DriverError


def our_pids(app):
    ps = subprocess.run(["ps", "-axo", "pid,args"], capture_output=True, text=True).stdout.splitlines()
    return [int(l.split(None, 1)[0]) for l in ps if str(app.app) in l]


def remote_endpoints(app):
    """Established or connecting TCP/UDP peers of every process of this browser."""
    pids = ",".join(str(p) for p in our_pids(app))
    out = subprocess.run(["lsof", "-nP", "-i", "-a", "-p", pids], capture_output=True, text=True).stdout
    peers = set()
    for line in out.splitlines()[1:]:
        m = re.search(r"->\[?([0-9a-fA-F:.]+?)\]?:(\d+)", line)
        if m:
            peers.add(m.group(1))
    return {p for p in peers if not (p.startswith("127.") or p in ("::1",))}


def test_no_remote_connections_at_idle_or_while_typing(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("one"))
    time.sleep(15)                                         # Startup work settles.
    assert not remote_endpoints(app), remote_endpoints(app)
    # Typing in the command bar must not reach a search engine (suggestions are off).
    app.key("t", "command")
    app.type("ramosus privacy probe")
    time.sleep(4)
    assert not remote_endpoints(app), remote_endpoints(app)
    app.key("escape")


def test_permission_prompt_can_be_denied(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("perm"))
    app.wait(lambda: "Never allow" in app.ax_names("AXButton"), 15, "a location permission prompt")
    assert app.evaluate("perm", "window.result") == "pending"   # Nothing is granted unasked.
    app.press("AXButton", "Never allow")
    app.wait(lambda: str(app.evaluate("perm", "window.result")).startswith("denied"), 10, "page told: denied")


def test_download_lands_in_the_chosen_folder(ctx):
    app = ctx.app()
    dl = app.profile.parent / "downloads"
    dl.mkdir()
    (app.profile / "Default").mkdir(parents=True)
    (app.profile / "Default" / "Preferences").write_text(json.dumps(
        {"download": {"default_directory": str(dl), "prompt_for_download": False},
         "savefile": {"default_directory": str(dl)}}))
    app.start(ctx.fixture.url("one"))
    app.navigate("one", ctx.fixture.url("download"))
    app.wait(lambda: (dl / "ramosus-e2e.bin").exists(), 15, "downloaded file")
    assert (dl / "ramosus-e2e.bin").read_text() == "synthetic download\n"


def test_sites_are_isolated(ctx):
    app = ctx.app()
    app.start(ctx.fixture.url("cookie"))
    app.wait(lambda: app.titles() == ["cookie"], 15, "page")
    assert app.evaluate("cookie", "document.cookie") == "k=v"
    # The same port on another host name is another site, with its own cookies.
    app.open_tab(ctx.fixture.url("one", host="localhost"))
    app.wait(lambda: "one" in app.titles(), 15, "second site")
    assert app.evaluate("localhost", "document.cookie") == ""
