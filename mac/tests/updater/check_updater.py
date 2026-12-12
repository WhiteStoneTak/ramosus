#!/usr/bin/env python3
"""Real-app check for the in-app updater (docs/ramosus/UPDATER.md).

  python3 mac/tests/updater/make_test_update.py /tmp/ramosus-upd
  python3 mac/tests/updater/check_updater.py /tmp/ramosus-upd

Serves the local feed on 127.0.0.1, starts the old app (isolated profile,
test-only no-relaunch switch), chooses Ramosus › Check for Updates… through
AX, presses Sparkle's Install buttons, and checks that the app on disk is
now the new version and still validly signed. Keyboard-free; AX only on the
test instance. Keep its Space in front until RESULTS.

Note: Sparkle keeps its own small state (last check time and the like) in
the app's user defaults, under the build's bundle identifier.
"""
import functools
import http.server
import json
import os
import plistlib
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[0] / "workspace"))
sys.path.insert(0, str(HERE.parents[0] / "e2e"))

WORK = Path(sys.argv[1]).resolve()
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8765
OLD = WORK / "old/Ramosus.app"
import driver  # noqa: E402
from check_phase2_docking import act  # noqa: E402
# After the imports: check_phase2_docking sets RAMOSUS_APP to the build tree's
# app when imported, which has no feed.
os.environ["RAMOSUS_APP"] = str(OLD)

AX_ROWS = HERE.parents[0] / "workspace/ax_rows.js"


def version_on_disk():
    with (OLD / "Contents/Info.plist").open("rb") as f:
        return plistlib.load(f)["CFBundleVersion"]


def ax_names(app):
    try:
        out = driver.osa(str(AX_ROWS), str(app.proc.pid), language="JavaScript")
    except driver.DriverError:
        return []
    return [line.split("\t")[1] for line in out.splitlines() if "\t" in line]


def onscreen(app):
    """The test instance has a window on the current Space (AX and window
    capture see nothing of one elsewhere)."""
    rows = subprocess.run([str(app._winid()), "Ramosus"], capture_output=True,
                          text=True).stdout.split("\n")
    return any(r.split()[1:2] == [str(app.proc.pid)] for r in rows if r.strip())


def window_texts(app):
    try:
        return driver.osa(str(HERE / "ax_texts.js"), str(app.proc.pid),
                          language="JavaScript")
    except driver.DriverError as e:
        return f"(AX failed: {e})"


def choose_check_for_updates(pid):
    """Ramosus › Check for Updates… (the menu bar's second item)."""
    script = f"""
function run() {{
  const p = Application('System Events').processes.whose({{unixId: {pid}}})[0];
  const menu = p.menuBars[0].menuBarItems[1].menus[0];
  const items = menu.menuItems();
  for (const item of items) {{
    let name = ''; try {{ name = item.name() || ''; }} catch (e) {{}}
    if (name.startsWith('Check for Updates')) {{ item.click(); return 'ok'; }}
  }}
  return 'none';
}}"""
    return driver.osa("-e", script, language="JavaScript").strip() == "ok"


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def main():
    expected = (WORK / "expected-version.txt").read_text().strip()
    before = version_on_disk()
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", PORT),
        functools.partial(Quiet, directory=str(WORK / "feed")))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    app = driver.App(WORK, time.strftime("p-%Y%m%d-%H%M%S"), 9671)
    if app.app.resolve() != OLD.resolve():
        sys.exit(f"would launch {app.app}, not the test copy {OLD}")
    R = {}
    try:
        app.start(extra=["--ramosus-updater-test-no-relaunch",
                         "--no-proxy-server"])
        print("Keep the test window's Space in front until RESULTS.", flush=True)
        time.sleep(3)
        R["menu_item"] = choose_check_for_updates(app.proc.pid)
        print("menu item chosen:", R["menu_item"], flush=True)
        # Sparkle's window: "Install Update", then (downloaded and verified)
        # "Install and Relaunch"; the app then quits and Sparkle installs.
        pressed = 0
        snapshot = 0
        deadline = time.time() + 240
        while time.time() < deadline and app.proc.poll() is None:
            try:
                act(app, "AXButton", "Install", tries=2)
                pressed += 1
                print("pressed an Install button", flush=True)
                time.sleep(3)
            except driver.DriverError:
                if not onscreen(app):
                    print("   the test window is off screen (another Space): "
                          "switch to it and stay until RESULTS", flush=True)
                    time.sleep(5)
                    continue
                # What Sparkle shows meanwhile (progress, or an error).
                if time.time() > snapshot:
                    snapshot = time.time() + 15
                    texts = window_texts(app)
                    (WORK / "sparkle-windows.txt").write_text(texts)
                    shown = [l.split("\t")[1] or l.split("\t")[2]
                             for l in texts.splitlines()
                             if l.startswith("AXStaticText")]
                    print("   Sparkle shows:", [t for t in shown if t][:4],
                          flush=True)
                time.sleep(2)
        R["install_pressed"] = pressed > 0
        R["app_quit_for_install"] = app.proc.poll() is not None
        if not R["install_pressed"]:
            (WORK / "ax-names.txt").write_text("\n".join(ax_names(app)))
        # Sparkle's installer replaces the bundle after the app quits.
        deadline = time.time() + 120
        while time.time() < deadline and version_on_disk() != expected:
            time.sleep(2)
        after = version_on_disk()
        print("version on disk:", before, "->", after, flush=True)
        R["updated_to_new_version"] = after == expected
        R["still_signed"] = subprocess.run(
            ["/usr/bin/codesign", "--verify", "--deep", "--strict", str(OLD)],
            capture_output=True).returncode == 0
    finally:
        print("RESULTS", json.dumps(R), flush=True)
        try:
            app.quit()
        except Exception:  # noqa: BLE001
            app.kill()
        server.shutdown()


if __name__ == "__main__":
    main()
