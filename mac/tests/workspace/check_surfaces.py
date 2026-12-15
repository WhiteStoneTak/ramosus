"""Real-app check: Ramosus's own default-browser card and Settings ›
Extensions (release 3). Mouse-free, isolated profile, synthetic extension.

  python3 mac/tests/workspace/check_surfaces.py /tmp/ramosus-surfaces

  default_card     launched without --no-default-browser-check, a card with
                   "Make Default" and "Not Now" appears (no Chromium info bar)
  card_dismissed   "Not Now" closes it
  extensions_page  the puzzle menu's "Manage extensions" opens Settings ›
                   Extensions, which shows the synthetic extension by
                   name, with "Get Extensions" and "Advanced"
  toggle_off       its switch turns it off (the extension is disabled)
Screenshots (window only): card.png, extensions.png.
Never touches a real profile: the extension is a two-file folder written here.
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
from check_phase2_docking import act  # noqa: E402


def choose_menu(pid, menu_index, prefix):
    """Click a menu item of the app's menu bar by name (AX, no mouse)."""
    script = f"""
function run() {{
  const p = Application('System Events').processes.whose({{unixId: {pid}}})[0];
  // Activate by pid, not by name: the owner's own Ramosus has the same
  // bundle id and would come to the front instead.
  ObjC.import('AppKit');
  $.NSRunningApplication.runningApplicationWithProcessIdentifier({pid})
      .activateWithOptions($.NSApplicationActivateIgnoringOtherApps);
  try {{ p.windows[0].actions['AXRaise'].perform(); }} catch (e) {{}}
  delay(0.5);
  const items = p.menuBars[0].menuBarItems[{menu_index}].menus[0].menuItems();
  for (const item of items) {{
    let n = ''; try {{ n = item.name() || ''; }} catch (e) {{}}
    if (n.startsWith('{prefix}')) {{ item.click(); return 'ok'; }}
  }}
  return 'none';
}}"""
    return driver.osa("-e", script, language="JavaScript").strip() == "ok"

ROOT = Path(sys.argv[1])
ROOT.mkdir(parents=True, exist_ok=True)
EXT_NAME = "Ramosus Test Helper"


def write_extension():
    ext = ROOT / "ext"
    ext.mkdir(exist_ok=True)
    (ext / "manifest.json").write_text(json.dumps({
        "manifest_version": 3, "name": EXT_NAME, "version": "1.0",
        "description": "A synthetic extension for the Settings check.",
        "options_page": "options.html"}))
    (ext / "options.html").write_text("<!doctype html><title>Options</title>")
    return ext


class AskingApp(driver.App):
    """driver.App without --no-default-browser-check, so Chromium asks."""

    def activate(self):
        # By pid: System Events' frontmost picks the owner's Ramosus (same
        # bundle id) when one is running.
        driver.osa("-e", f"""
ObjC.import('AppKit');
$.NSRunningApplication.runningApplicationWithProcessIdentifier({self.proc.pid})
    .activateWithOptions($.NSApplicationActivateIgnoringOtherApps);
'ok'""", language="JavaScript")
        time.sleep(0.6)

    def start(self, *urls, extra=None, timeout=60):
        exe = self.app / "Contents/MacOS" / driver.PROCESS_NAME
        self.proc = subprocess.Popen(
            [str(exe), f"--user-data-dir={self.profile}",
             "--use-mock-keychain", f"--remote-debugging-port={self.port}",
             *(extra or []), *urls],
            stdout=open(self.log, "ab"), stderr=subprocess.STDOUT)
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                self._json("/json/version")
                break
            except Exception:
                if self.proc.poll() is not None:
                    raise driver.DriverError("browser exited early")
                time.sleep(0.3)
        self.activate()
        self.wait(lambda: self.window_count() >= 1, 120, "no window")


def controls(app):
    try:
        out = driver.osa(str(HERE / "ax_controls.js"), str(app.proc.pid),
                         language="JavaScript")
    except driver.DriverError:
        return []
    return [l.split("\t") for l in out.splitlines() if l.count("\t") >= 3]


def names(app):
    return [c[2] or c[3] for c in controls(app)]


def wait_for(app, label, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        if any(label == n for n in names(app)):
            return True
        time.sleep(0.5)
    return False


def main():
    results = {}
    ext = write_extension()
    app = AskingApp(ROOT, "profile", 9561)
    # Chromium asks only after the first run and never with --no-first-run
    # (infobar_utils.cc): mark the first run as done.
    (ROOT / "profile").mkdir(parents=True, exist_ok=True)
    (ROOT / "profile" / "First Run").write_text("")
    try:
        app.start("about:blank", extra=["--no-proxy-server",
                                        f"--load-extension={ext}"])
        app.set_window_size(1280, 820)
        results["default_card"] = wait_for(app, "Make Default", 25) and \
            wait_for(app, "Not Now", 2)
        app.screenshot(ROOT / "card.png")
        if results["default_card"]:
            act(app, "AXButton", "Not Now")
            time.sleep(1.0)
            results["card_dismissed"] = not wait_for(app, "Make Default", 3)

        # Ramosus › Settings… acts on the active window: bring ours to the
        # front (another app may hold focus) and retry; then the Extensions
        # category.
        for attempt in range(4):
            choose_menu(app.proc.pid, 1, "Settings")
            time.sleep(2.0)
            try:
                act(app, "AXRadioButton", "Extensions", tries=2)
            except driver.DriverError:
                try:
                    act(app, "AXButton", "Extensions", tries=1)
                except driver.DriverError:
                    print("settings not open yet", flush=True)
                    continue
            time.sleep(1.5)
            if "Get Extensions" in names(app):
                break
        seen = names(app)
        results["extensions_page"] = (EXT_NAME in seen and
                                      "Get Extensions" in seen and
                                      "Advanced" in seen)
        print("extension rows:", [n for n in seen if n and (
            "Extension" in n or EXT_NAME in n or n in ("Options", "Remove"))],
            flush=True)
        app.screenshot(ROOT / "extensions.png")
        switch = [c for c in controls(app) if c[0] == "AXCheckBox" and c[2] == EXT_NAME]
        print("switch:", switch, flush=True)
        try:
            act(app, "AXCheckBox", EXT_NAME, tries=3)
        except driver.DriverError as e:
            print("switch press:", e, flush=True)
        time.sleep(1.5)
        after = [c for c in controls(app) if c[0] == "AXCheckBox" and c[2] == EXT_NAME]
        print("switch after:", after, flush=True)
        results["toggle_off"] = bool(switch and after and switch[0][3] == "1"
                                     and after[0][3] == "0")
        app.screenshot(ROOT / "extensions-off.png")
    finally:
        app.quit()
    print("RESULTS", json.dumps(results), flush=True)


if __name__ == "__main__":
    main()
