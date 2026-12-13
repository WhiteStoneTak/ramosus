#!/usr/bin/env python3
"""One-time setup of in-app updates (docs/ramosus/UPDATER.md). Owner-run.

  python3 mac/release/updater_setup.py status
  python3 mac/release/updater_setup.py key
  python3 mac/release/updater_setup.py feed https://example.com/ramosus/appcast.xml

key   Runs Sparkle's generate_keys for the account "ramosus". The private key
      is created in (or, if it already exists, read from) your login Keychain;
      macOS may ask you to allow that. Only the public key comes back, and it
      is written to mac/updates.json. Back the private key up afterwards with
        <sparkle>/bin/generate_keys --account ramosus -x <file>
      and keep that file offline. If it is lost, installed copies can never be
      updated again.
feed  Writes the appcast URL (https only) to mac/updates.json.

Builds made after both are set (mac/build.sh or mac/package.sh) have the
updater on. This script never reads or prints the private key.
"""
import base64
import json
import os
import subprocess
import sys
from pathlib import Path
from urllib.parse import urlparse

MAC = Path(__file__).resolve().parents[1]
CONFIG = MAC / "updates.json"
ACCOUNT = "ramosus"


def sparkle_bin():
    explicit = os.environ.get("RAMOSUS_SPARKLE_BIN")
    if explicit:
        return Path(explicit)
    version = json.loads((MAC / "vendor.json").read_text())["sparkle_version"]
    root = os.environ.get("RAMOSUS_VENDOR_ROOT",
                          "/Volumes/Development/ramosus-verify/root78")
    return Path(root).resolve().parent / "sparkle" / version / "x" / "bin"


def valid_public_key(key):
    """Sparkle's SUPublicEDKey: base64 of a 32-byte Ed25519 public key."""
    try:
        return len(base64.b64decode(key, validate=True)) == 32
    except (ValueError, TypeError):
        return False


def feed_problem(url):
    """Why `url` can't be the feed, or None."""
    parsed = urlparse(url)
    if parsed.scheme != "https" or not parsed.netloc:
        return "the feed must be an https:// URL"
    if not parsed.path or parsed.path.endswith("/"):
        return "the feed must name the appcast file, e.g. .../appcast.xml"
    return None


def load():
    return json.loads(CONFIG.read_text())


def save(config):
    CONFIG.write_text(json.dumps(config, indent=2, ensure_ascii=False) + "\n")


def status(config):
    feed, key = config.get("feed_url", ""), config.get("public_ed_key", "")
    print(f"feed_url:      {feed or '(not set)'}")
    print(f"public_ed_key: {key or '(not set)'}")
    if feed and key:
        print("Updater: ON for builds made from now on.")
    else:
        print("Updater: off (both are needed).")
    return 0


def key_command(config):
    tool = sparkle_bin() / "generate_keys"
    if not tool.exists():
        print(f"updater_setup: {tool} not found; run mac/fetch-sparkle.sh",
              file=sys.stderr)
        return 1
    # First run creates the key in the Keychain; later runs reuse it. Its
    # own output (instructions with the public key) goes to the terminal.
    subprocess.run([str(tool), "--account", ACCOUNT], check=True)
    public = subprocess.run([str(tool), "--account", ACCOUNT, "-p"], check=True,
                            capture_output=True, text=True).stdout.strip()
    if not valid_public_key(public):
        print(f"updater_setup: unexpected public key {public!r}", file=sys.stderr)
        return 1
    old = config.get("public_ed_key", "")
    if old and old != public:
        print("updater_setup: mac/updates.json already has a different public "
              "key. Installed copies only trust that one; not replacing it.",
              file=sys.stderr)
        return 1
    config["public_ed_key"] = public
    save(config)
    print(f"public key written to {CONFIG}")
    print(f"Now back up the private key: {tool} --account {ACCOUNT} -x <file>")
    return 0


def feed_command(config, url):
    problem = feed_problem(url)
    if problem:
        print(f"updater_setup: {problem} (got {url!r})", file=sys.stderr)
        return 1
    config["feed_url"] = url
    save(config)
    print(f"feed written to {CONFIG}")
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if not argv or argv[0] not in ("status", "key", "feed"):
        print(__doc__, file=sys.stderr)
        return 2
    config = load()
    if argv[0] == "status":
        return status(config)
    if argv[0] == "key":
        return key_command(config)
    if len(argv) != 2:
        print("usage: updater_setup.py feed <https URL of appcast.xml>", file=sys.stderr)
        return 2
    return feed_command(config, argv[1])


if __name__ == "__main__":
    sys.exit(main())
