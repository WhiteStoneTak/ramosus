"""Measure a Ramosus.app test instance. Standard library only.

Every instance gets its own --user-data-dir under the run root and is driven
through its DevTools port on 127.0.0.1. Only processes this module started,
and their own children, are sampled or signalled: the owner's installed
Ramosus (same bundle id) is never touched. Window checks go by process id, not
by name, for the same reason.

Resource numbers come from proc_pid_rusage (what Activity Monitor shows):
phys_footprint for memory, user+system CPU time, package idle wakeups, and
retired instructions (a measure of work that does not depend on clock speed).
"""
from __future__ import annotations

import ctypes
import json
import os
import re
import shlex
import signal
import statistics
import subprocess
import sys
import time
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
sys.path.insert(0, str(REPO / "mac/tests/e2e"))
from driver import CDP  # noqa: E402  (the e2e suite's stdlib WebSocket client)

EXECUTABLE = "Contents/MacOS/Ramosus"


# ---- per-process resources --------------------------------------------------

class _RusageInfoV4(ctypes.Structure):
    _fields_ = [("ri_uuid", ctypes.c_uint8 * 16)] + [(name, ctypes.c_uint64) for name in (
        "ri_user_time", "ri_system_time", "ri_pkg_idle_wkups", "ri_interrupt_wkups",
        "ri_pageins", "ri_wired_size", "ri_resident_size", "ri_phys_footprint",
        "ri_proc_start_abstime", "ri_proc_exit_abstime", "ri_child_user_time",
        "ri_child_system_time", "ri_child_pkg_idle_wkups", "ri_child_interrupt_wkups",
        "ri_child_pageins", "ri_child_elapsed_abstime", "ri_diskio_bytesread",
        "ri_diskio_byteswritten", "ri_cpu_time_qos_default", "ri_cpu_time_qos_maintenance",
        "ri_cpu_time_qos_background", "ri_cpu_time_qos_utility", "ri_cpu_time_qos_legacy",
        "ri_cpu_time_qos_user_initiated", "ri_cpu_time_qos_user_interactive",
        "ri_billed_system_time", "ri_serviced_system_time", "ri_logical_writes",
        "ri_lifetime_max_phys_footprint", "ri_instructions", "ri_cycles", "ri_billed_energy",
        "ri_serviced_energy", "ri_interval_max_phys_footprint", "ri_runnable_time")]


class _Timebase(ctypes.Structure):
    _fields_ = [("numer", ctypes.c_uint32), ("denom", ctypes.c_uint32)]


_RUSAGE_INFO_V4 = 4
_libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib", use_errno=True)
_libc.proc_pid_rusage.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.POINTER(_RusageInfoV4)]
_libc.proc_pid_rusage.restype = ctypes.c_int
_timebase = _Timebase()
_libc.mach_timebase_info(ctypes.byref(_timebase))


def ticks_to_ns(ticks: int) -> int:
    """rusage CPU times are Mach absolute-time ticks (41.67 ns each on Apple Silicon)."""
    return ticks * _timebase.numer // _timebase.denom


@dataclass
class Usage:
    cpu_ns: int = 0
    footprint: int = 0          # bytes, phys_footprint
    resident: int = 0           # bytes
    idle_wakeups: int = 0
    interrupt_wakeups: int = 0
    instructions: int = 0
    cycles: int = 0
    processes: int = 0

    def __add__(self, other: "Usage") -> "Usage":
        return Usage(*(a + b for a, b in zip(self.astuple(), other.astuple())))

    def __sub__(self, other: "Usage") -> "Usage":
        return Usage(*(a - b for a, b in zip(self.astuple(), other.astuple())))

    def astuple(self):
        return (self.cpu_ns, self.footprint, self.resident, self.idle_wakeups,
                self.interrupt_wakeups, self.instructions, self.cycles, self.processes)


def usage_of(pid: int) -> Usage | None:
    info = _RusageInfoV4()
    if _libc.proc_pid_rusage(pid, _RUSAGE_INFO_V4, ctypes.byref(info)) != 0:
        return None  # gone, or not ours
    return Usage(cpu_ns=ticks_to_ns(info.ri_user_time + info.ri_system_time),
                 footprint=info.ri_phys_footprint, resident=info.ri_resident_size,
                 idle_wakeups=info.ri_pkg_idle_wkups,
                 interrupt_wakeups=info.ri_interrupt_wkups,
                 instructions=info.ri_instructions, cycles=info.ri_cycles, processes=1)


# ---- the process tree -------------------------------------------------------

def parse_ps(text: str) -> list[tuple[int, int, str]]:
    """`ps -axo pid=,ppid=,comm=` lines -> (pid, ppid, command)."""
    rows = []
    for line in text.splitlines():
        parts = line.split(None, 2)
        if len(parts) >= 2 and parts[0].isdigit() and parts[1].isdigit():
            rows.append((int(parts[0]), int(parts[1]), parts[2] if len(parts) > 2 else ""))
    return rows


def descendants(root: int, rows: list[tuple[int, int, str]]) -> list[int]:
    """`root` and every process below it."""
    children: dict[int, list[int]] = {}
    for pid, ppid, _ in rows:
        children.setdefault(ppid, []).append(pid)
    found, stack = [], [root]
    while stack:
        pid = stack.pop()
        if pid in found:
            continue
        found.append(pid)
        stack.extend(children.get(pid, []))
    return found


def process_table() -> list[tuple[int, int, str]]:
    return parse_ps(subprocess.run(["ps", "-axo", "pid=,ppid=,comm="],
                                   capture_output=True, text=True, check=True).stdout)


def kind_of(command: str) -> str:
    """Browser, GPU, renderer or utility, from a helper's command line."""
    if "--type=renderer" in command:
        return "renderer"
    if "--type=gpu-process" in command:
        return "gpu"
    if "--type=utility" in command:
        match = re.search(r"--utility-sub-type=([\w.]+)", command)
        return "utility:" + (match.group(1).split(".")[0] if match else "?")
    if "--type=" in command:
        return re.search(r"--type=([\w-]+)", command).group(1)
    return "browser"


def command_lines(pids: list[int]) -> dict[int, str]:
    """Full command lines (with arguments) of these processes."""
    commands = {}
    out = subprocess.run(["ps", "-o", "pid=,args=", "-p", ",".join(map(str, pids))],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        pid, _, args = line.strip().partition(" ")
        if pid.isdigit():
            commands[int(pid)] = args
    return commands


def instance_usage(root_pid: int) -> tuple[Usage, dict[str, Usage]]:
    """Total usage of a browser and its helpers, and the same by process kind."""
    pids = descendants(root_pid, process_table())
    commands = command_lines(pids)
    total, by_kind = Usage(), {}
    for pid in pids:
        u = usage_of(pid)
        if u is None:
            continue
        total = total + u
        kind = kind_of(commands.get(pid, ""))
        by_kind[kind] = by_kind.get(kind, Usage()) + u
    return total, by_kind


# ---- the owner -------------------------------------------------------------

def hid_idle_seconds() -> float:
    """Seconds since the last keyboard or mouse input on this Mac."""
    out = subprocess.run(["ioreg", "-c", "IOHIDSystem", "-d", "4"],
                         capture_output=True, text=True).stdout
    match = re.search(r'"HIDIdleTime" = (\d+)', out)
    return int(match.group(1)) / 1e9 if match else 0.0


def screen_locked() -> bool:
    """The lock screen is up: other apps' windows are hidden behind it, and
    System Events sees none of them."""
    out = subprocess.run(["ioreg", "-n", "Root", "-d1"], capture_output=True, text=True).stdout
    return '"CGSSessionScreenIsLocked"=Yes' in out


def main_display_asleep() -> bool:
    """The main display is asleep: nothing is presented, so Chromium records
    no frame timings (tab switches) either."""
    out = subprocess.run(["system_profiler", "-json", "SPDisplaysDataType"],
                         capture_output=True, text=True).stdout
    try:
        gpus = json.loads(out).get("SPDisplaysDataType", [])
    except ValueError:
        return False
    for gpu in gpus:
        for display in gpu.get("spdisplays_ndrvs", []):
            if display.get("spdisplays_main") == "spdisplays_yes":
                return display.get("spdisplays_asleep") == "spdisplays_yes"
    return False


def screen_unavailable() -> str | None:
    """Why windows on screen cannot be measured or driven now, or None.
    (2026-12-18: windowed runs started 21 min after the owner left, on a
    locked screen with the display off, and measured nothing on screen.)"""
    if screen_locked():
        return "screen locked"
    if main_display_asleep():
        return "display asleep"
    return None


def wait_until_quiet(min_idle: float, max_load: float | None, deadline: float | None,
                     say=print, screen: bool = False, idle=hid_idle_seconds,
                     load=lambda: os.getloadavg()[0], unavailable=screen_unavailable,
                     sleep=time.sleep) -> bool:
    """Wait until nobody has touched the Mac for `min_idle` seconds and (if set)
    the 1-minute load average is under `max_load`; with `screen` (windowed
    runs), also until the screen is unlocked and the display awake. False at
    the deadline."""
    told = set()
    while True:
        quiet_for, load_now = idle(), load()
        why = unavailable() if screen else None
        if quiet_for >= min_idle and (max_load is None or load_now < max_load) and why is None:
            return True
        if deadline is not None and time.time() > deadline:
            return False
        if why not in told:
            say(f"waiting: idle {quiet_for:.0f}s (need {min_idle:.0f}s), load {load_now:.1f}"
                + (f" (need < {max_load})" if max_load is not None else "")
                + (f", {why}" if why else ""))
            told.add(why)
        sleep(15)


# ---- windows (by pid) ------------------------------------------------------

_WINDOWS_SWIFT = r'''
import CoreGraphics
import Foundation
let pid = Int(CommandLine.arguments[1])!
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String: Any]]
var n = 0
for w in list where (w[kCGWindowOwnerPID as String] as? Int) == pid && (w[kCGWindowLayer as String] as? Int) == 0 { n += 1 }
print(n)
'''


def window_counter(root: Path) -> Path:
    tool = root / "windows-of-pid"
    if not tool.exists():
        source = root / "windows-of-pid.swift"
        source.write_text(_WINDOWS_SWIFT)
        subprocess.run(["swiftc", "-O", "-o", str(tool), str(source)], check=True)
    return tool


# ---- an instance -----------------------------------------------------------

@dataclass
class Instance:
    app: Path
    root: Path
    name: str
    port: int
    headless: bool = False
    extra: list[str] = field(default_factory=list)
    proc: subprocess.Popen | None = None
    started: float = 0.0

    @property
    def profile(self) -> Path:
        return self.root / self.name

    def start(self, *urls: str, timeout: float = 60) -> float:
        """Launch; returns seconds until the DevTools port answers."""
        args = [str(self.app / EXECUTABLE), f"--user-data-dir={self.profile}",
                "--no-first-run", "--no-default-browser-check", "--use-mock-keychain",
                "--no-proxy-server", f"--remote-debugging-port={self.port}"]
        if self.headless:
            args += ["--headless", "--window-size=1400,1000"]
        log = open(self.root / f"{self.name}.log", "ab")
        self.started = time.monotonic()
        self.proc = subprocess.Popen(args + self.extra + list(urls),
                                     stdout=log, stderr=subprocess.STDOUT)
        while time.monotonic() - self.started < timeout:
            try:
                self.json("/json/version")
                return time.monotonic() - self.started
            except Exception:
                if self.proc.poll() is not None:
                    raise RuntimeError(f"{self.name} exited early ({self.proc.returncode})")
                time.sleep(0.02)
        raise RuntimeError(f"{self.name}: no DevTools port after {timeout}s")

    def json(self, path: str):
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}{path}", timeout=5) as r:
            return json.loads(r.read())

    def pages(self) -> list[dict]:
        return [t for t in self.json("/json") if t.get("type") == "page"]

    def activate(self, target_id: str):
        """Bring a tab to front as a click on it would: DevTools' activate runs
        WebContents::Activate -> TabStripModel::ActivateTabAt."""
        urllib.request.urlopen(f"http://127.0.0.1:{self.port}/json/activate/{target_id}",
                               timeout=5).read()

    def open_tab(self, url: str):
        request = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/json/new?{url}", method="PUT")
        urllib.request.urlopen(request, timeout=10).read()

    def page(self, match: str = "") -> CDP:
        for t in self.pages():
            if match in t.get("url", ""):
                return CDP(t["webSocketDebuggerUrl"])
        raise RuntimeError(f"no page matching {match!r}")

    def evaluate(self, expression: str, match: str = ""):
        ws = self.page(match)
        try:
            r = ws.call("Runtime.evaluate", {"expression": expression, "returnByValue": True})
            return r.get("result", {}).get("value")
        finally:
            ws.close()

    def navigate(self, url: str, match: str = ""):
        ws = self.page(match)
        try:
            ws.call("Page.navigate", {"url": url})
        finally:
            ws.close()

    def quit(self, timeout: float = 30):
        """Close through DevTools, as a user quitting; SIGKILL our own pid if stuck."""
        if not self.proc or self.proc.poll() is not None:
            return
        try:
            ws = CDP(self.json("/json/version")["webSocketDebuggerUrl"])
            ws.call("Browser.close")
            ws.close()
        except Exception:
            pass
        try:
            self.proc.wait(timeout)
        except subprocess.TimeoutExpired:
            os.kill(self.proc.pid, signal.SIGKILL)
            self.proc.wait(10)


def parse_variant(spec: str) -> tuple[Path, list[str]]:
    """'A.app' or 'A.app::--flag --other=x': an app and the flags it runs with.
    The whole spec labels the results, so one app can be measured with and
    without a switch."""
    app, _, flags = spec.partition("::")
    return Path(app), shlex.split(flags)


# ---- numbers ---------------------------------------------------------------

def summary(values: list[float]) -> dict:
    values = [v for v in values if v is not None]
    if not values:
        return {"n": 0}
    out = {"n": len(values), "median": statistics.median(values),
           "min": min(values), "max": max(values), "values": values}
    if len(values) > 1:
        out["stdev"] = statistics.stdev(values)
    return out


def ratio(a: float, b: float) -> float | None:
    return a / b if a and b else None
