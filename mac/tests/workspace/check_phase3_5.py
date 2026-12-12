"""Real-app check for Phase 3–5a (NEXT_GEN_SPEC 9.1, 9.2, 9.3, 10.3, D-17).

Covers what can be driven without a keyboard (keystrokes would reach
whatever app is in front on the owner's Mac): AX on the test instance's
PID, CDP into its own pages, and reads of its workspace database.

  C11 Paths: Explore Another Path, Compare With (split), switch, Close This
      Path, its toast's Undo.
  C12 Evidence: Keep as Evidence from the page's context menu (text
      selected), the "Evidence · N" menu's Open. Trails: two pages used one
      after the other leave a trail edge.
  C13 Recipes: Save as Recipe, New… › From Recipe › New Activity.
      (Share a Scene writes the clipboard: only with --clipboard, which
      saves and restores its plain text.)
  C05 Per-window Space (D-17): a second window gets its own Space; asking
      it for the first window's Space offers Move Here.

Not covered: Workspace Sync (needs two browsers and a sync server), Ready
(needs 20+ past resumes), Reflex R4 (two idle hours), Open Scene from
Clipboard (the command bar needs typing).

Isolated fresh profile per run, synthetic pages on 127.0.0.1.
Run: python3 mac/tests/workspace/check_phase3_5.py /tmp/ramosus-p35 [--clipboard]
Prints one line per step and a RESULTS line.
"""
import json
import os
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "e2e"))
import driver  # noqa: E402
from check_phase2_docking import act, q, start  # noqa: E402

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
CLIPBOARD = "--clipboard" in sys.argv[2:]
HERE = Path(__file__).resolve().parent
os.environ["RAMOSUS_APP"] = ("/Volumes/Development/ramosus-verify/root78/"
                             "build/src/out/Default/Ramosus.app")
FEAT = ["--enable-features=RamosusWorkspace,RamosusMoveToFront,"
        "RamosusTrails,RamosusWorkspaceSpaces",
        "--no-proxy-server", "--enable-logging=stderr"]


def ax_names(app):
    out = driver.osa(str(HERE / "ax_rows.js"), str(app.proc.pid),
                     language="JavaScript")
    return [line.split("\t")[1] for line in out.splitlines() if "\t" in line]


def target(app, title):
    return next(t for t in app.tabs() if t["title"] == title)


def activate(app, title):
    ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"])
    ws.call("Target.activateTarget", {"targetId": target(app, title)["id"]})
    ws.close()


def navigate(app, tab, url):
    ws = driver.CDP(tab["webSocketDebuggerUrl"])
    ws.call("Page.navigate", {"url": url})
    ws.close()


def visible(app, title):
    ws = driver.CDP(target(app, title)["webSocketDebuggerUrl"])
    value = ws.call("Runtime.evaluate", {
        "expression": "document.visibilityState",
        "returnByValue": True})["result"]["value"]
    ws.close()
    return value == "visible"


def menu(app, *labels):
    """Opens the first Activity's options and walks `labels` (AXPress on a
    submenu's item opens it)."""
    act(app, "AXButton", "Activity options")
    time.sleep(0.8)
    for label in labels:
        act(app, "AXMenuItem", label)
        time.sleep(0.8)


def right_click_selection(app, title):
    """Selects the page's <h1> and right-clicks it through the page's own
    input pipeline. The context menu runs a nested loop until it closes, so
    the press is sent from a thread; returns that thread."""
    tab = target(app, title)
    ws = driver.CDP(tab["webSocketDebuggerUrl"])
    rect = ws.call("Runtime.evaluate", {
        "expression": (
            "(() => { const h = document.querySelector('h1');"
            " const r = document.createRange(); r.selectNodeContents(h);"
            " const s = getSelection(); s.removeAllRanges(); s.addRange(r);"
            " const b = h.getBoundingClientRect();"
            " return [b.left + b.width / 2, b.top + b.height / 2]; })()"),
        "returnByValue": True})["result"]["value"]
    ws.close()
    x, y = rect

    def press():
        c = driver.CDP(tab["webSocketDebuggerUrl"])
        try:
            for kind in ("mousePressed", "mouseReleased"):
                c.call("Input.dispatchMouseEvent", {
                    "type": kind, "x": x, "y": y, "button": "right",
                    "clickCount": 1})
        except driver.DriverError:
            pass
        finally:
            c.close()

    thread = threading.Thread(target=press, daemon=True)
    thread.start()
    return thread


def window_of(app, title):
    ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"])
    try:
        return ws.call("Browser.getWindowForTarget",
                       {"targetId": target(app, title)["id"]})["windowId"]
    finally:
        ws.close()


def spaces_file(app):
    path = app.profile / "Default" / "Ramosus Spaces.json"
    return json.loads(path.read_text()) if path.exists() else {}


def onscreen(app):
    """Whether the test window is on screen (the current Space): AX and
    window capture see nothing of a window on another Space."""
    rows = subprocess.run([str(app._winid()), "Ramosus"], capture_output=True,
                          text=True).stdout.split("\n")
    return any(r.split()[1:2] == [str(app.proc.pid)] for r in rows if r.strip())


R = {}


def crashed():
    """The test instance died: say so with its FATAL line, and stop."""
    if app.proc.poll() is None:
        return False
    fatal = [line for line in app.log.read_text(errors="replace").splitlines()
             if "FATAL" in line or "Check failed" in line]
    print("BROWSER CRASHED:", fatal[:1] or "(no FATAL line in the log)",
          flush=True)
    return True


def step(name, body):
    if crashed():
        R[name] = "crashed"
        print(f"{name}: crashed (not run)", flush=True)
        return
    if not onscreen(app):
        print(f"{name}: waiting — the test window is off screen (another "
              "Space). Switch to it and stay there until RESULTS.", flush=True)
        deadline = time.time() + 90
        while not onscreen(app) and time.time() < deadline:
            time.sleep(2)
        if not onscreen(app):
            R[name] = "offscreen"
            print(f"{name}: offscreen (not run)", flush=True)
            return
    try:
        R[name] = bool(body())
    except Exception:  # noqa: BLE001 — keep going; the next steps still tell.
        R[name] = False
        (ROOT / f"{name}.err.txt").write_text(
            traceback.format_exc() + f"\nwindow on screen: {onscreen(app)}\n")
        try:
            (ROOT / f"{name}.ax.txt").write_text("\n".join(ax_names(app)))
        except Exception:  # noqa: BLE001
            pass
    print(f"{name}: {R[name]}", flush=True)


ACTIVITY_PAGES = ("/source.html", "/elsewhere.html", "/alternative.html")


def activity_tab():
    """The Activity's tab, by URL (a tab just restored may not have its
    title yet)."""
    for t in app.tabs():
        if t.get("type") == "page" and any(n in t["url"]
                                           for n in ACTIVITY_PAGES):
            return t
    raise driver.DriverError("no Activity tab")


def activate_tab(t):
    ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"])
    ws.call("Target.activateTarget", {"targetId": t["id"]})
    ws.close()


def open_pages_of(path_id):
    """Pages of a path (not archived), and whether each has a tab open."""
    urls = [u for (u,) in q(app.profile, "select url from page where "
                            f"container = 3 and path_id = '{path_id}'")]
    tabs = [t["url"] for t in app.tabs()]
    return [(u, any(t.split("#")[0] == u.split("#")[0] for t in tabs))
            for u in urls]


fx = driver.Fixture()
app = driver.App(ROOT, time.strftime("p-%Y%m%d-%H%M%S"), 9661)
try:
    start(app, fx.url("today"), extra=FEAT)
    app.wait(lambda: "today" in {t["title"] for t in app.tabs()}, 60,
             "loaded (127.0.0.1 page)")
    print("Keep the test window's Space in front until RESULTS (AX and "
          "capture cannot see another Space).", flush=True)
    deadline = time.time() + 15
    while not ax_names(app) and time.time() < deadline:
        time.sleep(1)
    if not ax_names(app):
        print("AX sees no test window: it is probably on another Space "
              "(e.g. behind a full-screen app). Run from a desktop Space.")
        raise SystemExit(2)

    # ---- An Activity with one page (the setup for C11/C12/C13) -------------
    def make_activity():
        act(app, "AXButton", "New…")
        time.sleep(0.8)
        act(app, "AXMenuItem", "New Activity")
        time.sleep(1)
        act(app, "AXButton", "Create")
        time.sleep(1.5)
        blank = next(t for t in app.tabs()
                     if "newtab" in t["url"] or t["title"] in ("New Tab", ""))
        navigate(app, blank, fx.url("source"))
        app.wait(lambda: "source" in {t["title"] for t in app.tabs()}, 30,
                 "source loaded")
        time.sleep(1.5)
        rows = q(app.profile, "select a.id, a.current_path_id from activity a")
        return len(rows) == 1 and q(app.profile,
                                    "select count(*) from page where title = "
                                    "'source' and container = 3")[0][0] == 1
    step("activity_ready", make_activity)
    activity = (q(app.profile, "select id, current_path_id from activity")
                or [("", "")])[0]
    main_path = activity[1]

    # ---- C12 Evidence -------------------------------------------------------
    def keep_evidence():
        activate(app, "source")
        time.sleep(1)
        thread = right_click_selection(app, "source")
        time.sleep(1.5)
        try:
            act(app, "AXMenuItem", "Keep as Evidence in", tries=12)
        except driver.DriverError:
            # Say what the menu had (if it showed), then close it.
            (ROOT / "context-menu.txt").write_text(
                driver.osa(str(HERE / "ax_menu_items.js"), str(app.proc.pid),
                           "close", language="JavaScript") or "(no menu)")
            raise
        finally:
            thread.join(10)
        time.sleep(1.5)
        rows = q(app.profile, "select quote, url, path_id from evidence")
        print("   evidence rows:", rows)
        return (len(rows) == 1 and rows[0][0] == "source" and
                rows[0][1].endswith("/source.html") and rows[0][2] == main_path)
    step("evidence_kept", keep_evidence)

    def open_evidence():
        # Leave the page, then Open goes back to the passage.
        navigate(app, target(app, "source"), fx.url("elsewhere"))
        app.wait(lambda: "elsewhere" in {t["title"] for t in app.tabs()}, 30,
                 "elsewhere loaded")
        time.sleep(1)
        menu(app, "Evidence · 1", "“source”", "Open")
        time.sleep(2)
        urls = [t["url"] for t in app.tabs()]
        print("   tabs after Open:", urls)
        # A new tab on the page; its URL keeps the text fragment unless
        # Chromium strips the directive from what DevTools reports.
        return any("/source.html" in u for u in urls)
    step("evidence_opens_passage", open_evidence)

    # ---- C11 Paths ----------------------------------------------------------
    def explore():
        activate_tab(activity_tab())
        time.sleep(1)
        before = open_pages_of(main_path)
        menu(app, "Explore Another Path")
        time.sleep(2)
        paths = q(app.profile, "select id, parent_id, status from path "
                               f"where activity_id = '{activity[0]}'")
        current = q(app.profile, "select current_path_id from activity")[0][0]
        time.sleep(2)  # A live tab finishes closing after its unload.
        print("   paths:", paths, "current:", current)
        print("   Main's pages before/after:", before, open_pages_of(main_path))
        return len(paths) == 2 and current != main_path and \
            len(open_pages_of(main_path)) == len(before)
    step("path_explored", explore)

    def diverge_and_compare():
        # The new path's page goes somewhere else; then compare with Main.
        here = activity_tab()
        navigate(app, here, fx.url("alternative"))
        app.wait(lambda: "alternative" in {t["title"] for t in app.tabs()},
                 30, "alternative loaded")
        time.sleep(1.5)
        menu(app, "Compare With", "Main")
        time.sleep(3)
        titles = [t["title"] for t in app.tabs()]
        print("   tabs while comparing:", titles)
        main_title = next((t for t in titles
                           if t in ("source", "elsewhere")), None)
        return (main_title is not None and visible(app, "alternative") and
                visible(app, main_title))
    step("compare_splits", diverge_and_compare)
    if onscreen(app):
        app.screenshot(ROOT / "c11-compare.png")

    def switch_to_main():
        menu(app, "Paths", "Main")
        time.sleep(3)
        pages = open_pages_of(main_path)
        print("   Main's pages after switching to it:", pages)
        return q(app.profile, "select current_path_id from activity")[0][0] \
            == main_path and pages and all(o for _, o in pages)
    step("path_switch_to_main", switch_to_main)

    def close_path():
        other = q(app.profile, "select id from path where parent_id is not "
                               f"null and activity_id = '{activity[0]}'")[0][0]
        # Back to the explored path, close it, then Undo.
        title = q(app.profile, f"select title from path where id = '{other}'")[0][0]
        menu(app, "Paths", title)
        time.sleep(3)
        if q(app.profile, "select current_path_id from activity")[0][0] \
                != other:
            print("   could not switch back to the explored path")
            return False
        menu(app, "Close This Path")
        time.sleep(3)
        closed = q(app.profile, f"select status from path where id = '{other}'")
        current = q(app.profile, "select current_path_id from activity")[0][0]
        print("   after close: status", closed, "current is main",
              current == main_path)
        R["path_closed"] = bool(closed) and closed[0][0] != 0 and \
            current == main_path
        act(app, "AXButton", "Undo", tries=12)
        time.sleep(3)
        reopened = q(app.profile,
                     f"select status from path where id = '{other}'")
        pages = open_pages_of(other)
        print("   after Undo: status", reopened, "its pages:", pages,
              "Main's pages:", open_pages_of(main_path))
        # Back, with its tab open again, and Main still has its pages.
        return bool(reopened) and reopened[0][0] == 0 and pages and \
            all(o for _, o in pages) and open_pages_of(main_path)
    step("path_close_undo", close_path)

    # ---- C13 Recipes --------------------------------------------------------
    def recipe():
        menu(app, "Save as Recipe")
        time.sleep(1.5)
        recipes = q(app.profile, "select name from recipe")
        print("   recipes:", recipes)
        if len(recipes) != 1:
            return False
        before = q(app.profile, "select count(*) from activity")[0][0]
        act(app, "AXButton", "New…")
        time.sleep(0.8)
        act(app, "AXMenuItem", "From Recipe")
        time.sleep(0.8)
        act(app, "AXMenuItem", recipes[0][0])
        time.sleep(0.8)
        act(app, "AXMenuItem", "New Activity")
        time.sleep(3)
        after = q(app.profile, "select count(*) from activity")[0][0]
        print("   activities before/after:", before, after)
        return after == before + 1
    step("recipe_new_activity", recipe)

    if CLIPBOARD:
        def share_markdown():
            saved = subprocess.run(["pbpaste"], capture_output=True).stdout
            try:
                menu(app, "Share Scene", "Copy as Markdown")
                time.sleep(1)
                text = subprocess.run(["pbpaste"], capture_output=True,
                                      text=True).stdout
                print("   shared markdown:", text[:200].replace("\n", " | "))
                return "127.0.0.1" in text and text.lstrip().startswith("#")
            finally:
                subprocess.run(["pbcopy"], input=saved)
        step("share_markdown", share_markdown)

    # ---- C12 Trails ---------------------------------------------------------
    def trail():
        app.open_tab(fx.url("trail-a"))
        app.open_tab(fx.url("trail-b"))
        app.wait(lambda: {"trail-a", "trail-b"} <=
                 {t["title"] for t in app.tabs()}, 30, "trail pages")
        for name in ("trail-a", "trail-b"):
            activate(app, name)
            time.sleep(2)
        time.sleep(1.5)
        edges = q(app.profile, "select from_key, to_key, count from trail_edge")
        print("   trail edges:", edges)
        return any(f.endswith("/trail-a.html") and t.endswith("/trail-b.html")
                   for f, t, _ in edges)
    step("trail_edge", trail)

    # ---- C05 Per-window Space (D-17) ----------------------------------------
    def second_window():
        first = window_of(app, "today") if any(
            t["title"] == "today" for t in app.tabs()) else None
        ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"])
        created = ws.call("Target.createTarget",
                          {"url": "chrome://newtab/", "newWindow": True})
        R["_second"] = ws.call("Browser.getWindowForTarget", {
            "targetId": created["targetId"]})["windowId"]
        ws.close()
        time.sleep(4)
        spaces = spaces_file(app).get("spaces", [])
        names = ax_names(app)
        print("   spaces:", [s.get("name") for s in spaces],
              "own-Space toast:",
              any(n.startswith("This window has its own Space") or
                  "has its own Space" in n for n in names))
        R["_first"] = first
        return len(spaces) >= 2 and first != R["_second"]
    step("second_window_own_space", second_window)
    if onscreen(app):
        app.screenshot(ROOT / "c05-second-window.png")

    def move_here():
        app.press_space("Home")
        time.sleep(1)
        # The toast stays about 6 s: press at once (the press is the proof
        # it was offered).
        try:
            act(app, "AXButton", "Move Here", tries=6)
        except driver.DriverError:
            print("   Move Here not found within the toast's 6 s")
            return False
        R["move_here_offered"] = True
        time.sleep(3)
        # Home (its page "today") is now in the second window.
        today_window = window_of(app, "today")
        print("   'today' window:", today_window, "second window:",
              R["_second"])
        return today_window == R["_second"]
    step("move_here_moves_space", move_here)
finally:
    print("RESULTS", json.dumps({k: v for k, v in R.items()
                                 if not k.startswith("_")}))
    try:
        app.quit()
    except Exception:  # noqa: BLE001
        app.kill()
    fx.stop()
