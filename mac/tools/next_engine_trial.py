#!/usr/bin/env python3
"""Try Ramosus on the next Chromium before it ships (nightly early warning).

Takes Chromium Beta (or --version), and in a throw-away tree of its own:

  fetch    download Google's source tarball (-lite) and check its sha256
  patch    apply, one by one, in mac/build.sh's order: ungoogled-chromium's
           patches and the wrapper's (from the pinned vendor root; they target
           the current engine, so some may not apply), domain substitution,
           then every Ramosus patch. A patch that does not apply is recorded
           with its failing files and skipped; later ones are still tried.
  strings  run linux/tools/product_strings.py and list messages Chromium
           removed or renamed
  build    (--build) Chromium's own toolchain, gn gen with mac/build.sh's
           arguments, ninja `chrome`. A failure is recorded with the first
           compiler errors.

The report goes to <trials>/<version>/report.md and .json, and is copied to
<trials>/latest.md. Nothing in the vendor root or this checkout is changed.
Older trial trees beyond --keep are moved to the Trash.

  next_engine_trial.py [--channel beta] [--version V] [--build]
      [--trials /Volumes/Development/ramosus-verify/next] [--vendor-root R]
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(REPO / "linux/tools"))
import patch_set  # noqa: E402

DASH = "https://chromiumdash.appspot.com/fetch_releases?channel={}&platform=Mac&num=1"
TARBALLS = "https://commondatastorage.googleapis.com/chromium-browser-official/"
DEFAULT_TRIALS = Path("/Volumes/Development/ramosus-verify/next")


# --- what to try ------------------------------------------------------------

def channel_version(channel, fetch_json=None):
    fetch_json = fetch_json or (lambda url: json.load(urllib.request.urlopen(url, timeout=60)))
    rows = fetch_json(DASH.format(channel.capitalize()))
    return rows[0]["version"]


def sha256_from_hashes(text, filename):
    for line in text.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[0] == "sha256" and parts[2] == filename:
            return parts[1]
    raise ValueError("no sha256 for %s" % filename)


def series_patches(series_file, base):
    """Patch paths listed in a quilt series file (comments and blanks skipped)."""
    out = []
    for line in Path(series_file).read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            out.append(Path(base) / line)
    return out


def wrapper_patches(vendor_root, repo=REPO):
    """mac/patches/series.in resolved as mac/fetch.sh does."""
    out = []
    for line in (repo / "mac/patches/series.in").read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("@WRAPPER@"):
            out.append(Path(line.replace("@WRAPPER@", str(Path(vendor_root) / "patches"))))
        else:
            out.append(repo / "mac/patches" / line)
    return out


def plan(vendor_root, repo=REPO):
    """[(group, patch path)] in the order mac/fetch.sh + mac/build.sh apply them."""
    core = Path(vendor_root) / "ungoogled-chromium/patches"
    steps = [("ungoogled", p) for p in series_patches(core / "series", core)]
    steps += [("wrapper", p) for p in wrapper_patches(vendor_root, repo)]
    steps += [("domain-substitution", None)]
    steps += [("ramosus", p) for p in patch_set.linux_patches(repo) + patch_set.after_linux_patches(repo)]
    return steps


# --- running ----------------------------------------------------------------

def run(cmd, **kw):
    return subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)


def apply_patch(src, patch):
    """Applies if it applies cleanly; otherwise leaves the tree as it was."""
    with open(patch, "rb") as f:
        dry = subprocess.run(["patch", "-d", str(src), "-p1", "-N", "-f", "--dry-run"],
                             stdin=f, capture_output=True, text=True)
    if dry.returncode:
        hunks = sum(int(m.group(1)) for m in FAILED.finditer(dry.stdout))
        return {"ok": False, "failed_hunks": hunks, "files": _failed_files(dry.stdout)}
    with open(patch, "rb") as f:
        done = subprocess.run(["patch", "-d", str(src), "-p1", "-N", "-f", "-s",
                               "--no-backup-if-mismatch"], stdin=f, capture_output=True, text=True)
    return {"ok": done.returncode == 0}


FAILED = re.compile(r"^(\d+) out of \d+ hunks? (?:FAILED|failed|ignored)(?: while patching (\S+))?", re.M)


def _failed_files(out):
    """Files with failed or skipped hunks, from `patch --dry-run` output
    (macOS: "1 out of 2 hunks failed while patching f"; GNU names the file
    on the preceding "checking file" line)."""
    current, bad = None, []
    for line in out.splitlines():
        m = re.match(r"(?:checking|patching) file (\S+)", line)
        if m:
            current = m.group(1)
            continue
        f = FAILED.match(line)
        if f:
            name = f.group(2) or current or "?"
            if name not in bad:
                bad.append(name)
    return bad


def first_errors(log, limit=15):
    lines = [l for l in log.splitlines() if re.search(r"\berror:|^FAILED:", l)]
    return lines[:limit]


def fetch(version, tree, log):
    name = "chromium-%s-lite.tar.xz" % version
    cache = tree / name  # pruned with the tree
    if (tree / "src/chrome/VERSION").exists():
        log("fetch: tree already there")
        return
    hashes = urllib.request.urlopen(TARBALLS + name + ".hashes", timeout=60).read().decode()
    want = sha256_from_hashes(hashes, name)
    if not cache.exists() or _sha256(cache) != want:
        log("fetch: downloading %s" % name)
        r = run(["curl", "-sSfL", "-o", cache, TARBALLS + name])
        if r.returncode:
            raise RuntimeError("download failed: " + r.stderr)
    got = _sha256(cache)
    if got != want:
        raise RuntimeError("sha256 mismatch for %s" % name)
    log("fetch: extracting")
    (tree / "src").mkdir(parents=True, exist_ok=True)
    r = run(["tar", "-xf", cache, "-C", tree / "src", "--strip-components=1"])
    if r.returncode:
        raise RuntimeError("extract failed: " + r.stderr[-2000:])


def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def patch_stage(src, vendor_root, log):
    main = Path(vendor_root) / "ungoogled-chromium"
    results = []
    for group, p in plan(vendor_root):
        if p is None:
            r = run([sys.executable, main / "utils/domain_substitution.py", "apply",
                     "-r", main / "domain_regex.list", "-f", main / "domain_substitution.list", src])
            results.append({"group": group, "patch": "domain_substitution", "ok": r.returncode == 0})
            continue
        res = apply_patch(src, p)
        res.update(group=group, patch=p.name)
        results.append(res)
        if not res["ok"]:
            log("patch: %s %s does not apply (%s)" % (group, p.name, ", ".join(res.get("files", []))))
    (src / "chrome/browser/ui/views/ramosus").unlink(missing_ok=True)
    os.symlink(REPO / "linux/ramosus", src / "chrome/browser/ui/views/ramosus")
    return results


def strings_stage(src):
    r = run([sys.executable, REPO / "mac/tools/rebrand.py", src])
    missing = [l.strip()[len("not found: "):] for l in r.stdout.splitlines()
               if l.strip().startswith("not found: ")]
    return {"ok": r.returncode == 0, "missing": missing, "output": r.stdout[-3000:]}


def dev_gn_args(vendor_root):
    """mac/build.sh's arguments: ungoogled flags minus official-build ones, plus its overrides."""
    build_sh = (REPO / "mac/build.sh").read_text()
    drop = re.search(r"grep -v -E '\^\(([^)]*)\)='", build_sh).group(1).split("|")
    # The development kind's heredoc (build.sh also has the release kind's).
    start = build_sh.index("# --- Ramosus development overrides ---")
    overrides = build_sh[start:].split("\nGN\n", 1)[0]
    base = ""
    for f in (Path(vendor_root) / "ungoogled-chromium/flags.gn", Path(vendor_root) / "flags.macos.gn"):
        base += f.read_text()
    kept = [l for l in base.splitlines() if l.split("=", 1)[0].strip() not in drop]
    return "\n".join(kept) + "\n" + overrides + "\n"


def host_tools(src, vendor_root):
    """What mac/fetch.sh adds after Chromium's toolchain; returns an error or None."""
    fetch_sh = (REPO / "mac/fetch.sh").read_text()
    bin_dir = src / "third_party/llvm-build/Release+Asserts/bin"
    for name, target in (("llvm-otool", "/usr/bin/otool"), ("llvm-nm", "/usr/bin/nm"),
                         ("clang-format", shutil.which("clang-format"))):
        if target and not (bin_dir / name).exists():
            os.symlink(target, bin_dir / name)
    nv = re.search(r"^_nv=(\S+)", fetch_sh, re.M).group(1)
    node_tar = Path(vendor_root) / "build/download_cache" / ("node-v%s-darwin-arm64.tar.xz" % nv)
    want_node = 'NODE_VERSION="v%s"' % nv
    if want_node not in (src / "third_party/node/update_node_binaries").read_text():
        return "Chromium wants a different Node than %s (mac/fetch.sh pins it)" % nv
    nd = src / "third_party/node/mac_arm64/node-darwin-arm64"
    nd.mkdir(parents=True, exist_ok=True)
    r = run(["tar", "-xf", node_tar, "-C", nd, "--strip-components=1"])
    if r.returncode:
        return "node: " + r.stderr[-500:]
    r = run([sys.executable, REPO / "mac/tools/patch_typescript_lib.py", src])
    if r.returncode:
        return "patch_typescript_lib: " + (r.stdout + r.stderr)[-500:]
    go = run(["brew", "--prefix", "go"]).stdout.strip()
    gd = src / "third_party/dawn/tools/golang/mac-arm64"
    gd.mkdir(parents=True, exist_ok=True)
    if go and not (gd / "bin").exists():
        os.symlink(Path(go) / "libexec/bin", gd / "bin")
    return None


def build_stage(src, vendor_root, jobs, log):
    out = src / "out/Default"
    steps = [
        ("toolchain", [sys.executable, "tools/clang/scripts/update.py"]),
        ("rust", [sys.executable, "tools/rust/update_rust.py"]),
    ]
    for name, cmd in steps:
        r = run(cmd, cwd=src)
        if r.returncode:
            return {"ok": False, "step": name, "errors": (r.stdout + r.stderr).splitlines()[-15:]}
    err = host_tools(src, vendor_root)
    if err:
        return {"ok": False, "step": "host tools", "errors": [err]}
    out.mkdir(parents=True, exist_ok=True)
    (out / "args.gn").write_text(dev_gn_args(vendor_root))
    if not (out / "gn").exists():
        r = run([sys.executable, "tools/gn/bootstrap/bootstrap.py", "-o", "out/Default/gn",
                 "--skip-generate-buildfiles"], cwd=src, env=dict(os.environ, CXX="clang++"))
        if r.returncode:
            return {"ok": False, "step": "gn bootstrap", "errors": (r.stdout + r.stderr).splitlines()[-15:]}
    r = run(["./out/Default/gn", "gen", "out/Default"], cwd=src)
    if r.returncode:
        return {"ok": False, "step": "gn gen", "errors": (r.stdout + r.stderr).splitlines()[-25:]}
    log("build: ninja chrome")
    r = run(["nice", "-n", "15", "ninja", "-C", "out/Default", "-k", "50",
             "-j", str(jobs), "-l", str(jobs), "chrome"], cwd=src)
    (src.parent / "ninja.log").write_text(r.stdout + r.stderr)
    return {"ok": r.returncode == 0, "step": "ninja chrome",
            "errors": first_errors(r.stdout + r.stderr)}


# --- report -----------------------------------------------------------------

def summarize(report):
    lines = ["# Next-engine trial: Chromium %s (%s)" % (report["version"], report["channel"]),
             "", "Started %s, finished %s." % (report["started"], report.get("finished", "-")), ""]
    if report.get("error"):
        lines += ["**Stopped:** " + report["error"], ""]
    patches = report.get("patches", [])
    for group in ("ungoogled", "wrapper", "domain-substitution", "ramosus"):
        rows = [p for p in patches if p["group"] == group]
        if not rows:
            continue
        bad = [p for p in rows if not p["ok"]]
        lines.append("- **%s**: %d of %d apply" % (group, len(rows) - len(bad), len(rows)))
        for p in bad:
            lines.append("  - `%s` fails in %s" % (p["patch"], ", ".join(p.get("files") or ["?"])))
    s = report.get("strings")
    if s:
        lines.append("- **product strings**: %d listed messages not found" % len(s["missing"]))
        lines += ["  - " + m for m in s["missing"][:40]]
    b = report.get("build")
    if b:
        lines.append("- **build** (%s): %s" % (b.get("step"), "OK" if b["ok"] else "FAILED"))
        lines += ["  - `%s`" % e for e in b.get("errors", [])]
    elif report.get("build_skipped"):
        lines.append("- **build**: not run (%s)" % report["build_skipped"])
    lines += ["", "Ungoogled and wrapper patches target the current engine; their failures"
              " are expected until ungoogled-chromium updates. Ramosus failures are ours."]
    return "\n".join(lines) + "\n"


def prune(trials, keep, current, log):
    trees = sorted((d for d in trials.iterdir() if d.is_dir() and d != current),
                   key=lambda d: d.stat().st_mtime)
    for d in trees[:max(0, len(trees) - (keep - 1))]:
        log("prune: moving %s to the Trash" % d)
        run(["trash", d])


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--channel", default="beta", choices=["beta", "dev", "stable"])
    ap.add_argument("--version")
    ap.add_argument("--build", action="store_true")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--keep", type=int, default=2, help="trial trees to keep (incl. this one)")
    ap.add_argument("--trials", type=Path, default=DEFAULT_TRIALS)
    ap.add_argument("--vendor-root", type=Path,
                    default=Path(os.environ.get("RAMOSUS_VENDOR_ROOT",
                                                REPO / "ungoogled-chromium-mac")))
    args = ap.parse_args(argv)
    version = args.version or channel_version(args.channel)
    tree = args.trials / version
    tree.mkdir(parents=True, exist_ok=True)
    report = {"version": version, "channel": args.version and "pinned" or args.channel,
              "started": time.strftime("%Y-%m-%d %H:%M"),
              "vendor_root": str(args.vendor_root)}

    def log(msg):
        print(msg, flush=True)

    def save():
        (tree / "report.json").write_text(json.dumps(report, indent=1))
        md = summarize(report)
        (tree / "report.md").write_text(md)
        (args.trials / "latest.md").write_text(md)

    try:
        prune(args.trials, args.keep, tree, log)
        fetch(version, tree, log)
        src = tree / "src"
        if not (tree / "patched").exists():
            report["patches"] = patch_stage(src, args.vendor_root, log)
            report["strings"] = strings_stage(src)
            (tree / "patched").write_text(json.dumps(report["patches"]))
        else:
            report["patches"] = json.loads((tree / "patched").read_text())
            report["strings"] = strings_stage(src)
        save()
        if args.build:
            report["build"] = build_stage(src, args.vendor_root, args.jobs, log)
        else:
            report["build_skipped"] = "pass --build"
    except Exception as e:  # report what stopped it; the next night tries again
        report["error"] = "%s: %s" % (type(e).__name__, e)
    report["finished"] = time.strftime("%Y-%m-%d %H:%M")
    save()
    print(summarize(report))
    ramosus_bad = [p for p in report.get("patches", []) if p["group"] == "ramosus" and not p["ok"]]
    return 1 if report.get("error") or ramosus_bad or \
        (report.get("build") and not report["build"]["ok"]) else 0


if __name__ == "__main__":
    sys.exit(main())
