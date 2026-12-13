import os, shutil, sqlite3, subprocess, sys, tempfile, time, json, urllib.request, signal
from pathlib import Path
sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
EXE = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app/Contents/MacOS/Ramosus"
ROOT = Path(sys.argv[1]); ROOT.mkdir(parents=True, exist_ok=True)
fx = driver.Fixture()
prof = ROOT / "p"
ARGS = [f"--user-data-dir={prof}", "--no-first-run", "--no-default-browser-check", "--use-mock-keychain", "--no-proxy-server",
        "--remote-debugging-port=9750", "--enable-features=RamosusWorkspace"]
def titles():
    try:
        with urllib.request.urlopen("http://127.0.0.1:9750/json", timeout=2) as r:
            return sorted(t["title"] for t in json.loads(r.read()) if t["type"] == "page")
    except Exception: return None
def pages():
    tmp = Path(tempfile.mkdtemp(dir=ROOT)) / "w.db"
    for suf in ("", "-wal"):
        src = prof / "Default" / ("Ramosus Workspace.db" + suf)
        if src.exists(): shutil.copy(src, str(tmp) + suf)
    c = sqlite3.connect(str(tmp)); r = c.execute("select id, container, title from page order by title").fetchall()
    ok = c.execute("pragma integrity_check").fetchone()[0]; c.close(); return r, ok
p = subprocess.Popen([EXE, *ARGS, *[fx.url(n) for n in ("a1","a2","a3")]], stdout=open(ROOT/"1.log","wb"), stderr=subprocess.STDOUT)
for _ in range(300):
    t = titles()
    if t and {"a1","a2","a3"} <= set(t): break
    time.sleep(0.2)
time.sleep(3)
before = pages(); print("before kill", before)
os.kill(p.pid, signal.SIGKILL); p.wait()
after_kill = pages(); print("after kill (on disk)", after_kill)
p = subprocess.Popen([EXE, *ARGS, "--restore-last-session"], stdout=open(ROOT/"2.log","wb"), stderr=subprocess.STDOUT)
for _ in range(300):
    t = titles()
    if t and {"a1","a2","a3"} <= set(t): break
    time.sleep(0.2)
time.sleep(4)
print("titles after relaunch", titles())
after = pages(); print("after relaunch", after)
p.terminate(); p.wait(20); fx.stop()
ids = lambda r: sorted(x[0] for x in r[0])
print("same ids:", ids(before) == ids(after), "integrity:", after[1])
