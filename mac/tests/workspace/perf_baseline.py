"""Baseline vs workspace on: launch-to-loaded time and browser RSS; incognito leaves no store."""
import os, subprocess, sys, time, json, urllib.request, statistics
from pathlib import Path
sys.path.insert(0, "/Volumes/Development/Projects/ramosus/mac/tests/e2e")
import driver
EXE = "/Volumes/Development/ramosus-verify/root78/build/src/out/Default/Ramosus.app/Contents/MacOS/Ramosus"
ROOT = Path(sys.argv[1]); ROOT.mkdir(parents=True, exist_ok=True)
fx = driver.Fixture()
names = [f"p{i}" for i in range(10)]
def run(tag, i, extra):
    prof = ROOT / f"{tag}{i}"
    port = 9700 + i + (20 if extra else 0)
    t0 = time.time()
    p = subprocess.Popen([EXE, f"--user-data-dir={prof}", "--no-first-run", "--no-default-browser-check", "--use-mock-keychain", "--no-proxy-server",
                          f"--remote-debugging-port={port}", *extra, *[fx.url(n) for n in names]],
                         stdout=open(ROOT / f"{tag}{i}.log", "wb"), stderr=subprocess.STDOUT)
    loaded = None
    while time.time() - t0 < 90:
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{port}/json", timeout=2) as r:
                titles = {t["title"] for t in json.loads(r.read()) if t["type"] == "page"}
            if set(names) <= titles:
                loaded = time.time() - t0; break
        except Exception: pass
        time.sleep(0.1)
    time.sleep(8)
    rss = int(subprocess.run(["ps", "-o", "rss=", "-p", str(p.pid)], capture_output=True, text=True).stdout.strip() or 0) // 1024
    p.terminate(); p.wait(20)
    return loaded, rss
res = {}
for tag, extra in (("off", []), ("on", ["--enable-features=RamosusWorkspace,RamosusMoveToFront"])):
    res[tag] = [run(tag, i, extra) for i in range(3)]
    print(tag, res[tag], flush=True)
for tag in res:
    ok = [l for l, _ in res[tag] if l]
    print(tag, "loaded median s:", round(statistics.median(ok), 2) if ok else None,
          "rss median MB:", statistics.median(r for _, r in res[tag]))
# incognito: no store
prof = ROOT / "incog"
p = subprocess.Popen([EXE, f"--user-data-dir={prof}", "--no-first-run", "--no-default-browser-check", "--use-mock-keychain", "--no-proxy-server",
                      "--incognito", "--enable-features=RamosusWorkspace", fx.url("one")], stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
time.sleep(10); p.terminate(); p.wait(20)
print("incognito store exists:", (prof / "Default" / "Ramosus Workspace.db").exists())
print("regular-on store exists:", (ROOT / "on0" / "Default" / "Ramosus Workspace.db").exists())
fx.stop()
