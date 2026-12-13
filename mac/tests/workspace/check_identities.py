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
    not listed by System Events)."""
    script = f"""
function run() {{
  const p = Application('System Events').processes.whose({{unixId: {app.proc.pid}}})[0];
  return p.windows().map(w => {{ try {{ return w.name() || ''; }} catch (e) {{ return ''; }} }}).join('\\n');
}}"""
    try:
        out = driver.osa("-e", script, language="JavaScript")
    except driver.DriverError:
        return []
    return [n for n in out.splitlines() if n]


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

    if chips:
        own_before = window_names(app)
        R["handoff_hides_current"] = press(app, chips[0]) and wait_for(
            lambda: len(window_names(app)) == 1 and
            any("beta" in n for n in window_names(app)), 10)
        print("before:", own_before, "after handoff:", window_names(app), flush=True)
        # Back: the visible (beta) window shows alpha's Space as a chip too.
        time.sleep(1.5)
        back = [b for b in buttons(app) if " · " in b]
        print("chips in the other window:", back, flush=True)
        R["handoff_back"] = bool(back) and press(app, back[0]) and wait_for(
            lambda: len(window_names(app)) == 1 and
            any("alpha" in n for n in window_names(app)), 10)
        print("after going back:", window_names(app), flush=True)

    # Settings > Profiles.
    try:
        script = f"""
function run() {{
  const p = Application('System Events').processes.whose({{unixId: {app.proc.pid}}})[0];
  for (const item of p.menuBars[0].menuBarItems[1].menus[0].menuItems()) {{
    let n = ''; try {{ n = item.name() || ''; }} catch (e) {{}}
    if (n.startsWith('Settings')) {{ item.click(); return 'ok'; }}
  }}
  return 'none';
}}"""
        driver.osa("-e", script, language="JavaScript")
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
