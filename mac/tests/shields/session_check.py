#!/usr/bin/env python3
"""A signed-in session survives reloads through a service worker, with Shields.

  python3 mac/tests/shields/session_check.py <Ramosus.app> [--shields-off]

Headless, throwaway profile; every host resolves to a server here, which calls
itself www.netflix.com so that the real rules and scriptlets for that site
apply (nothing reaches Netflix). As strict sites do, the server gives a new
token with every page and signs out who comes back with an old one. The page
installs a service worker that passes every request on, page loads included,
and sends telemetry that Shields blocks, from the page and from the worker.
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

SITE = "www.netflix.com"
FLAGS = "Domain=.netflix.com; Path=/; Max-Age=31536000; Secure"
WORKER = """
self.addEventListener('install', e => self.skipWaiting());
self.addEventListener('activate', e => e.waitUntil(clients.claim()));
self.addEventListener('fetch', e => {
  if (e.request.mode === 'navigate')
    fetch('/log/www/1', {method: 'POST', body: '{}'}).catch(() => {});
  e.respondWith(fetch(e.request));
});
"""
PAGE = """<!DOCTYPE html><title>%s</title><script>
window.done = (async () => {
  await navigator.serviceWorker.register('/service-worker.js');
  await navigator.serviceWorker.ready;
  const tries = [];
  for (const u of ['/log/www/1', 'https://logs.netflix.com/log/www/cl/2'])
    tries.push(await fetch(u, {method: 'POST', body: '{}'}).then(r => r.status, () => 'blocked'));
  const post = await fetch('/api', {method: 'POST', body: '{"a":1}', credentials: 'include',
    headers: {'Content-Type': 'application/json'}}).then(r => r.json());
  window.report = {title: document.title, worker: !!navigator.serviceWorker.controller, tries, post};
})().catch(e => window.report = {error: String(e)});
</script>"""


class Site:
    token = 0
    log: list[str] = []


class Handler(http.server.BaseHTTPRequestHandler):
    def cookies(self):
        return dict(p.strip().split("=", 1) for p in (self.headers.get("Cookie") or "").split(";")
                    if "=" in p)

    def answer(self, body: str, kind: str, extra=(), status=200):
        data = body.encode()
        self.send_response(status)
        for k, v in [("Content-Type", kind), ("Content-Length", str(len(data))),
                     ("Cache-Control", "no-store"), *extra]:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def valid(self):
        c = self.cookies()
        return c.get("NetflixId") == c.get("SecureNetflixId") == f"t{Site.token}"

    def fresh(self):
        Site.token += 1
        return [("Set-Cookie", f"NetflixId=t{Site.token}; {FLAGS}; SameSite=Lax"),
                ("Set-Cookie", f"SecureNetflixId=t{Site.token}; {FLAGS}; HttpOnly; SameSite=Strict")]

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/service-worker.js":
            return self.answer(WORKER, "application/javascript")
        if path == "/login":
            return self.answer("", "text/html", [*self.fresh(), ("Location", "/hop")], 302)
        if path == "/hop":  # a redirect that renews the token, as after sign-in
            ok = self.valid()
            return self.answer("", "text/html", [*(self.fresh() if ok else ()),
                               ("Location", "/browse" if ok else "/signup")], 302)
        if path == "/browse":
            if not self.valid():
                Site.log.append(f"signed out: {sorted(self.cookies())}")
                return self.answer("", "text/html", [("Location", "/signup")], 302)
            return self.answer(PAGE % "signed in", "text/html", self.fresh())
        if path == "/signup":
            return self.answer("<title>signed out</title><script>report={title:'signed out'}</script>",
                               "text/html")
        self.answer("", "text/plain", status=404)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        self.answer(json.dumps({"valid": self.valid(), "body": body}), "application/json")

    def log_message(self, *args):
        pass


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("app", type=Path)
    parser.add_argument("--shields-off", action="store_true")
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="ramosus-session-"))
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout",
                    str(root / "key.pem"), "-out", str(root / "cert.pem"), "-days", "1",
                    "-subj", f"/CN={SITE}"], check=True, capture_output=True)
    # Service workers need a certificate that is trusted, not one waved through.
    spki = subprocess.run(
        f"openssl x509 -in '{root}/cert.pem' -pubkey -noout | openssl pkey -pubin -outform der | "
        "openssl dgst -sha256 -binary | openssl base64", shell=True, check=True,
        capture_output=True, text=True).stdout.strip()
    tls = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler)
    tls.daemon_threads = True
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(root / "cert.pem", root / "key.pem")
    tls.socket = context.wrap_socket(tls.socket, server_side=True)
    port = tls.server_address[1]
    threading.Thread(target=tls.serve_forever, daemon=True).start()
    instance = Instance(args.app.resolve(), root, "session", 9800 + port % 90, headless=True, extra=[
        f"--host-resolver-rules=MAP * 127.0.0.1:{port}, EXCLUDE localhost",
        f"--ignore-certificate-errors-spki-list={spki}"])
    if args.shields_off:
        folder = instance.profile / "Default"
        folder.mkdir(parents=True)
        (folder / "Preferences").write_text(json.dumps({"mori": {"shields": {"enabled": False}}}))
    failures = 0

    def check(name, ok, detail=""):
        nonlocal failures
        failures += not ok
        print(("ok    " if ok else "FAIL  ") + name + (f"  [{detail}]" if detail else ""))

    def report():
        end = time.monotonic() + 15
        while time.monotonic() < end:
            try:
                v = instance.evaluate("window.report && !window.seen && (window.seen = 1, "
                                      "JSON.stringify(window.report))", SITE)
                if v:
                    return json.loads(v)
            except Exception:
                pass
            time.sleep(0.1)
        return {"title": "no report"}

    try:
        instance.start("about:blank")
        time.sleep(4)  # the lists load
        instance.navigate(f"https://{SITE}/login")
        first = report()
        check("signed in", first.get("title") == "signed in", json.dumps(first))
        for n in range(1, 7):
            ws = instance.page(SITE)
            ws.call("Page.reload", {"ignoreCache": n == 6})
            ws.close()
            r = report()
            check(f"reload {n}{' (no cache, no worker)' if n == 6 else ''}: still signed in",
                  r.get("title") == "signed in" and (r.get("post") or {}).get("valid") is True
                  and r["post"].get("body") == '{"a":1}' and (n == 6 or r.get("worker")),
                  json.dumps(r))
        for line in Site.log:
            print("      server:", line)
    finally:
        instance.quit()
        tls.shutdown()
        shutil.rmtree(root, ignore_errors=True)
    print("session_check: " + ("all passed" if not failures else f"{failures} failed"))
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
