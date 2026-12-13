"""Real-app check: Arc import with Arc-style profiles (kRamosusIdentities), and
Settings > Import listing only installed browsers. Mouse-free.

  python3 mac/tests/workspace/check_arc_import_identities.py /tmp/ramosus-arc-import

A synthetic Arc export with two Arc profiles (Default and "Personal") is passed
with --ramosus-import-arc-file; the browser never reads Arc's own folder.
  chooser             "Choose Arc profiles" appears (both preselected)
  preview             "Import Arc profiles?" appears
  one_window          when it finishes, exactly one window is on screen
  imported_chips      the bar shows the imported profiles' Spaces as chips
                      ("Work · Personal", "Default Work · Default")
  settings_import     Settings > Import shows Arc (the export makes it
                      available) and Zen / Firefox exactly when installed
  clean_quit          (informational: quitting is slow on 8103.78 builds too)
Screenshots: bar.png (after import), import.png (Settings > Import).
Keep the test window's Space in front until RESULTS.
"""
import json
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
FLAGS = ["--no-proxy-server", "--enable-logging=stderr",
         "--enable-features=RamosusIdentities,RamosusStudio"]
PERSONAL = {"custom": {"_0": {"directoryBasename": "Personal",
                              "machineID": "synthetic-machine"}}}


def export(fx):
    u = fx.url
    return {"sidebar": {"containers": [{"items": [
        "P1", {"id": "P1", "childrenIds": ["t1"]},
        "t1", {"id": "t1", "title": "gamma", "data": {"tab": {"savedURL": u("gamma")}}},
        "P2", {"id": "P2", "childrenIds": ["t2"]},
        "t2", {"id": "t2", "title": "delta", "data": {"tab": {"savedURL": u("delta")}}},
    ], "spaces": [
        "S1", {"title": "Work", "profile": PERSONAL, "containerIDs": ["pinned", "P1"]},
        "S2", {"title": "Default Work", "profile": {"default": True},
               "containerIDs": ["pinned", "P2"]},
    ]}]}}


# (check_identities.py runs on import, so its helpers are repeated here.)
def window_names(app):
    script = ('tell application "System Events" to get name of every window '
              f'of (first process whose unix id is {app.proc.pid})')
    try:
        out = driver.osa(script)
    except driver.DriverError:
        return []
    return [n.strip() for n in out.split(", ") if n.strip()]


def buttons(app):
    return [l.split("\t")[1] for l in texts(app).splitlines()
            if l.startswith("AXButton\t") or l.startswith("AXRadioButton\t")]


def press(app, label):
    for role in ("AXButton", "AXRadioButton"):
        try:
            act(app, role, label, tries=4)
            return True
        except driver.DriverError:
            pass
    return False


def wait_for(pred, timeout):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


def texts(app):
    try:
        return driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                          str(app.proc.pid), language="JavaScript")
    except driver.DriverError:
        return ""


def installed(bundle_id):
    out = subprocess.run(["mdfind", f"kMDItemCFBundleIdentifier == '{bundle_id}'"],
                         capture_output=True, text=True).stdout
    return any(line.endswith(".app") for line in out.splitlines())


if __name__ == "__main__":
    R = {}
    fx = driver.Fixture()
    app = driver.App(ROOT, time.strftime("p-%Y%m%d-%H%M%S"), 9687)
    arc_file = ROOT / "arc-export.json"
    arc_file.write_text(json.dumps(export(fx)))
    print("Keep the test window's Space in front until RESULTS.", flush=True)
    try:
        start(app, fx.url("alpha"),
              extra=FLAGS + [f"--ramosus-import-arc-file={arc_file}"])
        app.wait(lambda: any(t["title"] == "alpha" for t in app.tabs()), 60, "alpha")
        time.sleep(2)
        app.command("import tabs from arc")
        R["chooser"] = wait_for(lambda: "Choose Arc profiles" in texts(app), 20)
        app.key("return")
        R["preview"] = wait_for(lambda: "Import Arc profiles?" in texts(app), 20)
        app.key("return")
        done = wait_for(lambda: "Arc profiles imported" in texts(app) or
                        "Arc import" in texts(app), 90)
        time.sleep(2)
        names = window_names(app)
        print("finished:", done, "windows on screen:", names, flush=True)
        R["one_window"] = done and len(names) == 1
        chips = [b for b in buttons(app) if " · " in b]
        print("chips:", chips, flush=True)
        # Imported profiles are named "Arc — <Arc profile>".
        R["imported_chips"] = any(c.startswith("Work · ") and "Personal" in c
                                  for c in chips) and \
            any(c.startswith("Default Work · ") for c in chips)
        app.screenshot(ROOT / "bar.png")
        app.key("return")  # Done
        time.sleep(1)

        # Settings > Import.
        driver.osa('tell application "System Events" to tell (first process '
                   f'whose unix id is {app.proc.pid}) to click (first menu item '
                   'of menu 1 of menu bar item 2 of menu bar 1 whose name '
                   'starts with "Settings")')
        time.sleep(2)
        press(app, "Import")
        time.sleep(3)  # the probe answers in the background
        # Any role: the sheet's text buttons are not all AXButton.
        shown = {l.split("\t")[1] for l in texts(app).splitlines()
                 if l.count("\t") >= 1}
        print("import buttons:", [b for b in shown if b in
                                  ("Arc", "Zen", "Firefox", "Chrome and Others…")] or sorted(shown)[:40],
              flush=True)
        want = {"Arc": True, "Zen": installed("app.zen-browser.zen"),
                "Firefox": installed("org.mozilla.firefox")}
        print("expected:", want, flush=True)
        R["settings_import"] = all((name in shown) == there
                                   for name, there in want.items()) and \
            "Chrome and Others…" in shown
        app.screenshot(ROOT / "import.png")
        press(app, "Close settings")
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
