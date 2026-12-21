#!/usr/bin/env python3
"""Shields, end to end, in a headless Ramosus test instance. Nothing leaves
the machine: --host-resolver-rules sends every host to a synthetic HTTPS
server on 127.0.0.1 (a throwaway self-signed certificate, which this test
instance alone accepts: --ignore-certificate-errors), which serves a news
page and stand-ins for ad and tracker hosts. URLs carry no port, as on the
web: filter rules like `||host/path` do not match a URL with one.
Its own --user-data-dir; never the installed app or a real profile.

  python3 mac/tests/shields/shields_check.py <Ramosus.app> [--keep]

Checks, with the lists embedded in the app (mac/tools/embed_shields_lists.py):
  network   ad and tracker scripts do not run; the page's own script does;
            blocked images fail; a CDN script loads
  stubs     on work.ink, where uBO swaps doubleclick's gpt.js for its
            harmless stand-in (redirect=googletagservices_gpt.js), the script
            loads (the stub) and the real one never runs
  cosmetic  a generic rule (##.ad-slot) hides its element; the page's
            other elements stay
  scriptlet on youtube.com, uBO's json-prune and set-constant take
            out ad data; on another site they do not
  off       with Shields turned off for the site, all of it loads
"""
from __future__ import annotations

import argparse
import http.server
import json
import shutil
import socketserver
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "perf"))
from perfkit import Instance  # noqa: E402

PAGE = """<!doctype html><title>Shields check</title>
<div id="content">Story</div>
<div class="ad-slot" id="slot">ad</div>
<script>window.results = {};</script>
<script src="https://{site}/app.js"></script>
<script src="https://securepubads.g.doubleclick.net/tag/js/gpt.js"
  onload="results.gptLoaded = true" onerror="results.gptError = true"></script>
<script src="https://connect.facebook.net/en_US/fbevents.js"
  onerror="results.fbError = true"></script>
<script src="https://www.google-analytics.com/analytics.js"
  onload="results.gaLoaded = true" onerror="results.gaError = true"></script>
<script src="https://cdn.jsdelivr.net/npm/lib.js"></script>
<img src="https://pagead2.googlesyndication.com/pagead/ad.gif"
  onload="results.adImg = 'loaded'" onerror="results.adImg = 'error'">
<script>
results.jsonPrune = JSON.parse('{"adPlacements":[1],"ok":1}');
</script>
"""

SCRIPTS = {
    "/app.js": "results.firstParty = true;",
    "/tag/js/gpt.js": "results.gptRan = true;",
    "/en_US/fbevents.js": "results.fbRan = true;",
    "/analytics.js": "results.gaRan = true;",
    "/npm/lib.js": "results.cdn = true;",
}
GIF = (b"GIF89a\x01\x00\x01\x00\x80\x00\x00\x00\x00\x00\xff\xff\xff!\xf9\x04"
       b"\x01\x00\x00\x00\x00,\x00\x00\x00\x00\x01\x00\x01\x00\x00\x02\x02D\x01\x00;")


class Handler(http.server.BaseHTTPRequestHandler):
    hits: list[str] = []

    def do_GET(self):
        host = self.headers.get("Host", "")
        Handler.hits.append(host.split(":")[0] + self.path)
        path = self.path.split("?")[0]
        if path in ("/", "/index.html"):
            body = PAGE.replace("{site}", host.split(":")[0]).encode()
            kind = "text/html"
        elif path in SCRIPTS:
            body, kind = SCRIPTS[path].encode(), "application/javascript"
        elif path.endswith(".gif"):
            body, kind = GIF, "image/gif"
        else:
            self.send_response(404)
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def wait_for(instance, expression, match, timeout=20):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            value = instance.evaluate(expression, match)
            if value:
                return value
        except Exception:
            pass
        time.sleep(0.2)
    return None


def page_state(instance, url_part):
    wait_for(instance, "document.readyState === 'complete'", url_part)
    time.sleep(2.5)  # the generic-rule survey runs at load and after 1 s
    return instance.evaluate("""JSON.stringify({
        results: window.results,
        slotHidden: getComputedStyle(document.getElementById('slot')).display === 'none',
        contentShown: getComputedStyle(document.getElementById('content')).display !== 'none',
    })""", url_part)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("app", type=Path)
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()
    if not (args.app / "Contents/Resources/shields/shields.json").is_file():
        sys.exit("The app has no Shields lists (mac/tools/embed_shields_lists.py).")

    root = Path(tempfile.mkdtemp(prefix="ramosus-shields-"))
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-keyout", str(root / "key.pem"), "-out", str(root / "cert.pem"),
                    "-days", "1", "-subj", "/CN=www.youtube.com"],
                   check=True, capture_output=True)
    tls = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler)
    tls.daemon_threads = True
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(root / "cert.pem", root / "key.pem")
    tls.socket = context.wrap_socket(tls.socket, server_side=True)
    port = tls.server_address[1]
    threading.Thread(target=tls.serve_forever, daemon=True).start()
    instance = Instance(args.app, root, "shields", 9400 + port % 500, headless=True,
                        extra=[f"--host-resolver-rules=MAP * 127.0.0.1:{port}, EXCLUDE localhost",
                               "--ignore-certificate-errors",
                               "--enable-logging=stderr",
                               "--vmodule=ramosus_shields=1,shields_frame=1",
                               "--disable-features=HttpsUpgrades,HttpsFirstBalancedModeAutoEnable"])
    failures = []

    def check(name, ok, detail=""):
        print(f"{'PASS' if ok else 'FAIL'} {name}{(': ' + detail) if detail else ''}")
        if not ok:
            failures.append(name)

    try:
        instance.start("about:blank")
        # The engine compiles on first use; give it a moment, then load.
        time.sleep(3)
        instance.navigate("https://news.test/", "about:blank")
        state = json.loads(page_state(instance, "news.test"))
        r = state["results"] or {}
        print("news.test:", json.dumps(state))
        check("first-party script runs", r.get("firstParty") is True)
        check("CDN script runs", r.get("cdn") is True)
        check("ad script (doubleclick) does not run", not r.get("gptRan"))
        check("tracker (facebook) does not run", not r.get("fbRan"))
        check("tracker (google-analytics) does not run", not r.get("gaRan"))
        check("blocked image fails", r.get("adImg") == "error", str(r.get("adImg")))
        check("cosmetic: ##.ad-slot hidden", state["slotHidden"] is True)
        check("cosmetic: other content shown", state["contentShown"] is True)
        check("scriptlet: not on news.test",
              (r.get("jsonPrune") or {}).get("adPlacements") == [1])
        hit_hosts = {h.split("/")[0] for h in Handler.hits}
        check("no request reached the blocked hosts",
              not ({"securepubads.g.doubleclick.net", "connect.facebook.net",
                    "www.google-analytics.com", "pagead2.googlesyndication.com"} & hit_hosts),
              ", ".join(sorted(hit_hosts)))

        instance.navigate("https://work.ink/", "news.test")
        state = json.loads(page_state(instance, "work.ink"))
        r = state["results"] or {}
        print("work.ink:", json.dumps(state))
        check("stub: gpt.js answered by uBO's stand-in on work.ink",
              r.get("gptLoaded") is True and not r.get("gptRan"),
              f"loaded={r.get('gptLoaded')} ran={r.get('gptRan')}")
        check("stub: the stand-in defines googletag",
              instance.evaluate("typeof window.googletag === 'object'", "work.ink") is True)

        instance.navigate("https://www.youtube.com/", "work.ink")
        state = json.loads(page_state(instance, "youtube.com"))
        r = state["results"] or {}
        print("youtube.com:", json.dumps(state))
        prune = r.get("jsonPrune") or {}
        check("scriptlet: json-prune on youtube.com drops adPlacements",
              "adPlacements" not in prune and prune.get("ok") == 1, json.dumps(prune))
        constant = instance.evaluate(
            "(window.ytInitialPlayerResponse = {adSlots: 1, x: 2}, "
            "JSON.stringify(window.ytInitialPlayerResponse))", "youtube.com")
        check("scriptlet: set-constant on youtube.com drops adSlots",
              constant == '{"x":2}', str(constant))
        check("cosmetic: generichide on www.youtube.com honoured",
              state["slotHidden"] is False)

        # Off for news.test, as the tab menu's "Turn Off Shields" leaves it
        # (mori.shields.off_sites), written while the browser is stopped.
        instance.quit()
        prefs_path = instance.profile / "Default" / "Preferences"
        prefs = json.loads(prefs_path.read_text())
        prefs.setdefault("mori", {}).setdefault("shields", {})["off_sites"] = ["news.test"]
        prefs_path.write_text(json.dumps(prefs))
        instance.start("about:blank")
        time.sleep(2)
        instance.navigate("https://news.test/", "about:blank")
        state = json.loads(page_state(instance, "news.test"))
        r = state["results"] or {}
        print("news.test, Shields off:", json.dumps(state))
        check("off for the site: ad and tracker scripts run",
              r.get("gptRan") is True and r.get("fbRan") is True and r.get("gaRan") is True)
        check("off for the site: nothing hidden", state["slotHidden"] is False)
        instance.navigate("https://work.ink/", "news.test")
        state = json.loads(page_state(instance, "work.ink"))
        r = state["results"] or {}
        check("off for one site only: work.ink still blocks", not r.get("fbRan"))
    finally:
        instance.quit()
        tls.shutdown()
        if args.keep:
            print("profile kept:", root)
        else:
            shutil.move(str(root), str(Path(tempfile.gettempdir()) / (root.name + ".done")))
    print("FAILED: " + ", ".join(failures) if failures else "shields_check: all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
