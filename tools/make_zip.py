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
entries.append(("toolbox/battery-service.sh", "package/toolbox/battery-service.sh", 0o755))
entries.append(("toolbox/report.sh", "package/toolbox/report.sh", 0o755))
for f in ("pulso36-registro", "pulso36-registro-sd", "boot-hook.sh"):   # copias identicas a las del fork de Pulso 36 (sistema/)
    entries.append(("toolbox/battery/" + f, "package/toolbox/battery/" + f, 0o755))
entries.append(("toolbox/battery.sh", "package/toolbox/battery.sh", 0o755))
entries.append(("toolbox/thermals.sh", "package/toolbox/thermals.sh", 0o755))
entries.append(("toolbox/wifi-roam.sh", "package/toolbox/wifi-roam.sh", 0o755))
entries.append(("toolbox/wifi-watch.sh", "package/toolbox/wifi-watch.sh", 0o755))
entries.append(("toolbox/turbo.sh", "package/toolbox/turbo.sh", 0o755))
entries.append(("toolbox/services.sh", "package/toolbox/services.sh", 0o755))
entries.append(("toolbox/startup.sh", "package/toolbox/startup.sh", 0o755))
for f in ("wpa_cli", "unit.sh", "registro.sh", "led.sh", "bt.sh", "ramoc.sh"):   # solo dArkOSen
    entries.append(("toolbox/darkos/" + f, "package/toolbox/darkos/" + f, 0o755))
entries.append(("toolbox/zyperos/oc.sh", "package/toolbox/zyperos/oc.sh", 0o755))   # solo ZyperOS: Unlock frequencies
for f in sorted(os.listdir("package/toolbox/zyperos/oc")):
    entries.append(("toolbox/zyperos/oc/" + f, "package/toolbox/zyperos/oc/" + f, 0o644))
entries.append(("toolbox/bt/bt.sh", "package/toolbox/bt/bt.sh", 0o755))
entries.append(("toolbox/bt/kernel.sha256", "package/toolbox/bt/kernel.sha256", 0o644))
entries.append(("toolbox/bt/kcheck.py", "package/toolbox/bt/kcheck.py", 0o644))
entries.append(("toolbox/bt/patch_launcher.py", "package/toolbox/bt/patch_launcher.py", 0o644))
entries.append(("toolbox/bt/boot.sh", "package/toolbox/bt/boot.sh", 0o755))
entries.append(("toolbox/bt/bt-alsa.sh", "package/toolbox/bt/bt-alsa.sh", 0o755))
# i file del driver Bluetooth (non stanno in git): se ci sono, viaggiano nello zip
for d, _, fs in sorted(os.walk("package/toolbox/bt/payload")):
    for f in sorted(fs):
        path = os.path.join(d, f)
        entries.append((path[len("package/"):], path, 0o755 if "/bin/" in path else 0o644))
os.makedirs("dist", exist_ok=True)
out = f"dist/toolbox-{version}.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for arc, path, mode in entries + [("toolbox/version.txt", None, 0o644)]:
        info = zipfile.ZipInfo(arc, date_time=(2026, 1, 1, 0, 0, 0))
        info.external_attr = mode << 16
        info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, open(path, "rb").read() if path else version + "\n")
print(out, os.path.getsize(out), "bytes, sha256", hashlib.sha256(open(out, "rb").read()).hexdigest())
