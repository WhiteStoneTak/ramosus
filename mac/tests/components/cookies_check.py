#!/usr/bin/env python3
"""Sign-in cookies survive a reload and a restart: a headless Ramosus test
instance with a throwaway profile and a synthetic HTTPS site (all hosts resolve
to this machine, nothing leaves it).

  python3 mac/tests/components/cookies_check.py <Ramosus.app>

www.stream.test signs in on /login (redirect, HttpOnly + Secure cookies for the
whole domain, as streaming sites do) and shows what each request carried.
"""
from __future__ import annotations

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

YEAR = "Max-Age=31536000"
COOKIES = [
    f"PlainId=a; Domain=.stream.test; Path=/; {YEAR}",
    f"SecureId=b; Domain=.stream.test; Path=/; {YEAR}; Secure; HttpOnly; SameSite=Strict",
    f"LaxId=c; Path=/; {YEAR}; Secure; HttpOnly; SameSite=Lax",
    f"NoneId=d; Domain=.stream.test; Path=/; {YEAR}; Secure; SameSite=None",
    f"__Host-part=e; Path=/; {YEAR}; Secure; SameSite=None; Partitioned",
    f"BigId={'x' * 3500}; Domain=.stream.test; Path=/; {YEAR}; Secure; HttpOnly",
    "SessionId=f; Domain=.stream.test; Path=/; Secure; HttpOnly",
]
NAMES = {c.split("=")[0] for c in COOKIES}


def names(header: str | None) -> list[str]:
    return sorted(p.strip().split("=")[0] for p in (header or "").split(";") if p.strip())


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/login":
            self.send_response(302)
            for cookie in COOKIES:
                self.send_header("Set-Cookie", cookie)
            self.send_header("Location", "/browse")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        got = names(self.headers.get("Cookie"))
        if path == "/api":
            body, kind = json.dumps(got).encode(), "application/json"
        else:
            body = (f"<!DOCTYPE html><script>window.sent={json.dumps(got)};"
                    "localStorage.n=(+localStorage.n||0)+1;"
                    "fetch('https://api.stream.test/api',{credentials:'include'})"
                    ".then(r=>r.json()).then(j=>window.api=j,e=>window.api=String(e))"
                    "</script>").encode()
            kind = "text/html"
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Access-Control-Allow-Origin", "https://www.stream.test")
        self.send_header("Access-Control-Allow-Credentials", "true")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def main() -> int:
    app = Path(sys.argv[1]).resolve()
    root = Path(tempfile.mkdtemp(prefix="ramosus-cookies-"))
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout",
                    str(root / "key.pem"), "-out", str(root / "cert.pem"), "-days", "1",
                    "-subj", "/CN=www.stream.test"], check=True, capture_output=True)
    tls = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler)
    tls.daemon_threads = True
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(root / "cert.pem", root / "key.pem")
    tls.socket = context.wrap_socket(tls.socket, server_side=True)
    port = tls.server_address[1]
    threading.Thread(target=tls.serve_forever, daemon=True).start()
    failures = 0

    def check(name, ok, detail=""):
        nonlocal failures
        failures += not ok
        print(("ok    " if ok else "FAIL  ") + name + (f"  [{detail}]" if detail else ""))

    def launch():
        i = Instance(app, root, "cookies", 9900 + port % 90, headless=True, extra=[
            f"--host-resolver-rules=MAP * 127.0.0.1:{port}, EXCLUDE localhost",
            "--ignore-certificate-errors"])
        i.start("about:blank")
        end = time.monotonic() + 20
        while not i.pages() and time.monotonic() < end:
            time.sleep(0.2)
        return i

    def state(i, visits):
        end = time.monotonic() + 15
        while time.monotonic() < end:
            try:
                v = i.evaluate("window.api && JSON.stringify([window.sent, window.api, "
                               "+localStorage.n])", "stream.test")
                if v and json.loads(v)[2] >= visits:
                    return json.loads(v)
            except Exception:
                pass
            time.sleep(0.2)
        return [[], [], 0]

    instance = launch()
    try:
        instance.navigate("https://www.stream.test/login")
        sent, api, _ = state(instance, 1)
        check("signed in: the page's request carries every cookie", set(sent) == NAMES,
              ", ".join(sorted(set(sent) ^ NAMES)))
        visits = 1
        for bypass in (False, False, True):
            ws = instance.page("stream.test")
            ws.call("Page.reload", {"ignoreCache": bypass})
            ws.close()
            visits += 1
            sent, api, n = state(instance, visits)
            label = f"reload {visits - 1}" + (" (no cache)" if bypass else "")
            check(f"{label}: every cookie sent again", set(sent) == NAMES,
                  ", ".join(sorted(set(sent) ^ NAMES)))
            check(f"{label}: the API host gets the domain cookies",
                  set(api) == NAMES - {"LaxId", "__Host-part"}, str(api))
        time.sleep(1)
        instance.quit()
        instance = launch()
        instance.navigate("https://www.stream.test/browse")
        sent, api, n = state(instance, visits + 1)
        check("restart: the lasting cookies are kept", NAMES - {"SessionId"} <= set(sent),
              ", ".join(sorted((NAMES - {"SessionId"}) - set(sent))))
        check("restart: local storage is kept", n >= visits + 1, str(n))
    finally:
        instance.quit()
        tls.shutdown()
        shutil.rmtree(root, ignore_errors=True)
    print("cookies_check: " + ("all passed" if not failures else f"{failures} failed"))
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
