#!/usr/bin/env python3
"""Component and Web Store extension updates, in headless Ramosus test
instances with throwaway profiles (never the installed app or a real profile).

  python3 mac/tests/components/components_check.py <Ramosus.app> [--keep]

Unlike the other headless checks this one talks to the real services: Google's
update service and its download hosts. Four instances run side by side:

  components  chrome://components: press every "Check for update"; each entry
              must finish with a version, none may stay "Checking"; then
              Widevine must answer with a real MediaKeys object
  extension   uBlock Origin Lite, installed from the Web Store: an update
              check must reach the update service and finish (that an old
              version is replaced is not checked: none can be installed)
  request     updates pointed at a server here that records the request and
              answers with an error: nothing in it identifies the user, and
              the entries end in an error instead of "Checking"
  off         with component updates turned off (Settings > Privacy) nothing
              is asked for, and the entries still end
"""
from __future__ import annotations

import argparse
import concurrent.futures
import http.server
import json
import shutil
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "perf"))
from perfkit import Instance  # noqa: E402

EXPECTED = {"Certificate Error Assistant", "CRLSet", "Crowd Deny", "Origin Trials",
            "PKI Metadata", "Safety Tips", "Widevine Content Decryption Module",
            "Zxcvbn Data Dictionaries"}
BUSY = ("Checking", "Downloading", "Decompressing", "Patching", "Updating", "Update ready",
        "Component not")
UBOL = "ddkjiahejlhfcafbddmgiahcphecmpfh"

READ = """JSON.stringify([...document.querySelectorAll('.component')].map(c => ({
  name: c.querySelector('span.component-name').textContent.trim(),
  version: c.querySelector('[id^=version-]').textContent.trim(),
  status: c.querySelector('[id^=status-]').textContent.trim()})))"""
PRESS = "document.querySelectorAll('.button-check-update').forEach(b => b.click())"

results: list[tuple[str, bool, str]] = []


def check(name: str, ok: bool, detail: str = ""):
    results.append((name, bool(ok), detail))
    print(("ok    " if ok else "FAIL  ") + name + (f"  [{detail}]" if detail else ""), flush=True)


def evaluate_async(instance: Instance, expression: str, match: str):
    ws = instance.page(match)
    try:
        r = ws.call("Runtime.evaluate", {"expression": expression, "returnByValue": True,
                                         "awaitPromise": True})
        return r.get("result", {}).get("value")
    finally:
        ws.close()


def start_at(instance: Instance, url: str):
    """chrome:// pages are not taken from the command line: navigate."""
    instance.start("about:blank")
    deadline = time.monotonic() + 20
    while not instance.pages() and time.monotonic() < deadline:
        time.sleep(0.2)
    instance.navigate(url)
    while (not any(url in p["url"] for p in instance.pages())
           and time.monotonic() < deadline):
        time.sleep(0.2)


def finish(instance: Instance, timeout: float) -> list[dict]:
    """Press every button, wait until no entry is busy; the entries."""
    deadline = time.monotonic() + timeout
    while not instance.evaluate("document.querySelectorAll('.component').length",
                                "chrome://components"):
        if time.monotonic() > deadline:
            return []
        time.sleep(0.3)
    instance.evaluate(PRESS, "chrome://components")
    while True:
        rows = json.loads(instance.evaluate(READ, "chrome://components"))
        if not any(r["status"].startswith(BUSY) for r in rows) or time.monotonic() > deadline:
            return rows
        time.sleep(0.5)


def busy(rows):
    return [r["name"] for r in rows if r["status"].startswith(BUSY)]


def components(app: Path, root: Path, port: int):
    instance = Instance(app, root, "components", port, headless=True)
    try:
        start_at(instance, "chrome://components")
        rows = finish(instance, 90)
        for r in rows:
            print(f"      {r['name']}: {r['version']} {r['status']}")
        check("components: the ones Ramosus uses, no others",
              {r["name"] for r in rows} == EXPECTED,
              ", ".join(sorted({r["name"] for r in rows} ^ EXPECTED)))
        check("components: none left checking", rows and not busy(rows), ", ".join(busy(rows)))
        check("components: each has a version",
              rows and all(r["version"] != "0.0.0.0" for r in rows),
              ", ".join(r["name"] for r in rows if r["version"] == "0.0.0.0"))
        # Encrypted Media Extensions need a secure context.
        instance.open_tab("https://example.com/")
        time.sleep(2)
        keys = None
        for _ in range(10):
            keys = evaluate_async(instance, """navigator.requestMediaKeySystemAccess(
                'com.widevine.alpha', [{initDataTypes: ['cenc'], videoCapabilities:
                [{contentType: 'video/mp4; codecs="avc1.42E01E"'}]}])
                .then(a => a.createMediaKeys()).then(k => k.createSession())
                .then(s => { const pssh = new Uint8Array([0,0,0,52,112,115,115,104,0,0,0,0,
                  237,239,139,169,121,214,74,206,163,200,39,220,213,29,33,237,0,0,0,20,
                  8,1,18,16,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16]);
                  return new Promise((done, fail) => {
                    s.onmessage = e => done('license request, ' + e.message.byteLength + ' bytes');
                    s.generateRequest('cenc', pssh).catch(fail); }); })
                .catch(e => 'error: ' + e)""", "example.com")
            if keys and not keys.startswith("error"):
                break
            time.sleep(1)
        check("widevine: the module loads and writes a license request",
              bool(keys) and keys.startswith("license request"), str(keys))
    finally:
        instance.quit()


def extension(app: Path, root: Path, port: int):
    netlog = root / "extension-net.json"
    instance = Instance(app, root, "extension", port, headless=True,
                        extra=[f"--log-net-log={netlog}"])
    try:
        # Chromium's own way to add a store extension from outside: it is
        # fetched and installed from the Web Store on the first start.
        folder = instance.profile / "External Extensions"
        folder.mkdir(parents=True)
        (folder / f"{UBOL}.json").write_text(json.dumps(
            {"external_update_url": "https://clients2.google.com/service/update2/crx"}))
        start_at(instance, "chrome://extensions")
        version = """new Promise(r => chrome.developerPrivate.getExtensionsInfo({}, l =>
            r((l.find(e => e.id === '%s') || {}).version || 'absent')))""" % UBOL
        found, deadline = None, time.monotonic() + 40
        while found in (None, "absent") and time.monotonic() < deadline:
            time.sleep(0.5)
            found = evaluate_async(instance, version, "chrome://extensions")
        check("extension: installed from the Web Store", found not in (None, "absent"), str(found))
        if found in (None, "absent"):
            return
        # Answers when every extension has been checked; never, if checks hang.
        done = evaluate_async(instance, """Promise.race([
            new Promise(r => chrome.developerPrivate.autoUpdate(() => r('finished'))),
            new Promise(r => setTimeout(() => r('no answer in 20 s'), 20000))])""",
            "chrome://extensions")
        check("extension: the update check finishes", done == "finished", str(done))
    finally:
        instance.quit()
    log = netlog.read_text()
    check("extension: it asked the update service about the extension",
          "https://update.googleapis.com/service/update2/json" in log
          and f"x-goog-update-appid: {UBOL}" in log.lower())


def request(app: Path, root: Path, port: int):
    bodies: list[dict] = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_POST(self):
            bodies.append(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
            self.send_response(500)
            self.end_headers()

        def log_message(self, *a):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    instance = Instance(app, root, "request", port, headless=True, extra=[
        f"--component-updater=url-source=http://127.0.0.1:{server.server_address[1]}/"])
    try:
        start_at(instance, "chrome://components")
        rows = finish(instance, 45)
        check("request: a failed check ends", rows and not busy(rows), ", ".join(busy(rows)))
        check("request: recorded", bool(bodies), f"{len(bodies)} requests")
        sent = [b["request"] for b in bodies]
        apps = [a for r in sent for a in r.get("apps", r.get("app", []))]
        if sent:
            print("      sample:", json.dumps(sent[0]))
        check("request: no install id, install date, ping or event",
              apps and not any(k in a for a in apps
                               for k in ("iid", "installdate", "ping", "events", "event")))
        check("request: nothing about management or a Google updater",
              sent and not any(k in r for r in sent for k in ("domainjoined", "updater")))
    finally:
        instance.quit()
        server.shutdown()


def off(app: Path, root: Path, port: int):
    hits: list[str] = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_POST(self):
            hits.append(self.path)
            self.send_response(500)
            self.end_headers()

        def log_message(self, *a):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    instance = Instance(app, root, "off", port, headless=True, extra=[
        f"--component-updater=url-source=http://127.0.0.1:{server.server_address[1]}/"])
    try:
        instance.profile.mkdir(parents=True)
        (instance.profile / "Local State").write_text(
            json.dumps({"component_updates": {"component_updates_enabled": False}}))
        start_at(instance, "chrome://components")
        rows = finish(instance, 30)
        check("off: the entries still end", rows and not busy(rows), ", ".join(busy(rows)))
        check("off: nothing asked for", not hits, f"{len(hits)} requests")
    finally:
        instance.quit()
        server.shutdown()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("app", type=Path)
    parser.add_argument("--keep", action="store_true", help="keep the test profiles")
    parser.add_argument("--only", action="append",
                        choices=("components", "extension", "request", "off"))
    parser.add_argument("--port", type=int, default=9560)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="ramosus-components-"))
    parts = [part for part in (components, extension, request, off)
             if not args.only or part.__name__ in args.only]
    with concurrent.futures.ThreadPoolExecutor(len(parts)) as pool:
        jobs = {pool.submit(part, args.app.resolve(), root, args.port + i): part.__name__
                for i, part in enumerate(parts)}
        for job in concurrent.futures.as_completed(jobs):
            if job.exception():
                check(f"{jobs[job]}: ran", False, repr(job.exception()))
    if args.keep:
        print("profiles kept:", root)
    else:
        shutil.move(str(root), str(Path(tempfile.gettempdir()) / (root.name + ".done")))
    failed = [name for name, ok, _ in results if not ok]
    print("FAILED: " + ", ".join(failed) if failed else "components_check: all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
