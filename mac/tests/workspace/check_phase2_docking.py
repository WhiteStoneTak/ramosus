"""Scratch: Gecko Docking (Peek -> split without reload), Scene record, Float, Pause/Resume split."""
import os, shutil, sqlite3, sys, tempfile, time
from pathlib import Path
sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
HERE = Path(__file__).resolve().parent
ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else "tmp"); ROOT.mkdir(parents=True, exist_ok=True)
os.environ["RAMOSUS_APP"] = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app"
FEAT = ["--enable-features=RamosusWorkspace,RamosusMoveToFront", "--no-proxy-server", "--ramosus-workspace-log", "--enable-logging=stderr"]

def q(profile, sql):
    src = profile / "Default" / "Ramosus Workspace.db"
    tmp = Path(tempfile.mkdtemp(dir=ROOT)) / "w.db"
    for suf in ("", "-wal"):
        if Path(str(src) + suf).exists(): shutil.copy(str(src) + suf, str(tmp) + suf)
    c = sqlite3.connect(str(tmp)); r = c.execute(sql).fetchall(); c.close(); return r
def start(app, *urls, extra=None):
    """driver.App.start with a longer wait for the first window (this Mac
    sometimes takes >20 s)."""
    try:
        app.start(*urls, extra=extra)
    except AssertionError:
        app.wait(lambda: app.window_count() >= 1, 120, "no window (long wait)")

def act(app, role, label, action="AXPress", tries=8):
    for _ in range(tries):
        try:
            if driver.osa(str(HERE / "ax_act.js"), str(app.proc.pid), role, label, action, language="JavaScript") == "ok": return
        except driver.DriverError: pass
        time.sleep(0.5)
    raise driver.DriverError(f"no {role} {label!r}")
def rows(app):
    for _ in range(5):
        try: return [(r[1], r[2] or r[3]) for r in app.ax_outside_spaces() if r[1] in ("AXButton", "AXRadioButton", "AXHeading")]
        except driver.DriverError: time.sleep(1)
    return []
def probe(app, match):
    for t in app._json("/json"):
        if match in t["url"]:
            ws = driver.CDP(t["webSocketDebuggerUrl"])
            try: return ws.call("Runtime.evaluate", {"expression": "window.__probe || null", "returnByValue": True})["result"].get("value")
            finally: ws.close()
    return "(no target)"
def set_probe(app, match, value):
    for t in app._json("/json"):
        if match in t["url"]:
            ws = driver.CDP(t["webSocketDebuggerUrl"]); ws.call("Runtime.evaluate", {"expression": f"window.__probe='{value}'"}); ws.close(); return True
    return False
def db(app, label):
    print(f"--- {label}")
    for r in q(app.profile, "select container, title, activity_id is not null, kept, was_live from page order by container, pos"): print("   ", r)
    print("    scenes", q(app.profile, "select layout, round(ratio,2), start_page_id is not null, end_page_id is not null, focused from scene"))

if __name__ == "__main__":
    fx = driver.Fixture()
    app = driver.App(ROOT, "p", 9581)
    try:
        app.start(fx.url("one"), extra=FEAT)
        app.wait(lambda: "one" in [t["title"] for t in app.tabs()], 30, "loaded")
        act(app, "AXButton", "New…"); time.sleep(0.8)
        act(app, "AXMenuItem", "New Activity"); time.sleep(1.0)
        act(app, "AXButton", "Create"); time.sleep(1.5)
        blank = next(t for t in app.tabs() if t["title"] in ("New Tab", "") or "newtab" in t["url"])
        ws = driver.CDP(blank["webSocketDebuggerUrl"]); ws.call("Page.navigate", {"url": fx.url("peeklink")}); ws.close()
        app.wait(lambda: "peeklink" in [t["title"] for t in app.tabs()], 20, "peeklink")
        time.sleep(1)
        app.click_in_page("peeklink", 60, 40, alt=True); time.sleep(2.5)
        print("targets after alt-click:", [(t["type"], t["title"]) for t in app._json("/json")])
        print("set probe:", set_probe(app, "target.html", "P-123"), probe(app, "target.html"))
        app.screenshot(ROOT / "peek.png")
        act(app, "AXButton", "Dock Left"); time.sleep(2)
        print("probe after Dock Left:", probe(app, "target.html"))
        db(app, "after Dock Left")
        app.screenshot(ROOT / "docked.png")
        act(app, "AXRadioButton", "target", "AXShowMenu"); time.sleep(0.8)
        act(app, "AXMenuItem", "Float into Peek"); time.sleep(2)
        print("probe after Float:", probe(app, "target.html"))
        app.screenshot(ROOT / "floated.png")
        act(app, "AXButton", "Open in Split View"); time.sleep(2)
        print("probe after Dock Right:", probe(app, "target.html"))
        db(app, "after Dock Right")
        act(app, "AXButton", "Activity options"); time.sleep(0.8)
        act(app, "AXMenuItem", "Pause"); time.sleep(2)
        db(app, "after Pause")
        act(app, "AXButton", "Resume Untitled Activity"); time.sleep(4)
        db(app, "after Resume")
        print("AX:", [x for x in rows(app) if x[0] == "AXRadioButton"])
        app.screenshot(ROOT / "resumed.png")
        app.quit()
    finally:
        try: app.kill()
        except Exception: pass
        fx.stop()
