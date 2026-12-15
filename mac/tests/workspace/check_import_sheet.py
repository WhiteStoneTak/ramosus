"""Real-app check: the Arc import sheet, everything in one window (one
profile, PROFILES_SPEC 2026-12-15), importing again without doubles, Space
switches that never change windows, and the Space gallery. Mouse-free.

  python3 mac/tests/workspace/check_import_sheet.py /tmp/ramosus-import-sheet

A synthetic Arc export (two Arc profiles; one of them has a Space synced from
another Mac) and a synthetic Arc Local State (profile names) are passed with
--ramosus-import-arc-file / --ramosus-import-arc-local-state; the browser
never reads Arc's own folder.
  sheet_choose      the import sheet opens ("Import from Arc"), one row per
                    Arc profile ("Personal", "Work")
  sheet_done        Return imports; the sheet ends ("Arc imported", Done)
  one_window        afterwards exactly one window is on screen
  no_new_profile    no profile folder was added: both Arc profiles' Spaces
                    (Work's two, one synced from another Mac) are in this one
  no_starter_space  Arc's Spaces (Today, Reading, Projects, Clients) are all
                    this window's own chips (no other-profile mark); the
                    Home already here keeps its open page and is not doubled
  reimport_same     importing again adds no profile folder and no chip
  switch_in_place   choosing each of the four Spaces keeps exactly one window,
                    the same one, and the chips keep their order
  gallery           the Space list opens as the gallery, with a "…" (Space
                    options) on each tile
  delete_space      a Space can be deleted from its chip's menu
                    (Delete Space… → Delete Space), and is gone
  clean_quit        (informational: quitting is slow on 8103.78 builds too)
Screenshots (window only): choose.png, done.png, bar.png, gallery.png.
Keep the test window's Space in front until RESULTS.
"""
import json
import re
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0] / "e2e"))
import driver  # noqa: E402
from check_phase2_docking import act, start  # noqa: E402

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
FLAGS = ["--no-proxy-server", "--enable-logging=stderr"]
SPACE_NAMES = ("Home", "Today", "Reading", "Projects", "Clients")


def custom(machine):
    return {"custom": {"_0": {"directoryBasename": "Profile 1",
                              "machineID": machine}}}


def color(r, g, b):
    return {"windowTheme": {"background": {"single": {"_0": {"style": {
        "color": {"_0": {"blendedSingleColor": {"_0": {"color": {
            "red": r, "green": g, "blue": b, "alpha": 1}}}}}}}}}}}


def export(fx):
    u = fx.url
    items = []
    for cid, tid, page in (("C1", "t1", "gamma"), ("C2", "t2", "delta"),
                           ("C3", "t3", "epsilon"), ("C4", "t4", "zeta")):
        items += [cid, {"id": cid, "childrenIds": [tid]},
                  tid, {"id": tid, "title": page,
                        "data": {"tab": {"savedURL": u(page)}}}]
    spaces = [
        "S1", {"id": "S1", "title": "Projects", "profile": custom("mac-a"),
               "containerIDs": ["pinned", "C1"],
               "customInfo": {"iconType": {"emoji_v2": "🚀"}, **color(0.2, 0.4, 0.95)}},
        "S2", {"id": "S2", "title": "Today", "profile": {"default": True},
               "containerIDs": ["pinned", "C2"],
               "customInfo": {"iconType": {"icon": "house"}, **color(0.95, 0.5, 0.2)}},
        "S3", {"id": "S3", "title": "Reading", "profile": {"default": {}},
               "containerIDs": ["pinned", "C3"],
               "customInfo": {"iconType": {"emoji_v2": "📚"}, **color(0.2, 0.7, 0.4)}},
        # Synced from another Mac: same folder, other machineID.
        "S4", {"id": "S4", "title": "Clients", "profile": custom("mac-b"),
               "containerIDs": ["pinned", "C4"],
               "customInfo": {"iconType": {"icon": "planet"}, **color(0.6, 0.3, 0.9)}},
    ]
    return {"firebaseSyncState": {"syncData": {"orderedSpaceIDs": {
                "value": ["S2", "S3", "S1", "S4"]}}},
            "sidebar": {"containers": [{"global": {}},
                                       {"items": items, "spaces": spaces}]}}


LOCAL_STATE = {"profile": {"info_cache": {"Default": {"name": "Personal"},
                                          "Profile 1": {"name": "Work"}}}}


def texts(app):
    try:
        return driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                          str(app.proc.pid), language="JavaScript")
    except driver.DriverError:
        return ""


def window_names(app):
    script = ('tell application "System Events" to get name of every window '
              f'of (first process whose unix id is {app.proc.pid})')
    try:
        out = driver.osa(script)
    except driver.DriverError:
        return []
    return [n.strip() for n in out.split(", ") if n.strip()]


def wait_for(pred, timeout):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


def profile_dirs(app):
    return sorted(p.name for p in app.profile.iterdir()
                  if p.is_dir() and (p.name == "Default" or
                                     re.fullmatch(r"Profile \d+", p.name)))


def chips(app):
    """The Space chips in the bar, in order (base names, marks stripped)."""
    out = []
    for line in texts(app).splitlines():
        parts = line.split("\t")
        if len(parts) < 2 or parts[0] not in ("AXButton", "AXRadioButton"):
            continue
        base = parts[1].split(" · ")[0]
        if base in SPACE_NAMES or parts[1] in SPACE_NAMES:
            out.append(parts[1])
    return out


def shot(app, path):
    """Window-only capture; the window list can miss the window for a moment."""
    for _ in range(6):
        try:
            app.screenshot(path)
            return True
        except driver.DriverError:
            time.sleep(0.5)
    print("screenshot failed:", path.name, flush=True)
    return False


def run_import(app):
    app.command("import tabs from arc")
    # The sheet's start button (its title is painted, not an AX text).
    return wait_for(lambda: "Import 2 profiles" in texts(app), 25)


def finished(app):
    return any(l.startswith("AXButton\tDone") for l in texts(app).splitlines())


if __name__ == "__main__":
    R = {}
    fx = driver.Fixture()
    app = driver.App(ROOT, time.strftime("s-%Y%m%d-%H%M%S"), 9688)
    arc_file = ROOT / "arc-export.json"
    arc_file.write_text(json.dumps(export(fx)))
    state_file = ROOT / "arc-local-state.json"
    state_file.write_text(json.dumps(LOCAL_STATE))
    print("Keep the test window's Space in front until RESULTS.", flush=True)
    try:
        start(app, fx.url("alpha"),
              extra=FLAGS + [f"--ramosus-import-arc-file={arc_file}",
                             f"--ramosus-import-arc-local-state={state_file}"])
        app.wait(lambda: any(t["title"] == "alpha" for t in app.tabs()), 60, "alpha")
        time.sleep(2)
        before = profile_dirs(app)
        print("profiles before:", before, flush=True)

        R["sheet_choose"] = run_import(app)
        t = texts(app)
        R["sheet_choose"] = R["sheet_choose"] and "Cancel" in t
        time.sleep(1.2)  # let the sheet settle in
        shot(app, ROOT / "choose.png")
        app.key("return")
        R["sheet_done"] = wait_for(lambda: finished(app), 90)
        time.sleep(1.5)
        shot(app, ROOT / "done.png")
        names = window_names(app)
        print("windows on screen:", names, flush=True)
        R["one_window"] = len(names) == 1
        app.key("return")  # Done
        time.sleep(1.5)
        after = profile_dirs(app)
        print("profiles after:", after, flush=True)
        R["no_new_profile"] = after == before
        first_chips = chips(app)
        print("chips:", first_chips, flush=True)
        # Arc's four Spaces come in as this window's own. The Home that was
        # already here holds the open "alpha" page, so it stays (only blank
        # starter Spaces are removed) and is not doubled.
        R["no_starter_space"] = first_chips.count("Home") == 1 and \
            all(n in first_chips for n in ("Today", "Reading", "Projects",
                                           "Clients")) and \
            not any(" · " in c for c in first_chips)
        shot(app, ROOT / "bar.png")

        # Again: the same profiles and Spaces, nothing doubled.
        again = run_import(app)
        app.key("return")
        again = again and wait_for(lambda: finished(app), 90)
        app.key("return")
        time.sleep(1.5)
        R["reimport_same"] = again and profile_dirs(app) == after and \
            chips(app) == first_chips
        print("after re-import:", profile_dirs(app), chips(app), flush=True)

        # Every Space switches inside this one window: same window, same
        # chips in the same order.
        start_windows = window_names(app)
        in_place = True
        for name in ("Projects", "Clients", "Reading", "Today"):
            pressed = False
            for role in ("AXRadioButton", "AXButton"):
                try:
                    act(app, role, name, tries=4)
                    pressed = True
                    break
                except driver.DriverError:
                    pass
            time.sleep(1.5)
            now = window_names(app)
            print("switched to", name, "windows:", now, flush=True)
            in_place = in_place and pressed and len(now) == 1 and \
                len(start_windows) == 1 and chips(app) == first_chips
        R["switch_in_place"] = in_place

        # The gallery.
        app.command("all spaces")
        R["gallery"] = wait_for(lambda: "Find a Space" in texts(app), 15) and \
            "Space options" in texts(app)
        time.sleep(1.2)
        shot(app, ROOT / "gallery.png")
        app.key("escape")
        time.sleep(1)

        # A Space deleted from its chip's menu.
        target = next((c for c in chips(app) if c == "Reading"), None)
        print("deleting:", target, flush=True)
        deleted = False
        if target:
            for role in ("AXRadioButton", "AXButton"):
                try:
                    act(app, role, target, action="AXShowMenu", tries=3)
                    break
                except driver.DriverError:
                    pass
            time.sleep(1)
            try:
                act(app, "AXMenuItem", "Delete Space…", tries=4)
                time.sleep(1)
                act(app, "AXButton", "Delete Space", tries=6)
                time.sleep(1.5)
                deleted = wait_for(lambda: not any(
                    c.startswith("Reading") for c in chips(app)), 10)
            except driver.DriverError as e:
                print("delete:", e, flush=True)
        print("chips after delete:", chips(app), flush=True)
        R["delete_space"] = deleted
    except (driver.DriverError, AssertionError) as e:
        print("error:", e, flush=True)
    finally:
        try:
            app.quit()
            R["clean_quit"] = app.proc.poll() is not None and app.proc.returncode == 0
        except Exception:  # noqa: BLE001
            R["clean_quit"] = False
            app.kill()
        print("RESULTS", json.dumps(R), flush=True)
        fx.stop()
