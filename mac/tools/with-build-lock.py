#!/usr/bin/env python3
"""Serialize a macOS checkout operation (build, package or patch append).

Usage: with-build-lock.py /vendor/root command [args...]
All cooperating commands for a checkout must use the same root.
"""
import fcntl
import os
from pathlib import Path
import subprocess
import sys

if len(sys.argv) < 3:
    raise SystemExit(__doc__)
root = Path(sys.argv[1]).resolve(strict=True)
with (root / ".ramosus-build.lock").open("a+") as lock:
    print(f"Waiting for checkout lock: {root}", flush=True)
    fcntl.flock(lock, fcntl.LOCK_EX)
    env = dict(os.environ, RAMOSUS_VENDOR_ROOT=str(root),
               RAMOSUS_LOCKED_ROOT=str(root))
    raise SystemExit(subprocess.call(sys.argv[2:], env=env))
