"""Real-app check for the automatic rules, stage 1 (NEXT_GEN_SPEC 6.8, C16).

AU-02: New Activity opens no name dialog, and an empty Activity takes its
name from the first page opened in it.
AU-04: opening (typed) a page that a paused Activity holds resumes that
Activity around the same tab, without a duplicate page; the toast's Undo puts
it back.

Pages are local files (no network: loopback loads stall on this Mac; AU-04
only matches web and file pages). Isolated profile under the given root.
Run: python3 mac/tests/workspace/check_auto_stage1.py /tmp/ramosus-auto1
Prints a RESULTS line.
"""
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "e2e"))
import driver  # noqa: E402
from check_phase2_docking import act, q, start  # noqa: E402

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
os.environ["RAMOSUS_APP"] = ("/Volumes/Development/ramosus-verify/root78/"
                             "build/src/out/Default/Ramosus.app")
FEAT = ["--enable-features=RamosusWorkspace,RamosusMoveToFront,"
        "RamosusAutoRules", "--no-proxy-server", "--ramosus-workspace-log",
        "--enable-logging=stderr"]

PAGES = ROOT / "pages"
PAGES.mkdir(exist_ok=True)


def page(name, title):
    path = PAGES / f"{name}.html"
    path.write_text(f"<title>{title}</title><h1>{title}</h1>")
    return path.as_uri()


def navigate(target, url):
    ws = driver.CDP(target["webSocketDebuggerUrl"])
    ws.call("Page.navigate", {"url": url, "transitionType": "typed"})
    ws.close()


def activities(app):
    return q(app.profile, "select id, title, status from activity order by created")


def pages(app):
    return q(app.profile, "select id, container, activity_id, title, was_live "
                          "from page order by container, pos")


home = page("home", "Home")
trip = page("trip", "Kyoto trip notes")
app = driver.App(ROOT, "p", 9631)
R = {}
try:
    start(app, home, extra=FEAT)
    app.wait(lambda: any(t["title"] == "Home" for t in app.tabs()), 150, "loaded")
    time.sleep(1.5)

    # AU-02: no dialog; the empty Activity is named from its first page.
    act(app, "AXButton", "New…"); time.sleep(0.8)
    act(app, "AXMenuItem", "New Activity"); time.sleep(1.5)
    no_dialog = True
    try:
        act(app, "AXButton", "Create", tries=2)
        no_dialog = False
    except driver.DriverError:
        pass
    R["au02_no_dialog"] = no_dialog
    blank = next(t for t in app.tabs()
                 if "newtab" in t["url"] or t["title"] in ("New Tab", ""))
    navigate(blank, trip)
    time.sleep(2.5)
    acts = activities(app)
    print("activities after naming:", acts)
    R["au02_named_from_page"] = bool(acts) and acts[-1][1] == "Kyoto trip notes"

    # Pause it (by hand), then type its page's address in the Today tab.
    act(app, "AXButton", "Activity options"); time.sleep(0.8)
    act(app, "AXMenuItem", "Pause"); time.sleep(2)
    before = pages(app)
    print("pages after pause:", before)
    home_tab = next(t for t in app.tabs() if t["title"] == "Home")
    navigate(home_tab, trip)
    time.sleep(4)
    after = pages(app)
    print("pages after revisit:", after)
    trip_pages = [p for p in after if p[3] == "Kyoto trip notes"]
    R["au04_no_duplicate"] = len(trip_pages) == 1
    R["au04_tab_joined_activity"] = (len(trip_pages) == 1 and trip_pages[0][1] == 3
                                     and trip_pages[0][4] == 1)
    R["au04_still_one_tab"] = sum(1 for t in app.tabs()
                                  if t["title"] == "Kyoto trip notes") == 1
    app.screenshot(ROOT / "au04-resumed.png")

    # The toast's Undo: the tab back in Today, the Activity paused again.
    act(app, "AXButton", "Undo"); time.sleep(2.5)
    undone = pages(app)
    print("pages after Undo:", undone)
    R["au04_undo_tab_in_today"] = any(p[1] == 4 and p[3] == "Kyoto trip notes"
                                      for p in undone)
    R["au04_undo_saved_page_back"] = any(p[1] == 3 and p[4] == 1
                                         for p in undone)
finally:
    print("RESULTS", R)
    app.quit()
