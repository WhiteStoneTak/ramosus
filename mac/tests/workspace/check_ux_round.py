"""Real-app check for the 2026-12-12 UX round (keyboard- and mouse-free).

  python3 mac/tests/workspace/check_ux_round.py /tmp/ramosus-ux

Checks, on a fresh isolated profile:
  default_engine_google   a new profile searches with Google
  settings_five_engines   Settings > General offers Google, Bing, DuckDuckGo,
                          Brave, Perplexity
  last_tab_keeps_window   closing the only tab leaves the window, with a new tab
  empty_field_opens_bar   clicking the empty window's field opens the command
                          bar (its text field appears)
  settings_replaces_bar   opening Settings while the bar is open closes the bar
  create_space_sheet      New… > New Space… shows the sheet with its accounts
  create_space_made       Create Space (pre-filled name) adds a Space
Screenshots for the eye: about.png (Settings > About's icon), empty.png.

Not covered here (they need a real mouse; see the printed checklist): tab drag
in a smaller window, dragging a favorite out, sidebar drag-to-hide.
Keep the test window's Space in front until RESULTS.
"""
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0] / "e2e"))
import driver  # noqa: E402
from check_phase2_docking import act, start  # noqa: E402

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
FLAGS = ["--no-proxy-server", "--enable-logging=stderr"]
ENGINES = ["Google", "Bing", "DuckDuckGo", "Brave", "Perplexity"]


def ax_names(app):
    try:
        out = driver.osa(str(HERE / "ax_rows.js"), str(app.proc.pid),
                         language="JavaScript")
    except driver.DriverError:
        return []
    return [l.split("\t")[1] for l in out.splitlines() if "\t" in l]


def ax_texts(app):
    try:
        return driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                          str(app.proc.pid), language="JavaScript")
    except driver.DriverError as e:
        return f"(AX failed: {e})"


def default_keyword(app):
    prefs = app.profile / "Default" / "Preferences"
    if not prefs.exists():
        return None
    data = json.loads(prefs.read_text())
    return (data.get("default_search_provider_data", {})
                .get("template_url_data", {}).get("keyword"))


def choose_menu(pid, menu_index, prefix):
    script = f"""
function run() {{
  const p = Application('System Events').processes.whose({{unixId: {pid}}})[0];
  const items = p.menuBars[0].menuBarItems[{menu_index}].menus[0].menuItems();
  for (const item of items) {{
    let n = ''; try {{ n = item.name() || ''; }} catch (e) {{}}
    if (n.startsWith('{prefix}')) {{ item.click(); return 'ok'; }}
  }}
  return 'none';
}}"""
    return driver.osa("-e", script, language="JavaScript").strip() == "ok"


R = {}
fx = driver.Fixture()
app = driver.App(ROOT, time.strftime("p-%Y%m%d-%H%M%S"), 9681)
try:
    start(app, fx.url("page"), extra=FLAGS)
    print("Keep the test window's Space in front until RESULTS.", flush=True)
    app.wait(lambda: any(t["title"] == "page" for t in app.tabs()), 60, "page")
    time.sleep(3)

    # A new profile searches with Google (written once engines load).
    app.wait(lambda: default_keyword(app) is not None, 30, "engine prefs")
    R["default_engine_google"] = default_keyword(app) == "google.com"
    print("default engine keyword:", default_keyword(app), flush=True)

    # Settings (Ramosus > Settings…) > General: the five engines.
    try:
        choose_menu(app.proc.pid, 1, "Settings")
        time.sleep(2)
        names = ax_names(app)
        R["settings_five_engines"] = all(e in names for e in ENGINES)
        print("engines in Settings:", [e for e in ENGINES if e in names], flush=True)
        act(app, "AXButton", "About", tries=6)
        time.sleep(1.5)
        app.screenshot(ROOT / "about.png")
        act(app, "AXButton", "Close", tries=4)
    except driver.DriverError as e:
        R.setdefault("settings_five_engines", False)
        (ROOT / "settings.ax.txt").write_text("\n".join(ax_names(app)) + f"\n{e}")
    time.sleep(1)

    # New… > New Space…: the Create Space sheet, its accounts, and Create.
    try:
        act(app, "AXButton", "New…", tries=6)
        time.sleep(0.8)
        act(app, "AXMenuItem", "New Space", tries=6)
        time.sleep(1.5)
        app.screenshot(ROOT / "create-space.png")
        sheet = ax_texts(app)
        (ROOT / "create-space.txt").write_text(sheet)
        R["create_space_sheet"] = ("Create Space" in sheet and
                                   "Same accounts as" in sheet and
                                   "Separate accounts" in sheet)
        act(app, "AXButton", "Create Space", tries=4)
        time.sleep(2)
        spaces = json.loads((app.profile / "Default" / "Ramosus Spaces.json")
                            .read_text()).get("spaces", [])
        R["create_space_made"] = len(spaces) >= 2
        print("spaces after Create:", [s.get("name") for s in spaces], flush=True)
    except (driver.DriverError, FileNotFoundError, ValueError) as e:
        R.setdefault("create_space_sheet", False)
        R.setdefault("create_space_made", False)
        (ROOT / "create-space.err.txt").write_text(str(e))
    time.sleep(1)

    # Closing the only tab keeps the window, with a new tab.
    page = next(t for t in app.tabs() if t["title"] == "page")
    urllib.request.urlopen(f"http://127.0.0.1:{app.port}/json/close/{page['id']}").read()
    time.sleep(3)
    alive = app.proc.poll() is None
    tabs = [t for t in app.tabs() if t.get("type") == "page"] if alive else []
    R["last_tab_keeps_window"] = alive and app.window_count() >= 1 and len(tabs) >= 1
    print("after closing the only tab: alive", alive, "tabs",
          [t["url"] for t in tabs], flush=True)

    # The empty window's field opens the command bar in its place.
    time.sleep(1)
    app.screenshot(ROOT / "empty.png")
    try:
        act(app, "AXButton", "Search or enter address", tries=6)
        time.sleep(1.5)
        texts = ax_texts(app)
        (ROOT / "empty-after-click.txt").write_text(texts)
        R["empty_field_opens_bar"] = "AXTextField" in texts
        # Settings over the open bar: one layer at a time.
        choose_menu(app.proc.pid, 1, "Settings")
        time.sleep(2)
        after = ax_texts(app)
        (ROOT / "settings-over-bar.txt").write_text(after)
        names = ax_names(app)
        R["settings_replaces_bar"] = ("AXTextField" not in after and
                                      any(n.startswith("Close settings")
                                          for n in names))
        act(app, "AXButton", "Close settings", tries=4)
    except driver.DriverError:
        R.setdefault("empty_field_opens_bar", False)
        R.setdefault("settings_replaces_bar", False)
finally:
    print("RESULTS", json.dumps(R), flush=True)
    print("""
By hand (a real mouse), please check:
  1. In a window that is NOT maximized, drag a tab row up/down: the row moves,
     the window doesn't (also with only one tab in the Space).
  2. Click a favorite, then drag it out of the favorites onto the tab list:
     it leaves the favorites; the window doesn't minimize.
  3. Drag the sidebar's right edge far to the left and let go: the sidebar
     hides. Hover the window's left edge so it peeks, drag its edge out to
     the right and let go: it comes back at its old width.
  4. Drag a Space icon left or right along the Spaces bar: a line shows
     where it goes; let go and the order changes (a plain click still
     switches Spaces).
  5. Settings: sections clearly apart, each title lined up with its card's
     text, hints close to the row they explain (Settings > About shows the
     app icon).
  6. A site without an icon shows a globe. In dark mode a black site icon
     turns light; colourful icons stay as they are.
  7. New… > New Space…: try "Separate accounts" — a new profile window opens
     with the Space (its only Space, named as you typed); with another
     profile existing, "Accounts of …" opens the Space in that window.""")
    try:
        app.quit()
    except Exception:  # noqa: BLE001
        app.kill()
    fx.stop()
