#!/usr/bin/env python3
"""Install Chromium's pinned TypeScript 7.0.2 (tsgo) from Homebrew's `typescript`
into <src>/third_party/typescript/mac-arm64/src and apply the two lib.dom.d.ts
typing adjustments Chromium's own TypeScript package carries (Trusted Types
setters, `hidden: boolean`). Idempotent. Must be a real copy: a symlink makes tsc
report lib files outside the source tree and ts_library.py rejects them."""
import re, shutil, subprocess, sys
from pathlib import Path

src = Path(sys.argv[1])
pin = (src / "third_party/typescript/README.chromium").read_text()
want = re.search(r"^Version: (\S+)", pin, re.M).group(1)
prefix = Path(subprocess.check_output(["brew", "--prefix", "typescript"], text=True).strip())
pkg = prefix / "libexec/lib/node_modules/@typescript/typescript-darwin-arm64"
have = subprocess.check_output([str(prefix / "bin/tsc"), "--version"], text=True).split()[-1]
if have != want:
    sys.exit(f"Homebrew typescript is {have}; Chromium pins {want}")
dest = src / "third_party/typescript/mac-arm64/src"
if dest.is_symlink() or not (dest / "lib/tsc").exists():
    if dest.exists() or dest.is_symlink():
        subprocess.check_call(["trash", str(dest)])
    shutil.copytree(pkg, dest)

lib = dest / "lib/lib.dom.d.ts"
s = lib.read_text()
for prop in ("innerHTML", "outerHTML"):
    s = re.sub(r"(\n    )%s: string;" % prop,
               r"\1get %s(): string;\1set %s(value: string | TrustedHTML);" % (prop, prop), s)
s = s.replace('    hidden: boolean | "until-found";', "    hidden: boolean;")
a = s.index("interface HTMLScriptElement extends HTMLElement {")
b = s.index("\n}\n", a)
blk = s[a:b]
blk = re.sub(r"\n    src: string;", "\n    get src(): string;\n    set src(value: string | TrustedScriptURL);", blk)
blk = re.sub(r"\n    text: string;", "\n    get text(): string;\n    set text(value: string | TrustedScript);", blk)
lib.write_text(s[:a] + blk + s[b:])
print("typescript", want, "installed with lib.dom adjustments")
