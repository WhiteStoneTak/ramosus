"""Scratch: Later, Activities (new, link opener, pause, resume), Clear. AX + DevTools only."""
import json, os, shutil, sqlite3, subprocess, sys, tempfile, time, urllib.request
from pathlib import Path
sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
HERE = Path(__file__).resolve().parent  # ax_act.js lives here
ROOT = Path(sys.argv[1]); ROOT.mkdir(parents=True, exist_ok=True)
os.environ["RAMOSUS_APP"] = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app"
FEAT = ["--enable-features=RamosusWorkspace,RamosusMoveToFront", "--no-proxy-server", "--ramosus-workspace-log", "--enable-logging=stderr"]

def q(profile, sql):
    src = profile / "Default" / "Ramosus Workspace.db"
    tmp = Path(tempfile.mkdtemp(dir=ROOT)) / "w.db"
    for suf in ("", "-wal"):
        if Path(str(src) + suf).exists(): shutil.copy(str(src) + suf, str(tmp) + suf)
    c = sqlite3.connect(str(tmp)); r = c.execute(sql).fetchall(); c.close(); return r

def pages(app): return q(app.profile, "select container, title, nav_hash is not null, was_live, activity_id is not null, kept from page order by container, activity_id, kept desc, pos")
def act(app, role, label, action="AXPress", tries=24):
    for _ in range(tries):
        if driver.osa(str(HERE / "ax_act.js"), str(app.proc.pid), role, label, action, language="JavaScript") == "ok": return
        time.sleep(0.5)
    raise driver.DriverError(f"no {role} {label!r}")
def rows(app):
    for _ in range(5):
        try: return [(r[1], r[2] or r[3]) for r in app.ax_outside_spaces() if r[1] in ("AXButton", "AXRadioButton", "AXHeading")]
        except driver.DriverError: time.sleep(1)
    return ["(AX unavailable)"]
def step(label, app):
    print(f"--- {label}"); [print("   ", p) for p in pages(app)]; print("    AX:", [x for x in rows(app) if x[1] not in ("Back","Forward","Reload","Toggle sidebar","Copy link","close button","full screen button","minimize button")])

fx = driver.Fixture()
app = driver.App(ROOT, "p", 9541)
try:
    app.start(*[fx.url(n) for n in ("one", "two", "three", "four", "five")], extra=FEAT)
    started = time.time(); reloaded = [False]
    def loaded():
        titles = [t["title"] for t in app.tabs()]
        if "five" in titles: return True
        if not reloaded[0] and time.time() - started > 15:
            reloaded[0] = True
            for t in app.tabs():
                if not t["title"]:
                    try:
                        ws = driver.CDP(t["webSocketDebuggerUrl"]); ws.call("Page.reload"); ws.close()
                    except Exception: pass
        return False
    app.wait(loaded, 60, "pages loaded")
    app.wait(lambda: any(x[1] == "five" for x in rows(app) if isinstance(x, tuple)), 30, "tab rows")
    time.sleep(1)
    # Later via the tab's context menu (AXShowMenu, no mouse)
    act(app, "AXRadioButton", "three", "AXShowMenu"); time.sleep(0.8)
    act(app, "AXMenuItem", "Save for Later"); time.sleep(1.5)
    step("after Save for Later (three)", app)
    # New Activity from the footer's New… menu
    act(app, "AXButton", "New…"); time.sleep(0.8)
    act(app, "AXMenuItem", "New Activity"); time.sleep(1.0)
    act(app, "AXButton", "Create"); time.sleep(1.5)
    step("after New Activity", app)
    # The Activity's blank tab -> a page; then a link opened from it (opener)
    blank = next(t for t in app.tabs() if t["url"].startswith("chrome://newtab") or t["title"] in ("New Tab", ""))
    ws = driver.CDP(blank["webSocketDebuggerUrl"]); ws.call("Page.navigate", {"url": fx.url("act1")}); ws.close(); time.sleep(1.5)
    ws = app.tab_cdp("act1"); ws.call("Runtime.evaluate", {"expression": f"window.open('{fx.url('act2')}')", "userGesture": True}); ws.close(); time.sleep(2)
    step("after link from Activity page", app)
    app.screenshot(ROOT / "activity_open.png")
    # Pause via the header's options
    act(app, "AXButton", "Activity options"); time.sleep(0.8)
    act(app, "AXMenuItem", "Pause"); time.sleep(2)
    step("after Pause", app)
    app.screenshot(ROOT / "activity_paused.png")
    act(app, "AXButton", "Resume Untitled Activity"); time.sleep(3)
    step("after Resume", app)
    # Clear Today
    act(app, "AXButton", "Clear"); time.sleep(2)
    step("after Clear", app)
    print("checkpoints", q(app.profile, "select reason, label from checkpoint order by at"))
    app.screenshot(ROOT / "after_clear.png")
    app.quit(); time.sleep(1)
    app2 = driver.App(ROOT, "p", 9541); app2.start(extra=FEAT); time.sleep(4)
    step("after restart", app2)
    app2.screenshot(ROOT / "restart.png")
    app2.quit()
finally:
    try: app.kill()
    except Exception: pass
    fx.stop()
