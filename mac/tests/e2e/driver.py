"""Drive a real Ramosus.app on macOS for end-to-end tests. Standard library only.

Page state comes from the DevTools endpoint (--remote-debugging-port on 127.0.0.1),
browser chrome state from the macOS accessibility tree (System Events), input from
System Events key codes and AXPress. The terminal needs Accessibility permission
(System Settings > Privacy & Security > Accessibility).

Safety: every browser gets its own --user-data-dir under the run root and a
localhost fixture server; the driver never touches ~/Library/Application Support
and only signals processes it started. See README.md.
"""
from __future__ import annotations

import base64
import hashlib
import http.server
import json
import os
import re
import signal
import socket
import struct
import subprocess
import threading
import time
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
PROCESS_NAME = "Ramosus"
EISU = 102  # Switches a Japanese IME to direct input, so typed text is not composed.

KEY = {"return": 36, "escape": 53, "left": 123, "right": 124, "down": 125, "up": 126,
       "w": 13, "t": 17, "p": 35, "q": 12, "l": 37, "1": 18, "2": 19, "3": 20,
       "[": 33, "]": 30, "tab": 48, "n": 45, "r": 15}


PUNCTUATION = set("[]/,.;'-=\\`")


class DriverError(Exception):
    """The test could not be carried out (not a failed assertion)."""


def find_app() -> Path:
    candidates = [os.environ.get("RAMOSUS_APP"),
                  REPO / "ungoogled-chromium-mac/build/src/out/Default/Ramosus.app",
                  REPO / "dist/Ramosus.app"]
    for c in candidates:
        if c and Path(c).is_dir():
            return Path(c)
    raise DriverError("no Ramosus.app: build it or set RAMOSUS_APP")


def osa(*args: str, language: str | None = None, timeout: int = 60) -> str:
    """Run an inline AppleScript (one argument), or, with language set, a script
    file followed by its arguments."""
    if language:
        cmd = ["osascript", "-l", language, *args]
    else:
        cmd = ["osascript", "-e", args[0]]
    done = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    if done.returncode != 0:
        raise DriverError(f"osascript failed: {done.stderr.strip()}")
    return done.stdout.strip()


# ---- A tiny DevTools websocket client ---------------------------------------

class CDP:
    def __init__(self, ws_url: str):
        parsed = urllib.parse.urlparse(ws_url)
        self.sock = socket.create_connection((parsed.hostname, parsed.port), timeout=20)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall((f"GET {parsed.path} HTTP/1.1\r\nHost: {parsed.netloc}\r\n"
                           f"Upgrade: websocket\r\nConnection: Upgrade\r\n"
                           f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        reply = b""
        while b"\r\n\r\n" not in reply:
            reply += self.sock.recv(1024)
        if b" 101 " not in reply.split(b"\r\n")[0]:
            raise DriverError("websocket upgrade refused")
        self.next_id = 0

    def _send(self, text: str):
        data = text.encode()
        header = bytearray([0x81])
        n = len(data)
        if n < 126:
            header.append(0x80 | n)
        elif n < 65536:
            header += bytes([0x80 | 126]) + struct.pack(">H", n)
        else:
            header += bytes([0x80 | 127]) + struct.pack(">Q", n)
        mask = os.urandom(4)
        self.sock.sendall(bytes(header) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def _recv_exact(self, n: int) -> bytes:
        buf = b""
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise DriverError("websocket closed")
            buf += chunk
        return buf

    def _recv(self) -> str:
        message = b""
        while True:
            b1, b2 = self._recv_exact(2)
            n = b2 & 0x7F
            if n == 126:
                n = struct.unpack(">H", self._recv_exact(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self._recv_exact(8))[0]
            message += self._recv_exact(n)
            if b1 & 0x80:
                return message.decode()

    def call(self, method: str, params: dict | None = None) -> dict:
        self.next_id += 1
        mid = self.next_id
        self._send(json.dumps({"id": mid, "method": method, "params": params or {}}))
        while True:
            reply = json.loads(self._recv())
            if reply.get("id") == mid:
                if "error" in reply:
                    raise DriverError(f"{method}: {reply['error']}")
                return reply.get("result", {})

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


# ---- Localhost fixture pages ------------------------------------------------

class Fixture:
    """Serves /<name>.html pages titled "<name>" on 127.0.0.1 (random port)."""

    def __init__(self):
        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                name = self.path.strip("/").removesuffix(".html") or "index"
                ctype = "text/html"
                extra = []
                if name == "download":
                    body, ctype = b"synthetic download\n", "application/octet-stream"
                    extra = [("Content-Disposition", 'attachment; filename="ramosus-e2e.bin"')]
                elif name == "perm":
                    body = (b"<!doctype html><title>perm</title><script>window.result='pending';"
                            b"navigator.geolocation.getCurrentPosition(function(){window.result='granted'},"
                            b"function(e){window.result='denied:'+e.code})</script>")
                elif name == "peeklink":
                    body = (b'<!doctype html><title>peeklink</title><a id="l" href="/target.html" '
                            b'style="display:block;position:absolute;left:10px;top:10px;width:300px;height:100px">open</a>')
                elif name == "peekperm":
                    body = (b'<!doctype html><title>peekperm</title><a id="l" href="/perm.html" '
                            b'style="display:block;position:absolute;left:10px;top:10px;width:300px;height:100px">open</a>')
                elif name == "cookie":
                    body = b"<!doctype html><title>cookie</title><script>document.cookie='k=v; path=/'</script>"
                else:
                    body = f"<!doctype html><title>{name}</title><h1>{name}</h1>".encode()
                self.send_response(200)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(body)))
                for k, v in extra:
                    self.send_header(k, v)
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *a):
                pass
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def url(self, name: str, host: str = "127.0.0.1") -> str:
        return f"http://{host}:{self.port}/{name}.html"

    def stop(self):
        self.server.shutdown()


# ---- The browser ------------------------------------------------------------

class App:
    def __init__(self, root: Path, name: str, port: int):
        self.profile = root / name
        self.profile.mkdir(parents=True, exist_ok=True)
        self.port = port
        self.proc: subprocess.Popen | None = None
        self.log = root / f"{name}.log"
        self.app = find_app()

    # lifecycle
    def start(self, *urls: str, extra: list[str] | None = None, timeout: int = 40):
        exe = self.app / "Contents/MacOS" / PROCESS_NAME
        self.proc = subprocess.Popen(
            # --use-mock-keychain: test profiles never touch the real macOS
            # Keychain. Without it every launch of a new (ad-hoc signed) build
            # asks for "Ramosus Safe Storage", and until someone answers the
            # cookie store can't open: HTTP requests and shutdown hang.
            [str(exe), f"--user-data-dir={self.profile}", "--no-first-run",
             "--no-default-browser-check", "--use-mock-keychain",
             f"--remote-debugging-port={self.port}",
             *(extra or []), *urls],
            stdout=open(self.log, "ab"), stderr=subprocess.STDOUT)
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                self._json("/json/version")
                break
            except Exception:
                if self.proc.poll() is not None:
                    raise DriverError(f"browser exited early ({self.proc.returncode}); see {self.log}")
                time.sleep(0.3)
        else:
            raise DriverError("browser did not open its DevTools port")
        self.activate()
        # A window must exist before the tests drive it.
        self.wait(lambda: self.window_count() >= 1, 20, "no window")

    def activate(self):
        osa(f'tell application "System Events" to set frontmost of (first process whose unix id is {self.proc.pid}) to true')
        time.sleep(0.6)

    def quit(self, timeout: int = 25):
        """Close it through DevTools, as a user quitting, and wait for exit."""
        if not self.proc or self.proc.poll() is not None:
            return
        try:
            version = self._json("/json/version")
            ws = CDP(version["webSocketDebuggerUrl"])
            ws.call("Browser.close")
            ws.close()
        except Exception:
            pass
        try:
            self.proc.wait(timeout)
        except subprocess.TimeoutExpired:
            self.kill()

    def kill(self):
        """SIGKILL: a crash, for recovery tests. Only ever our own process."""
        if self.proc and self.proc.poll() is None:
            os.kill(self.proc.pid, signal.SIGKILL)
            self.proc.wait(10)

    # DevTools
    def _json(self, path: str):
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}{path}", timeout=5) as r:
            return json.loads(r.read())

    def tabs(self) -> list[dict]:
        return [t for t in self._json("/json") if t["type"] == "page"]

    def open_tab(self, url: str):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}/json/new?{url}", method="PUT")
        urllib.request.urlopen(req, timeout=10).read()

    def tab_cdp(self, match: str) -> CDP:
        for t in self.tabs():
            if match in t["url"] or match in t["title"]:
                return CDP(t["webSocketDebuggerUrl"])
        raise DriverError(f"no tab matching {match!r}")

    def navigate(self, match: str, url: str):
        ws = self.tab_cdp(match)
        try:
            ws.call("Page.navigate", {"url": url})
        finally:
            ws.close()

    def evaluate(self, match: str, expression: str):
        ws = self.tab_cdp(match)
        try:
            r = ws.call("Runtime.evaluate", {"expression": expression, "returnByValue": True})
            return r["result"].get("value")
        finally:
            ws.close()

    def click_in_page(self, match: str, x: int, y: int, alt: bool = False):
        """A real input-pipeline click at page coordinates (modifiers: Alt = 1)."""
        ws = self.tab_cdp(match)
        try:
            for kind in ("mousePressed", "mouseReleased"):
                ws.call("Input.dispatchMouseEvent", {"type": kind, "x": x, "y": y, "button": "left",
                                                      "clickCount": 1, "modifiers": 1 if alt else 0})
        finally:
            ws.close()

    def titles(self) -> list[str]:
        return sorted(t["title"] for t in self.tabs() if t["url"].startswith("http"))

    # accessibility
    def ax(self) -> list[tuple[int, str, str, str, str]]:
        text = osa(str(HERE / "ax_dump.js"), str(self.proc.pid), language="JavaScript")
        rows = []
        for line in text.split("\n"):
            parts = line.split("\t")
            if len(parts) >= 5:
                rows.append((int(parts[0]), parts[1], parts[2], parts[3], parts[4]))
        return rows

    def ax_outside_spaces(self):
        """AX rows, without those inside the Spaces switcher (its chips are radio
        buttons too, as the tabs are)."""
        out, skipping, depth = [], False, 0
        for row in self.ax():
            d, role, name, desc, _ = row
            if skipping and d > depth:
                continue
            skipping = False
            if role == "AXGroup" and (name == "Spaces" or desc == "Spaces"):
                skipping, depth = True, d
                continue
            out.append(row)
        return out

    def ax_names(self, role: str) -> list[str]:
        return [name or desc for _, r, name, desc, _ in self.ax_outside_spaces() if r == role]

    def press_space(self, name: str):
        """Switch to a Space by pressing its chip."""
        self.press("AXRadioButton", name, spaces=True)

    def sidebar_rows(self) -> list[dict]:
        """The sidebar's tab rows: title, pinned (a favorite), selected."""
        rows = []
        for _, role, name, desc, value in self.ax_outside_spaces():
            if role == "AXRadioButton":
                label = name or desc
                pinned = " - Pinned" in label
                title = re.sub(r" - Memory usage.*$", "", label).replace(" - Pinned", "")
                rows.append({"title": title, "pinned": pinned, "selected": value == "true"})
        return rows

    def sidebar_tabs(self) -> list[str]:
        """Titles of the sidebar's tab rows (they carry a memory suffix in the AX name)."""
        return [r["title"] for r in self.sidebar_rows()]

    def folders(self) -> list[str]:
        """Names of the sidebar's folder headers (AXButtons that are neither chrome nor Spaces)."""
        chrome = {"New Tab", "Clear", "Space options", "Copy link", "Library", "New…",
                  "Back", "Forward", "Reload", "New Space", "Command bar"}
        out, in_spaces, depth = [], False, 0
        for d, role, name, desc, _ in self.ax_outside_spaces():
            label = name or desc
            if (role == "AXButton" and d == 11 and label and label not in chrome):
                out.append(label)
        return out

    def spaces(self) -> list[str]:
        rows = self.ax()
        out, inside, depth = [], False, 0
        for d, role, name, desc, _ in rows:
            if role == "AXGroup" and (name == "Spaces" or desc == "Spaces"):
                inside, depth = True, d
                continue
            if inside:
                if d <= depth:
                    break
                if role in ("AXButton", "AXRadioButton") and (name or desc) != "New Space":
                    out.append(name or desc)
        return out

    def window_count(self) -> int:
        try:
            return int(osa(f'tell application "System Events" to tell (first process whose unix id is {self.proc.pid}) to get count of windows'))
        except DriverError:
            return 0

    def press(self, role: str, label: str, tries: int = 6, spaces: bool = False):
        """AXPress the first element with this role and name; the tree can lag a
        moment behind the screen (chips are rebuilt on every change), so retry."""
        for attempt in range(tries):
            if osa(str(HERE / "ax_press.js"), str(self.proc.pid), role, label, language="JavaScript") == "ok":
                return
            time.sleep(0.5)
        raise DriverError(f"no {role} named {label!r}")

    # input
    def send_keys(self, *actions: str):
        """System Events actions (`key code 36`, `keystroke "a"`, `delay 0.1`).
        System Events types into whatever app is in front, so nothing is sent
        unless this test browser is the frontmost app: never into the owner's
        own apps if they come back to the Mac during a run."""
        osa('tell application "System Events"\n'
            f'if (unix id of (first process whose frontmost is true)) is not {self.proc.pid} then '
            'error "the test browser is not the frontmost app; no key sent"\n'
            + "\n".join(actions) + "\nend tell")

    def key(self, name: str, *modifiers: str):
        """Press a key. Punctuation goes by character (physical key codes differ
        between keyboard layouts, e.g. JIS); letters, digits and named keys by code."""
        mods = ", ".join(f"{m} down" for m in modifiers)
        using = f" using {{{mods}}}" if mods else ""
        if name in PUNCTUATION:
            self.send_keys(f'keystroke "{name}"{using}')
        else:
            self.send_keys(f"key code {KEY[name]}{using}")
        time.sleep(0.4)

    def type(self, text: str):
        # On macOS 27 with a Japanese input method, a multi-character keystroke is
        # composed (kana) and a typed space is dropped. Send one character at a
        # time, direct-input (Eisu) before each, and the space bar by key code.
        for ch in text:
            if ch == " ":
                char = "key code 49"
            else:
                char = 'keystroke "' + ch.replace('\\', '\\\\').replace('"', '\\"') + '"'
            self.send_keys(f"key code {EISU}", "delay 0.1", char)
            time.sleep(0.1)
        time.sleep(0.3)

    def command(self, query: str):
        """Cmd+T opens the command bar; type and run the first match."""
        self.key("t", "command")
        self.type(query)
        time.sleep(0.6)
        self.key("return")

    def set_window_size(self, width: int, height: int, left: int = 40, top: int = 60, match: str = ""):
        """Resize the window through DevTools (points). `match` picks the page that
        belongs to a window (a Peek page has none)."""
        page = next((t for t in self.tabs() if match in t["url"]), self.tabs()[0])
        ws = CDP(self._json("/json/version")["webSocketDebuggerUrl"])
        try:
            win = ws.call("Browser.getWindowForTarget", {"targetId": page["id"]})["windowId"]
            ws.call("Browser.setWindowBounds", {"windowId": win, "bounds": {
                "left": left, "top": top, "width": width, "height": height, "windowState": "normal"}})
        finally:
            ws.close()
        time.sleep(1.0)

    # evidence
    def screenshot(self, path: Path):
        rows = subprocess.run([str(self._winid()), PROCESS_NAME], capture_output=True, text=True).stdout.split("\n")
        windows = sorted((r.split() for r in rows if r.strip()), key=lambda r: -float(r[2]) * float(r[3]))
        pid = str(self.proc.pid)
        windows = [w for w in windows if w[1] == pid]
        if not windows:
            raise DriverError("no window to capture")
        subprocess.run(["screencapture", "-x", "-o", "-l", windows[0][0], str(path)], check=True)

    def _winid(self) -> Path:
        out = Path(os.environ.get("TMPDIR", "/tmp")) / "ramosus-e2e-winid"
        if not out.exists():
            subprocess.run(["swiftc", "-O", "-o", str(out), str(HERE / "winid.swift")], check=True)
        return out

    def wait(self, cond, timeout: float, what: str):
        end = time.time() + timeout
        last = None
        while time.time() < end:
            try:
                if cond():
                    return
            except DriverError as e:
                last = e
            time.sleep(0.3)
        raise AssertionError(f"timed out waiting for: {what}" + (f" ({last})" if last else ""))
