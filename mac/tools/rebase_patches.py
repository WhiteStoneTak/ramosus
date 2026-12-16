#!/usr/bin/env python3
"""Rebase Ramosus's own patches onto a new Chromium tree, one patch at a time.

  mac/tools/rebase_patches.py run    <src> <work>   apply patches in order until one
                                                    does not apply; leaves its rejects
  mac/tools/rebase_patches.py finish <src> <work>   after fixing the rejects by hand,
                                                    rewrite that patch from the tree
                                                    and continue with `run`

Patch order is linux/patches/*.patch then mac/patches/after-linux/*.patch, as in
mac/build.sh. <work> keeps the state: which patches are applied and, for the
patch being fixed, a copy of each file it touches as it was before.
Nothing is deleted: rejects are moved into <work>/rej/ once the patch is fixed.
"""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def patches():
    return sorted((ROOT / "linux/patches").glob("*.patch")) + \
        sorted((ROOT / "mac/patches/after-linux").glob("*.patch"))


def touched(patch):
    files = []
    for line in patch.read_text(errors="replace").splitlines():
        m = re.match(r"^\+\+\+ b/(\S+)", line)
        if m and m.group(1) not in files:
            files.append(m.group(1))
    return files


def header(patch):
    out = []
    for line in patch.read_text(errors="replace").splitlines(keepends=True):
        if line.startswith(("--- ", "diff ")):
            break
        out.append(line)
    return "".join(out)


def patch_cmd(src, patch, *extra):
    with open(patch, "rb") as f:
        return subprocess.run(["patch", "-d", str(src), "-p1", "-N",
                               "--no-backup-if-mismatch", *extra],
                              stdin=f, capture_output=True, text=True)


def load(work):
    state = work / "state.json"
    return json.loads(state.read_text()) if state.exists() else {"done": [], "fixing": None}


def save(work, st):
    (work / "state.json").write_text(json.dumps(st, indent=1))


def run(src, work):
    st = load(work)
    if st["fixing"]:
        sys.exit(f"still fixing {st['fixing']}: fix its rejects, then `finish`")
    for p in patches():
        rel = str(p.relative_to(ROOT))
        if rel in st["done"]:
            continue
        if patch_cmd(src, p, "--dry-run", "-s").returncode == 0:
            r = patch_cmd(src, p, "-s")
            if r.returncode:
                sys.exit(f"{rel}: dry run passed but apply failed:\n{r.stdout}{r.stderr}")
            st["done"].append(rel)
            save(work, st)
            continue
        pre = work / "pre"
        if pre.exists():
            shutil.move(str(pre), str(work / f"pre-old-{len(st['done'])}"))
        for f in touched(p):
            s = src / f
            if s.exists():
                (pre / f).parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(s, pre / f)
        r = patch_cmd(src, p)
        st["fixing"] = rel
        save(work, st)
        rejects = [f for f in touched(p) if (src / (f + ".rej")).exists()]
        print(f"NEEDS FIX {rel} ({len(st['done'])} applied before it)")
        print("\n".join(l for l in r.stdout.splitlines() if "fail" in l or "No such" in l))
        missing = [f for f in touched(p) if not (src / f).exists()]
        if missing:
            print("MISSING FILES (renamed or removed upstream; port by hand):",
                  *missing, sep="\n  ")
        print("rejects:", *rejects, sep="\n  ")
        return 1
    print(f"ALL APPLIED ({len(st['done'])})")
    return 0


def finish(src, work):
    st = load(work)
    rel = st["fixing"]
    if not rel:
        sys.exit("nothing to finish")
    p = ROOT / rel
    left = [f for f in touched(p) if (src / (f + ".rej")).exists()]
    rejdir = work / "rej"
    for f in left:
        dst = rejdir / (f + ".rej")
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(src / (f + ".rej")), str(dst))
    pre = work / "pre"
    body = []
    for f in touched(p):
        a = pre / f
        b = src / f
        r = subprocess.run(["diff", "-u", "--label", f"a/{f}", "--label", f"b/{f}",
                            str(a) if a.exists() else "/dev/null",
                            str(b) if b.exists() else "/dev/null"],
                           capture_output=True, text=True)
        if r.returncode > 1:
            sys.exit(r.stderr)
        if r.stdout:
            body.append(r.stdout)
        else:
            print(f"warning: {f} has no change left in {rel}")
    p.write_text(header(p) + "".join(body))
    st["done"].append(rel)
    st["fixing"] = None
    save(work, st)
    print(f"REWROTE {rel} ({len(left)} reject files moved to {rejdir})")
    return 0


if __name__ == "__main__":
    cmd, src, work = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    work.mkdir(parents=True, exist_ok=True)
    sys.exit({"run": run, "finish": finish}[cmd](src, work))
