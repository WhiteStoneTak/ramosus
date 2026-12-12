"""Real-app check for Ramosus Studio ST0-ST3 (keyboard- and mouse-free).

  python3 mac/tests/workspace/check_studio.py /tmp/ramosus-studio

Two runs on fresh isolated profiles, with a synthetic page on 127.0.0.1
(a dev target, so Studio turns on by itself):
  flag_off_no_toolbar     without --enable-features=RamosusStudio, no toolbar
  toolbar_shown           with the flag, the "Ramosus Studio" toolbar appears
  toolbar_no_issues       its summary starts "No issues" and shows W × H
  console_error_counted   console.error in the page -> "1 error"
  send_button             a "Send to Agent" button is there
  mode_debug              pressing Debug -> the summary ends "Debug"
  no_remote_port_added    Studio opened no DevTools port of its own (only the
                          harness's --remote-debugging-port is listening)
Screenshots for the eye: studio.png (the toolbar).

Not covered (needs a real mouse; see the printed checklist): picking an
element, spacing handles, Undo, Why?, Copy for Agent, Save to Project Folder.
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
BASE = ["--no-proxy-server", "--enable-logging=stderr"]
ON = BASE + ["--enable-features=RamosusStudio"]


def toolbars(app):
    try:
        out = driver.osa(str(HERE / "ax_studio.js"), str(app.proc.pid),
                         language="JavaScript")
    except driver.DriverError:
        return []
    return [l.split("\t") for l in out.splitlines() if l.startswith("toolbar")]


def summary(app):
    t = toolbars(app)
    # Chromium may expose the summary as AXDescription or AXHelp.
    return (t[0][2] or t[0][3]) if t else ""


def listening_ports(pid):
    try:
        out = subprocess.run(["lsof", "-nP", "-a", "-p", str(pid), "-iTCP",
                              "-sTCP:LISTEN"], capture_output=True, text=True,
                             timeout=20).stdout
    except (OSError, subprocess.TimeoutExpired):
        return None
    ports = set()
    for line in out.splitlines()[1:]:
        name = line.split()[-2] if line.endswith("(LISTEN)") else ""
        if ":" in name:
            ports.add(name.rsplit(":", 1)[1])
    return ports


def wait_for(pred, timeout):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


R = {}
fx = driver.Fixture()
print("Keep the test window's Space in front until RESULTS.", flush=True)

# 1. Flag off (the default): a dev-target page gets no toolbar.
off = driver.App(ROOT, time.strftime("off-%Y%m%d-%H%M%S"), 9682)
try:
    start(off, fx.url("devpage"), extra=BASE)
    off.wait(lambda: any(t["title"] == "devpage" for t in off.tabs()), 60, "page")
    time.sleep(4)
    R["flag_off_no_toolbar"] = not toolbars(off)
finally:
    try:
        off.quit()
    except Exception:  # noqa: BLE001
        off.kill()

# 2. Flag on.
app = driver.App(ROOT, time.strftime("on-%Y%m%d-%H%M%S"), 9683)
try:
    start(app, fx.url("devpage"), extra=ON)
    app.wait(lambda: any(t["title"] == "devpage" for t in app.tabs()), 60, "page")
    R["toolbar_shown"] = wait_for(lambda: bool(toolbars(app)), 20)
    s = summary(app)
    print("toolbar summary:", repr(s), flush=True)
    R["toolbar_no_issues"] = s.startswith("No issues") and "×" in s
    app.screenshot(ROOT / "studio.png")

    app.evaluate("devpage", "console.error('studio-check'); 1")
    R["console_error_counted"] = wait_for(
        lambda: summary(app).startswith("1 error"), 10)
    print("after console.error:", repr(summary(app)), flush=True)

    texts = driver.osa(str(HERE.parents[0] / "updater/ax_texts.js"),
                       str(app.proc.pid), language="JavaScript")
    (ROOT / "studio-ax.txt").write_text(texts)
    R["send_button"] = "\tSend to Agent\t" in texts

    pressed = False
    for role in ("AXButton", "AXRadioButton"):
        try:
            act(app, role, "Debug", tries=3)
            pressed = True
            break
        except driver.DriverError:
            pass
    R["mode_debug"] = pressed and wait_for(
        lambda: summary(app).endswith("Debug"), 5)
    print("after Debug:", repr(summary(app)), flush=True)

    ports = listening_ports(app.proc.pid)
    print("listening ports:", ports, flush=True)
    R["no_remote_port_added"] = ports is not None and ports <= {str(app.port)}
finally:
    print("RESULTS", json.dumps(R), flush=True)
    print("""
By hand (a real mouse, a localhost dev page, e.g. `npm run dev` of a Vite +
React app with tools/vite-plugin-ramosus; launch with
--enable-features=RamosusStudio), please check:
  1. The Studio toolbar shows issues · size · Design/Debug/Test · Send to Agent.
  2. Design: hover an element -> outline; click -> margin/padding/gap bands and
     a size badge. Drag a padding handle: it snaps to 4/8/12/16/24...
  3. Undo (Cmd-Z in the panel) restores it; Before/After toggles; reload keeps
     the change; turning Studio off (command bar: "Turn Off Ramosus Studio")
     removes it. Your source files are unchanged.
  4. With the Vite plugin, the panel names the file:line of the element.
  5. Debug / Why?: an overflowing flex item -> "min-width: auto" cause and a
     "Try" that fixes it, undoable. Clicking the issue count lists errors.
  6. Send to Agent: Copy for Agent puts Markdown on the clipboard (no
     passwords, tokens or cookies in it); Save to Project Folder asks once and
     writes <folder>/.ramosus/handoff/<time>.md + .png.
  7. A 192.168.x.x or *.local page shows "This looks like a development
     server" once instead of turning Studio on by itself.""")
    try:
        app.quit()
    except Exception:  # noqa: BLE001
        app.kill()
    fx.stop()
