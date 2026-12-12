"""Real-app check for the automatic rules, stage 3 (NEXT_GEN_SPEC 6.8.4, C16).

AU-08 starts as Suggest: going back and forth between two Today tabs shows
the chip "Compare side by side?"; its action splits them. Three accepts
promote the rule to Automatic (Settings file and a toast); the next pair then
splits on its own, and that toast's Undo unsplits it.

Isolated profile, local file pages, AX only on the test instance's PID.
Run: python3 mac/tests/workspace/check_auto_stage3.py /tmp/ramosus-auto3
Prints a RESULTS line.
"""
import json
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "e2e"))
import driver  # noqa: E402
from check_phase2_docking import act, start  # noqa: E402

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
HERE = Path(__file__).resolve().parent
os.environ["RAMOSUS_APP"] = ("/Volumes/Development/ramosus-verify/root78/"
                             "build/src/out/Default/Ramosus.app")
FEAT = ["--enable-features=RamosusWorkspace,RamosusMoveToFront,"
        "RamosusAutoRules", "--no-proxy-server", "--enable-logging=stderr"]
PAGES = ROOT / "pages"
PAGES.mkdir(exist_ok=True)
NAMES = ["p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7"]


def page(name):
    path = PAGES / f"{name}.html"
    path.write_text(f"<title>{name}</title><h1>{name}</h1>")
    return path.as_uri()


def target(app, title):
    return next(t for t in app.tabs() if t["title"] == title)


def activate(app, title):
    ws = driver.CDP(app._json("/json/version")["webSocketDebuggerUrl"])
    ws.call("Target.activateTarget", {"targetId": target(app, title)["id"]})
    ws.close()


def alternate(app, a, b):
    # Starts on b: if a is already the active tab (p0 is, right after
    # launch), selecting it again is no switch, and a-b-a-b-a would make
    # only three of the four AU-08 needs.
    for name in (b, a, b, a, b, a):
        activate(app, name)
        time.sleep(0.6)


def press(app, label):
    try:
        act(app, "AXButton", label, tries=20)
        return True
    except driver.DriverError:
        (ROOT / "ax-names.txt").write_text("\n".join(ax_names(app)))
        return False


def visible(app, title):
    ws = driver.CDP(target(app, title)["webSocketDebuggerUrl"])
    value = ws.call("Runtime.evaluate", {
        "expression": "document.visibilityState",
        "returnByValue": True})["result"]["value"]
    ws.close()
    return value == "visible"


def ax_names(app):
    out = driver.osa(str(HERE / "ax_rows.js"), str(app.proc.pid),
                     language="JavaScript")
    return [line.split("\t")[1] for line in out.splitlines() if "\t" in line]


def mode(app):
    path = app.profile / "Default" / "Ramosus Settings.json"
    if not path.exists():
        return None
    return json.loads(path.read_text()).get("auto_rules", {}).get(
        "side_by_side")


# A fresh profile each run: a reused one restores the last run's tabs, and
# then every title is there two or three times.
app = driver.App(ROOT, time.strftime("p-%Y%m%d-%H%M%S"), 9651)
R = {}
try:
    start(app, *[page(n) for n in NAMES], extra=FEAT)
    app.wait(lambda: set(NAMES) <= {t["title"] for t in app.tabs()}, 150,
             "loaded")
    time.sleep(1.5)
    # AX (System Events) sees no windows of an app on another Space: if the
    # test window opened behind a full-screen app, every check below would
    # fail as "no chip". Say so instead.
    deadline = time.time() + 15
    while not ax_names(app) and time.time() < deadline:
        time.sleep(1)
    if not ax_names(app):
        print("AX sees no test window: it is probably on another Space "
              "(e.g. behind a full-screen app). Run from a desktop Space.")
        raise SystemExit(2)
    for i, (a, b) in enumerate((("p0", "p1"), ("p2", "p3"), ("p4", "p5"))):
        alternate(app, a, b)
        time.sleep(1)
        names = ax_names(app)
        R[f"chip_shown_{i}"] = any(n.startswith("Compare side by side?")
                                   for n in names)
        if not press(app, "Compare side by side? Compare"):
            print(f"pair {a},{b}: no chip (AX names in ax-names.txt)")
            R[f"split_{i}"] = False
            continue
        time.sleep(1.5)
        R[f"split_{i}"] = visible(app, a) and visible(app, b)
        print(f"pair {a},{b}: chip {R[f'chip_shown_{i}']} split {R[f'split_{i}']}")
        if i == 0:
            app.screenshot(ROOT / "au08-split.png")
    time.sleep(1)
    R["promoted_to_auto"] = mode(app) == "auto"
    print("mode after three accepts:", mode(app))
    # Promoted: the next pair splits on its own, with Undo. (The promotion
    # toast took no notice slot; the automatic split needs one: wait it out
    # only if needed.)
    alternate(app, "p6", "p7")
    time.sleep(1.5)
    if not (visible(app, "p6") and visible(app, "p7")):
        print("notice slot busy; waiting…")
        time.sleep(185)
        alternate(app, "p6", "p7")
        time.sleep(1.5)
    R["auto_split"] = visible(app, "p6") and visible(app, "p7")
    app.screenshot(ROOT / "au08-auto.png")
    R["undo_pressed"] = press(app, "Undo")
    time.sleep(1.5)
    R["undo_unsplits"] = not (visible(app, "p6") and visible(app, "p7"))
finally:
    print("RESULTS", R)
    app.quit()
