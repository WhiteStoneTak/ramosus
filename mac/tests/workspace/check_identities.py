"""Real-app check for PROFILES_SPEC P2/P3 (kRamosusIdentities), mouse-free.

  python3 mac/tests/workspace/check_identities.py /tmp/ramosus-identities

One fresh isolated user-data-dir, two profiles (Default and "Profile 1",
opened in the same process), synthetic pages on 127.0.0.1:
  two_windows             both profiles have a window
  other_identity_chip     the Spaces bar shows the other profile's Space
                          (a chip named "<Space> · <Identity>")
  handoff_hides_current   pressing it leaves one window on screen: the other
                          profile's ("beta" page)
  handoff_back            pressing this profile's Space there brings the
                          first window back ("alpha" page) and hides the other
  settings_profiles       Settings > Profiles shows Favorites and
                          "Links from other apps"
  clean_quit              quitting (with a hidden window) exits by itself
Screenshots for the eye: bar.png (the merged bar), profiles.png (Settings).

Not covered (see the printed checklist): Dock / app switcher / Stage Manager,
fullscreen, link rules from another app, shared Favorites, Developer Mode.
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


def window_names(app):
    """Names of the process's windows that are on screen (orderOut ones are
    not listed by System Events). AppleScript, not JXA: on macOS 27 a JXA
    window's name() throws, which read as "no windows"."""
    script = ('tell application "System Events" to get name of every window '
              f'of (first process whose unix id is {app.proc.pid})')
    try:
        out = driver.osa(script)
    except driver.DriverError:
        return []
    return [n.strip() for n in out.split(", ") if n.strip()]


def buttons(app):
    try:
        out = driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                         str(app.proc.pid), language="JavaScript")
    except driver.DriverError:
        return []
    return [l.split("\t")[1] for l in out.splitlines()
            if l.startswith("AXButton\t") or l.startswith("AXRadioButton\t")]


def wait_for(pred, timeout):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


def press(app, label):
    for role in ("AXButton", "AXRadioButton"):
        try:
            act(app, role, label, tries=4)
            return True
        except driver.DriverError:
            pass
    return False


# Window number, on screen or not, and size of the process's normal windows
# (CoreGraphics: what is really on screen, independent of System Events).
CG_WINDOWS = """
import CoreGraphics
let pid = Int(CommandLine.arguments[1])!
let on = Set((CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String: Any]]).map { $0[kCGWindowNumber as String] as! Int })
for w in CGWindowListCopyWindowInfo([.optionAll], kCGNullWindowID) as! [[String: Any]] where (w[kCGWindowOwnerPID as String] as? Int) == pid && (w[kCGWindowLayer as String] as? Int) == 0 {
  let n = w[kCGWindowNumber as String] as! Int
  let b = w[kCGWindowBounds as String] as! [String: Any]
  if (b["Height"] as! Int) > 100 { print(n, on.contains(n) ? "on" : "off", b["Width"]!, b["Height"]!) }
}
"""

R = {}
fx = driver.Fixture()
app = driver.App(ROOT, time.strftime("p-%Y%m%d-%H%M%S"), 9684)
print("Keep the test window's Space in front until RESULTS.", flush=True)
try:
    start(app, fx.url("alpha"), extra=FLAGS)
    app.wait(lambda: any(t["title"] == "alpha" for t in app.tabs()), 60, "alpha")
    # A second profile in the same process (the process singleton forwards).
    exe = app.app / "Contents/MacOS" / driver.PROCESS_NAME
    subprocess.run([str(exe), f"--user-data-dir={app.profile}",
                    "--profile-directory=Profile 1", "--use-mock-keychain",
                    *FLAGS, fx.url("beta")],
                   timeout=60, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    R["two_windows"] = wait_for(lambda: app.window_count() >= 2 and any(
        t["title"] == "beta" for t in app.tabs()), 60)
    time.sleep(3)
    print("windows on screen:", window_names(app), flush=True)

    # Bring the alpha window to the front, then look for the other chip.
    app.evaluate("alpha", "window.focus(); 1")
    app.activate()
    time.sleep(1.5)
    chips = [b for b in buttons(app) if " · " in b]
    print("other-identity chips:", chips, flush=True)
    R["other_identity_chip"] = bool(chips)
    app.screenshot(ROOT / "bar.png")

    def shows_only(identity):
        names = window_names(app)
        return len(names) == 1 and names[0].endswith(" - " + identity)

    if chips:
        # Both windows are on screen at first, so the AX tree has the chips of
        # both: each one names the Identity it goes to ("Home · Person 1").
        # Pressing it must leave exactly that Identity's window on screen.
        before = window_names(app)
        first = chips[0].split(" · ", 1)[1]
        R["handoff_hides_current"] = press(app, chips[0]) and wait_for(
            lambda: shows_only(first), 10)
        print("before:", before, "pressed:", chips[0], "after handoff:",
              window_names(app), flush=True)
        print("windows (CG):", subprocess.run(
            ["swift", "-e", CG_WINDOWS, str(app.proc.pid)],
            capture_output=True, text=True).stdout.strip(), flush=True)
        # Back: the window now on screen offers the other Identity's Space.
        time.sleep(1.5)
        back = [b for b in buttons(app)
                if " · " in b and not b.endswith(" · " + first)]
        print("chips in the other window:", back, flush=True)
        second = back[0].split(" · ", 1)[1] if back else None
        R["handoff_back"] = bool(back) and press(app, back[0]) and wait_for(
            lambda: shows_only(second), 10)
        print("after going back:", window_names(app), flush=True)

    # Settings > Profiles.
    try:
        # AppleScript (JXA's name() throws on macOS 27).
        driver.osa('tell application "System Events" to tell (first process '
                   f'whose unix id is {app.proc.pid}) to click (first menu item '
                   'of menu 1 of menu bar item 2 of menu bar 1 whose name '
                   'starts with "Settings")')
        time.sleep(2)
        press(app, "Profiles")
        time.sleep(1.5)
        texts = driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                           str(app.proc.pid), language="JavaScript")
        (ROOT / "profiles-ax.txt").write_text(texts)
        R["settings_profiles"] = ("Links from other apps" in texts and
                                  "Favorites" in texts)
        app.screenshot(ROOT / "profiles.png")
        press(app, "Close settings")
    except driver.DriverError as e:
        R.setdefault("settings_profiles", False)
        (ROOT / "profiles.err.txt").write_text(str(e))
finally:
    hidden_before_quit = None
    if app.proc and app.proc.poll() is None:
        try:
            names = window_names(app)
            titles = {t["title"] for t in app.tabs()}
            # A page that DevTools still lists but no on-screen window shows.
            hidden_before_quit = any(t in titles and not any(t in n for n in names)
                                     for t in ("alpha", "beta"))
        except driver.DriverError:
            pass
    try:
        app.quit()
        R["clean_quit"] = app.proc.poll() is not None and app.proc.returncode == 0
    except Exception:  # noqa: BLE001
        R["clean_quit"] = False
        app.kill()
    print("a window was hidden at quit:", hidden_before_quit, flush=True)
    print("RESULTS", json.dumps(R), flush=True)
    print("""
By hand (launch with --enable-features=RamosusIdentities,RamosusStudio and two
profiles), please check:
  1. Handoff look: no flash at the wrong size; the hidden window is not in
     the Dock menu / Window menu / Cmd-` / Mission Control in a confusing way;
     Stage Manager on and off.
  2. Fullscreen window: picking another Identity's Space raises that window
     and does not hide the fullscreen one.
  3. Quit with a hidden window, relaunch: both windows come back sensibly.
  4. Cmd-K: type part of the other profile's Space name -> "Go to ... — ..."
     row; Return hands off. "All Spaces" opens the list; Up/Down/Return/Esc.
  5. Settings > Profiles > Add Rule...: site example.com -> Profile 1, then
     in Terminal: open -a Ramosus https://example.com  -> opens in Profile 1.
  6. Favorites Shared on both profiles: pin a tab in one; it appears pinned
     (unloaded) in the other; switching one back to Own removes its shares.
  7. Edit Space > Developer Mode on: the Studio toolbar appears on any
     https site in that Space, and goes away in other Spaces.""")
    fx.stop()
