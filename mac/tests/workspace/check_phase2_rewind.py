"""Scratch: Rewind through the Library (AX only)."""
import os, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent)); sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
from check_phase2_docking import act, rows, q, FEAT
ROOT = Path(sys.argv[1]); ROOT.mkdir(parents=True, exist_ok=True)
os.environ["RAMOSUS_APP"] = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app"
def pages(app): return q(app.profile, "select container, title from page order by container, pos")
def ax_all(app):
    return [(r[1], r[2] or r[3]) for r in app.ax_outside_spaces() if r[1] in ("AXButton","AXRadioButton","AXHeading","AXStaticText","AXRow","AXCell","AXGroup") and (r[2] or r[3])]
fx = driver.Fixture()
app = driver.App(ROOT, "p", 9591)
try:
    app.start(*[fx.url(n) for n in ("one","two","three","four")], extra=FEAT)
    started = time.time(); reloaded = [False]
    def loaded():
        titles = [t["title"] for t in app.tabs()]
        if "four" in titles: return True
        if not reloaded[0] and time.time() - started > 90:
            reloaded[0] = True
            print("reloading; titles were", titles)
            for t in app.tabs():
                if not t["title"]:
                    try:
                        ws = driver.CDP(t["webSocketDebuggerUrl"]); ws.call("Page.reload"); ws.close()
                    except Exception: pass
        return False
    app.wait(loaded, 150, "loaded")
    time.sleep(1)
    act(app, "AXButton", "Clear"); time.sleep(2)
    print("after Clear", pages(app))
    act(app, "AXButton", "Library"); time.sleep(1.2)
    print("library AX:", [x for x in ax_all(app) if x[0] == "AXButton"][:40])
    act(app, "AXRadioButton", "Rewind"); time.sleep(1.5)
    items = ax_all(app)
    print("rewind AX:", items[:40])
    row = next((x[1] for x in items if "Closed" in x[1] or "Cleared" in x[1]), None)
    print("row:", row)
    app.screenshot(ROOT / "rewind_list.png")
    act(app, items[[x[1] for x in items].index(row)][0], row); time.sleep(1.5)
    print("preview AX:", [x for x in ax_all(app)][:50])
    app.screenshot(ROOT / "rewind_preview.png")
    act(app, "AXButton", "Bring Back Gone Pages"); time.sleep(3)
    print("after bring back", pages(app))
    print("tabs", sorted(t["title"] for t in app.tabs() if t["type"] == "page"))
    app.quit()
finally:
    try: app.kill()
    except Exception: pass
    fx.stop()
