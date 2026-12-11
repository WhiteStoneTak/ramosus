"""Scratch: MTF (C04), Focus (C10), Kept close, Done, Delete+Undo (C06), Space switch history (C05)."""
import os, sys, time, json
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent)); sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
from check_phase2_docking import act, q, FEAT, start
HERE = Path(__file__).resolve().parent
ROOT = Path(sys.argv[1]); ROOT.mkdir(parents=True, exist_ok=True)
os.environ["RAMOSUS_APP"] = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app"
def axrows(app):
    out = driver.osa(str(HERE / "ax_rows.js"), str(app.proc.pid), language="JavaScript")
    rows = []
    for l in out.splitlines():
        r, n, y, h = l.split("\t"); rows.append((r, n, float(y), float(h)))
    return rows
def tabrows(app):
    rs = [(n.split(" - ")[0], y, h) for r, n, y, h in axrows(app) if r == "AXRadioButton" and " - " not in n or (r == "AXRadioButton" and "Memory" in n)]
    return sorted([(n.split(" - ")[0], y, h) for r, n, y, h in axrows(app) if r == "AXRadioButton" and n.split(" - ")[0] in TITLES], key=lambda x: x[1])
def visible_order(app): return [n for n, y, h in tabrows(app) if h > 1]
def activate(app, title):
    t = next(t for t in app.tabs() if t["title"] == title)
    ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"]); ws.call("Target.activateTarget", {"targetId": t["id"]}); ws.close()
def pages(app): return q(app.profile, "select container, title, activity_id is not null, kept from page order by container, pos")
TITLES = {f"t{i}" for i in range(6)} | {"act1", "hist2", "hist1"}
class DataFixture:
    """Pages as data: URLs (no network: this Mac's loopback loads stall)."""
    def url(self, name):
        import urllib.parse
        return "data:text/html," + urllib.parse.quote(f"<title>{name}</title><h1>{name}</h1>")
    def stop(self): pass
fx = DataFixture()
app = driver.App(ROOT, "p", 9621)
R = {}
try:
    start(app, *[fx.url(f"t{i}") for i in range(6)], extra=FEAT)
    app.wait(lambda: {f"t{i}" for i in range(6)} <= {t["title"] for t in app.tabs()}, 150, "loaded")
    time.sleep(1.5)
    before = visible_order(app); print("Today before:", before)
    # MTF: use a tab at position >= 3 for over a second (pointer not over the sidebar)
    target = before[4]
    activate(app, target); time.sleep(2.5)
    after = visible_order(app); print("Today after using", target, ":", after)
    R["mtf_moves_4th_plus"] = after[0] == target
    head = after[1]; activate(app, head); time.sleep(2.5)
    after2 = visible_order(app); print("after using", head, "(in head 3):", after2)
    R["mtf_head_stable"] = after2 == after
    # Activity with a Kept tab (Move to Activity from the tab menu = Kept)
    act(app, "AXButton", "New…"); time.sleep(0.8); act(app, "AXMenuItem", "New Activity"); time.sleep(1); act(app, "AXButton", "Create"); time.sleep(1.5)
    blank = next(t for t in app.tabs() if "newtab" in t["url"] or t["title"] in ("New Tab", ""))
    ws = driver.CDP(blank["webSocketDebuggerUrl"]); ws.call("Page.navigate", {"url": fx.url("act1")}); ws.close(); time.sleep(1.5)
    act(app, "AXRadioButton", "t0", "AXShowMenu"); time.sleep(0.8); act(app, "AXMenuItem", "Move to Activity"); time.sleep(1.5)
    print("after Move to Activity", pages(app))
    R["move_to_activity_kept"] = any(p[1] == "t0" and p[0] == 3 and p[3] == 1 for p in pages(app))
    # Focus
    act(app, "AXButton", "Activity options"); time.sleep(0.8); act(app, "AXMenuItem", "Focus on This Activity"); time.sleep(1.5)
    vis = visible_order(app); print("visible while focused:", vis, [n for r, n, y, h in axrows(app) if "End Focus" in n])
    R["focus_hides_today"] = set(vis) <= {"t0", "act1"} and any("End Focus" in n for r, n, y, h in axrows(app))
    app.screenshot(ROOT / "focus.png")
    activate(app, "t3"); time.sleep(1.5)
    R["focus_ends_outside"] = "t3" in visible_order(app)
    # Kept page closed (not by Cmd+W): stays in the Activity, saved
    t = next(t for t in app.tabs() if t["title"] == "t0")
    app._json(f"/json/close/{t['id']}") if False else __import__("urllib.request").request.urlopen(f"http://127.0.0.1:{app.port}/json/close/{t['id']}").read()
    time.sleep(1.5)
    R["kept_close_stays"] = any(p[1] == "t0" and p[0] == 3 for p in pages(app))
    print("after closing kept t0", pages(app))
    # Done
    act(app, "AXButton", "Activity options"); time.sleep(0.8); act(app, "AXMenuItem", "Mark as Done"); time.sleep(2)
    R["done"] = q(app.profile, "select status from activity")[0][0] == 1 and not [n for r, n, y, h in axrows(app) if n.startswith("Resume ")]
    print("activities after Done", q(app.profile, "select title, status from activity"))
    # Delete + Undo
    act(app, "AXButton", "New…"); time.sleep(0.8); act(app, "AXMenuItem", "New Activity"); time.sleep(1); act(app, "AXButton", "Create"); time.sleep(2)
    act(app, "AXButton", "Activity options"); time.sleep(0.8); act(app, "AXMenuItem", "Delete Activity"); time.sleep(1); act(app, "AXButton", "Delete"); time.sleep(2)
    n_after_delete = q(app.profile, "select count(*) from activity")[0][0]
    act(app, "AXButton", "Undo"); time.sleep(2)
    n_after_undo = q(app.profile, "select count(*) from activity")[0][0]
    print("activities after delete/undo:", n_after_delete, n_after_undo)
    R["delete_undo"] = n_after_undo == n_after_delete + 1
    # Space switch keeps back/forward
    t = next(t for t in app.tabs() if t["title"] == "t1")
    ws = driver.CDP(t["webSocketDebuggerUrl"]); ws.call("Page.navigate", {"url": fx.url("hist1")}); time.sleep(1.5); ws.call("Page.navigate", {"url": fx.url("hist2")}); time.sleep(1.5); ws.close()
    act(app, "AXButton", "New…"); time.sleep(0.8); act(app, "AXMenuItem", "New Space"); time.sleep(1); act(app, "AXButton", "Create"); time.sleep(3)
    app.press_space("Home"); time.sleep(4)
    t = next((t for t in app.tabs() if t["title"] in ("hist2", "t1")), None)
    hist = None
    if t:
        ws = driver.CDP(t["webSocketDebuggerUrl"]); hist = ws.call("Page.getNavigationHistory"); ws.close()
    entries = [e["title"] or e["url"].rsplit("/", 1)[-1] for e in (hist or {}).get("entries", [])]
    print("history after Space round trip:", entries)
    R["space_switch_history"] = len(entries) >= 3
    app.quit()
finally:
    try: app.kill()
    except Exception: pass
    fx.stop()
print("RESULTS", json.dumps(R))
