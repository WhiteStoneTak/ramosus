#!/usr/bin/env python3
"""Ship one Ramosus update: build, sign, test, notarize, appcast, upload, check.

  python3 mac/release/ship_release.py --check         # preflight only, changes nothing
  python3 mac/release/ship_release.py                 # the whole release
  python3 mac/release/ship_release.py --from upload   # resume at a stage

Before running: raise `release` in mac/version.json and write
docs/ramosus/release-notes/r<release>.md.

Stages (docs/ramosus/UPDATER.md, "Each release"):
  build      mac/build.sh in the release checkout (RAMOSUS_BUILD=release: out/Release)
  package    mac/package.sh with your Developer ID (from the Keychain's list);
             the unstripped binaries go to ~/ramosus-symbols/<version>
  e2e        mac/tests/e2e/run.py on that signed app, the build that ships:
             about an hour of test windows, so keep the Mac unlocked and
             leave the keyboard and mouse alone (the terminal needs
             Accessibility permission); caffeinate -d keeps the display on
             until the tests end
  notarize   mac/release/notarize.sh --submit (notarytool keychain profile),
             then verify.sh --expect-developer-id
  publish    mac/release/publish_update.py (Sparkle EdDSA key in the Keychain)
  upload     files the appcast points at, then appcast.xml last, to R2 with
             the AWS CLI (R2's S3 API); files already served with the same
             size are skipped
  verify     every URL serves the local file's size and the live appcast is
             byte-identical to the local one

Run it yourself: it uses your Developer ID, notary profile, Sparkle key and R2
credentials, and it sends the app to Apple and the files to your bucket. No
secret is read or printed here; each tool gets its own from the Keychain or
~/.aws.

Local settings live outside the repository, in ~/.config/ramosus/release.json:
  {"vendor_root": "/Volumes/Development/ramosus-verify/root78",
   "endpoint": "https://<account id>.r2.cloudflarestorage.com",
   "bucket": "<bucket behind updates.wovol.com>",
   "aws_profile": "ramosus-r2"}
The profile's keys come from `aws configure --profile ramosus-r2` (an R2 API
token with Object Read & Write on that bucket; region "auto").
"""
import argparse
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path
from urllib.parse import urlparse

HERE = Path(__file__).resolve().parent
MAC = HERE.parent
REPO = MAC.parent
sys.path.insert(0, str(HERE))
import publish_update  # noqa: E402
import updater_setup  # noqa: E402

STAGES = ["build", "package", "e2e", "notarize", "publish", "upload", "verify"]
APP = REPO / "dist/Ramosus.app"
RELEASES = Path(os.environ.get("RAMOSUS_RELEASES", Path.home() / "ramosus-releases"))
# Releases are stripped; their unstripped binaries are kept here, per version,
# to symbolicate crash logs (never uploaded).
SYMBOLS = Path(os.environ.get("RAMOSUS_SYMBOLS", Path.home() / "ramosus-symbols"))
SETTINGS = Path(os.environ.get("RAMOSUS_RELEASE_SETTINGS",
                               Path.home() / ".config/ramosus/release.json"))
NOTARY_PROFILE = os.environ.get("RAMOSUS_NOTARY_PROFILE", "ramosus-notary")
CONTENT_TYPES = {".xml": "application/xml", ".md": "text/markdown; charset=utf-8",
                 ".html": "text/html; charset=utf-8", ".zip": "application/zip",
                 ".delta": "application/octet-stream"}


class ShipError(Exception):
    pass


# Pure helpers (unit-tested in mac/tests/test_ship_release.py).

def developer_identity(find_identity_output):
    """The one valid "Developer ID Application" identity name."""
    names = sorted(set(re.findall(r'"(Developer ID Application: [^"]+)"',
                                  find_identity_output)))
    if len(names) != 1:
        raise ShipError(f"expected one Developer ID Application identity, found "
                        f"{len(names)}; set RAMOSUS_SIGN_IDENTITY")
    return names[0]


def release_number(version_json_text):
    n = json.loads(version_json_text)["release"]
    if not isinstance(n, int) or isinstance(n, bool) or n < 1:
        raise ShipError("mac/version.json: release must be a positive integer")
    return n


def notes_for(release):
    return REPO / f"docs/ramosus/release-notes/r{release}.md"


def object_key(feed_url, name):
    """R2 key for a file next to the appcast: the feed URL's folder + name."""
    folder = urlparse(feed_url).path.rsplit("/", 1)[0].strip("/")
    return f"{folder}/{name}" if folder else name


def file_url(feed_url, name):
    return feed_url.rsplit("/", 1)[0] + "/" + name


def plan_uploads(paths, remote_sizes):
    """Paths to upload, appcast last. A file already served with the same size
    is skipped (archives and deltas never change once published); the appcast
    always goes up."""
    *files, appcast = paths
    todo = [p for p in files if remote_sizes.get(p.name) != p.stat().st_size]
    return todo + [appcast]


def newest_version(items):
    best = None
    for version, _, _ in items:
        if version and (best is None or publish_update.newer(version, best)):
            best = version
    return best


def release_of(bundle_version):
    """8103.78.2 -> 2 (Ramosus release); None for Chromium's own 8103.78."""
    parts = (bundle_version or "").split(".")
    return int(parts[2]) if len(parts) == 3 and parts[2].isdigit() else None


def symbol_plan(unstripped, app_files, uuid_of):
    """The build's unstripped copies (out/Release/<name>.unstripped) that
    belong to binaries in the packaged app: same name, same LC_UUID. The
    framework must be among them, or no browser crash could be symbolicated."""
    by_name = {}
    for f in app_files:
        by_name.setdefault(f.name, []).append(f)
    plan = []
    for copy in sorted(unstripped):
        name = copy.name[:-len(".unstripped")]
        uuids = uuid_of(copy)
        match = [f for f in by_name.get(name, []) if uuids and uuid_of(f) == uuids]
        if match:
            plan.append((copy, match[0]))
    if not any(f.name == "Ramosus Framework" for _, f in plan):
        raise ShipError("no unstripped Ramosus Framework matches the packaged app: "
                        "package the build that was just made")
    return plan


def settings_problems(settings, stages):
    problems = []
    if {"build", "package"} & set(stages) and not settings.get("vendor_root"):
        problems.append("vendor_root (the release Chromium checkout)")
    if {"upload"} & set(stages):
        if not settings.get("bucket"):
            problems.append("bucket")
        if not str(settings.get("endpoint", "")).startswith("https://"):
            problems.append("endpoint (https://<account id>.r2.cloudflarestorage.com)")
    return problems


# Side effects.

def run(cmd, env=None):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, env={**os.environ, **(env or {})})


def fetch(url, method="GET", tries=3):
    for attempt in range(tries):
        try:
            req = urllib.request.Request(url, method=method,
                                         headers={"Cache-Control": "no-cache",
                                                  # Cloudflare answers 403 to
                                                  # Python's default agent.
                                                  "User-Agent": "ramosus-release/1"})
            with urllib.request.urlopen(req, timeout=60) as r:
                return r.status, r.headers, (r.read() if method == "GET" else b"")
        except urllib.error.HTTPError as e:
            return e.code, e.headers, b""
        except urllib.error.URLError:
            if attempt == tries - 1:
                raise
            time.sleep(2)


def remote_size(url):
    status, headers, _ = fetch(url, "HEAD")
    return int(headers.get("Content-Length", -1)) if status == 200 else None


def load_settings():
    return json.loads(SETTINGS.read_text()) if SETTINGS.is_file() else {}


def aws_base(settings):
    return ["aws", "--profile", settings.get("aws_profile", "ramosus-r2"),
            "--endpoint-url", settings["endpoint"], "--region", "auto"]


def vendor_env(settings):
    # Releases are the official build (ThinLTO, PGO, stripped): mac/build.sh.
    return {"RAMOSUS_VENDOR_ROOT": settings["vendor_root"], "RAMOSUS_BUILD": "release"}


def preflight(feed_url, release, stages, settings):
    """Problems that would stop a stage, found before anything is built or sent."""
    problems = []
    missing = settings_problems(settings, stages)
    if missing:
        problems.append(f"{SETTINGS}: set {', '.join(missing)}")
    if "publish" in stages and not notes_for(release).is_file():
        problems.append(f"release notes missing: {notes_for(release).relative_to(REPO)}")
    status, _, live = fetch(feed_url)
    if status not in (200, 404):
        problems.append(f"{feed_url} answered {status}")
    if status == 200 and {"build", "package", "notarize", "publish"} & set(stages):
        local = RELEASES / "appcast.xml"
        if local.is_file() and live != local.read_bytes():
            problems.append(f"the live appcast differs from {local}: the previous "
                            "release is not fully uploaded. Finish it first: "
                            "ship_release.py --from upload")
        newest = newest_version(publish_update.appcast_items_from_bytes(live))
        live_release = release_of(newest)
        if live_release is not None and release <= live_release:
            problems.append(f"release {release} is not newer than the live {newest}: "
                            "raise release in mac/version.json")
    if "package" in stages and not os.environ.get("RAMOSUS_SIGN_IDENTITY"):
        out = subprocess.run(["security", "find-identity", "-v", "-p", "codesigning"],
                             capture_output=True, text=True).stdout
        try:
            developer_identity(out)
        except ShipError as e:
            problems.append(str(e))
    if "notarize" in stages:
        r = subprocess.run(["xcrun", "notarytool", "history", "--keychain-profile",
                            NOTARY_PROFILE], capture_output=True, text=True)
        if r.returncode != 0:
            problems.append(f"notary profile {NOTARY_PROFILE} does not work: "
                            f"{(r.stderr or r.stdout).strip()[:200]}")
    if "upload" in stages and not missing:
        r = subprocess.run(aws_base(settings) + ["s3api", "head-bucket",
                                                 "--bucket", settings["bucket"]],
                           capture_output=True, text=True)
        if r.returncode != 0:
            problems.append("R2 not reachable with profile "
                            f"{settings.get('aws_profile', 'ramosus-r2')}: "
                            f"{r.stderr.strip()[:200]}")
    return problems


def shields_snapshot(vendor_root, today=None):
    """Where today's Shields lists go (mac/tools/fetch_shields_lists.py)."""
    today = today or datetime.date.today().isoformat()
    return Path(vendor_root).resolve().parent / "shields" / today


def stage_build(settings):
    # Each release ships the day's filter lists (Shields starts with them and
    # learns the addresses it updates from from their manifest).
    if not (shields_snapshot(settings["vendor_root"]) / "shields.json").is_file():
        run([sys.executable, MAC / "tools/fetch_shields_lists.py"],
            env=vendor_env(settings))
    run(["bash", MAC / "build.sh"], env=vendor_env(settings))


def require_shields_lists(app):
    if not (app / "Contents/Resources/shields/shields.json").is_file():
        raise ShipError(f"{app} has no Shields lists "
                        "(mac/tools/fetch_shields_lists.py, then build again)")


def bundle_version(app):
    return subprocess.run(["/usr/libexec/PlistBuddy", "-c", "Print CFBundleVersion",
                           app / "Contents/Info.plist"],
                          capture_output=True, text=True).stdout.strip()


def macho_uuids(path):
    out = subprocess.run(["dwarfdump", "--uuid", str(path)],
                         capture_output=True, text=True).stdout
    return frozenset(re.findall(r"^UUID: ([0-9A-F-]{36}) ", out, re.M))


def keep_symbols(settings):
    out = Path(settings["vendor_root"]) / "build/src/out/Release"
    files = [p for p in APP.rglob("*") if p.is_file() and not p.is_symlink()]
    plan = symbol_plan(out.glob("*.unstripped"), files, macho_uuids)
    version = bundle_version(APP)
    if not version:
        raise ShipError(f"{APP} has no CFBundleVersion; symbols not kept")
    folder = SYMBOLS / version
    folder.mkdir(parents=True, exist_ok=True)
    for copy, _ in plan:
        shutil.copy2(copy, folder / copy.name)
    print(f"Symbols: {len(plan)} unstripped binaries in {folder}", flush=True)


def stage_package(settings):
    identity = os.environ.get("RAMOSUS_SIGN_IDENTITY") or developer_identity(
        subprocess.run(["security", "find-identity", "-v", "-p", "codesigning"],
                       capture_output=True, text=True).stdout)
    run(["bash", MAC / "package.sh"],
        env={**vendor_env(settings), "RAMOSUS_SIGN_IDENTITY": identity})
    require_shields_lists(APP)
    keep_symbols(settings)


def require_packaged(release):
    version = bundle_version(APP)
    if release_of(version) != release:
        raise ShipError(f"dist/Ramosus.app is {version or 'missing'}, not release "
                        f"{release}: run the build and package stages")


def stage_e2e(release):
    # Releases are the official build (ThinLTO, PGO), which nobody runs day to
    # day: this is the one end-to-end check of the app that ships.
    # caffeinate -d keeps the display awake for the run and no longer: a display
    # that sleeps (10 minutes without input) hides the windows and locks the
    # screen, and the tests' own input is not known to prevent that.
    require_packaged(release)
    print("End-to-end tests on the signed app: about an hour of test windows. "
          "Keep the Mac unlocked and leave the keyboard and mouse alone; the "
          "display stays on until the tests end.", flush=True)
    run(["caffeinate", "-d", sys.executable, MAC / "tests/e2e/run.py"],
        env={"RAMOSUS_APP": str(APP)})


def stage_notarize(release):
    require_packaged(release)
    run(["bash", HERE / "notarize.sh", APP, "--submit"],
        env={"RAMOSUS_NOTARY_PROFILE": NOTARY_PROFILE})
    run(["bash", HERE / "verify.sh", APP, "--expect-developer-id"])


def stage_publish(release):
    run([sys.executable, HERE / "publish_update.py", APP, RELEASES,
         "--notes", notes_for(release)])


def stage_upload(feed_url, settings):
    paths = publish_update.upload_files(RELEASES, RELEASES / "appcast.xml")
    sizes = {p.name: remote_size(file_url(feed_url, p.name)) for p in paths[:-1]}
    todo = plan_uploads(paths, sizes)
    for path in paths:
        if path not in todo:
            print(f"  already there: {path.name}")
    for path in todo:
        cmd = aws_base(settings) + [
            "s3", "cp", path, f"s3://{settings['bucket']}/{object_key(feed_url, path.name)}",
            "--only-show-errors"]
        if path.suffix in CONTENT_TYPES:
            cmd += ["--content-type", CONTENT_TYPES[path.suffix]]
        if path.name == "appcast.xml":
            cmd += ["--cache-control", "no-cache"]
        run(cmd)


def stage_verify(feed_url):
    paths = publish_update.upload_files(RELEASES, RELEASES / "appcast.xml")
    bad = []
    for path in paths[:-1]:
        size = remote_size(file_url(feed_url, path.name))
        ok = size == path.stat().st_size
        print(f"  {'ok ' if ok else 'BAD'} {path.name} (served {size}, local {path.stat().st_size})")
        if not ok:
            bad.append(path.name)
    _, _, live = fetch(feed_url)
    same = live == (RELEASES / "appcast.xml").read_bytes()
    print(f"  {'ok ' if same else 'BAD'} appcast.xml (live == local)")
    if not same:
        bad.append("appcast.xml")
    if bad:
        raise ShipError("not served correctly: " + ", ".join(bad))
    print(f"Live: the appcast offers "
          f"{newest_version(publish_update.appcast_items_from_bytes(live))}.")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--from", dest="start", choices=STAGES, default="build")
    ap.add_argument("--only", choices=STAGES, help="run just this stage")
    ap.add_argument("--check", action="store_true",
                    help="preflight only: nothing is built, sent or uploaded")
    a = ap.parse_args(argv)

    feed_url = updater_setup.load()["feed_url"]
    release = release_number((MAC / "version.json").read_text())
    settings = load_settings()
    stages = [a.only] if a.only else STAGES[STAGES.index(a.start):]
    print(f"Release {release}; stages: {', '.join(stages)}", flush=True)
    problems = preflight(feed_url, release, stages, settings)
    for p in problems:
        print(f"ship_release: {p}", file=sys.stderr)
    if a.check:
        print("preflight: " + ("OK" if not problems else f"{len(problems)} problem(s)"))
        return 1 if problems else 0
    if problems:
        return 1
    stage = stages[0]
    try:
        for stage in stages:
            print(f"== {stage}", flush=True)
            if stage == "build":
                stage_build(settings)
            elif stage == "package":
                stage_package(settings)
            elif stage == "e2e":
                stage_e2e(release)
            elif stage == "notarize":
                stage_notarize(release)
            elif stage == "publish":
                stage_publish(release)
            elif stage == "upload":
                stage_upload(feed_url, settings)
            elif stage == "verify":
                stage_verify(feed_url)
    except (ShipError, subprocess.CalledProcessError) as e:
        print(f"ship_release: {stage} failed: {e}", file=sys.stderr)
        print(f"Fix it, then resume: python3 mac/release/ship_release.py --from {stage}",
              file=sys.stderr)
        return 1
    if stages[-1] == "verify":
        print(f"Release {release} is live.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
