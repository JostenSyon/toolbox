#!/usr/bin/env python3
"""Pack build/toolbox-ui and package/ into dist/toolbox-<version>.zip (dates and permissions fixed, so the zip is reproducible)."""
import hashlib, os, sys, zipfile

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
os.chdir(root)
version = open("VERSION").read().strip()
if not os.path.exists("build/toolbox-ui"):
    sys.exit("build/toolbox-ui is missing: run ./build.sh")
entries = [("Toolbox.sh", "package/Toolbox.sh", 0o755), ("toolbox/icon.png", "package/toolbox/icon.png", 0o644),
           ("toolbox/toolbox-ui", "build/toolbox-ui", 0o755), ("toolbox/zy_look.py", "package/toolbox/zy_look.py", 0o644),
           ("toolbox/make_icon.py", "package/toolbox/make_icon.py", 0o644),
           ("toolbox/make_toolbox_icon.py", "package/toolbox/make_toolbox_icon.py", 0o644)]
os.makedirs("dist", exist_ok=True)
out = f"dist/toolbox-{version}.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for arc, path, mode in entries + [("toolbox/version.txt", None, 0o644)]:
        info = zipfile.ZipInfo(arc, date_time=(2026, 1, 1, 0, 0, 0))
        info.external_attr = mode << 16
        info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, open(path, "rb").read() if path else version + "\n")
print(out, os.path.getsize(out), "bytes, sha256", hashlib.sha256(open(out, "rb").read()).hexdigest())
