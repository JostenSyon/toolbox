#!/usr/bin/env python3
"""ZyperOS test overlays, one change each (not released). Every file also carries the LED colour, because it is loaded
through r36s-boot.txt's zy_light= line. Usage: build.py [dir with the console's boot files, to check them]"""
import itertools, os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, "..", "..", "build", "zy-oc")
os.makedirs(out, exist_ok=True)

def frag(label, body):
    return "&%s {\n%s};\n" % (label, body)

def cpu(uv):   # 1512 MHz is a turbo step: used only with boost on, never during boot
    return frag("vdd_arm", "\tregulator-max-microvolt = <%d>;\n" % uv) + frag("cpu0_opp_table",
        "\topp-1512000000 {\n\t\topp-hz = /bits/ 64 <1512000000>;\n\t\topp-microvolt = <%d %d %d>;\n"
        "\t\tclock-latency-ns = <40000>;\n\t\tturbo-mode;\n\t};\n" % (uv, uv, uv))

RAM666 = frag("r36s_dmc_opp_table",   # still one single rate, so the DDR never switches (as ZyperOS wants)
    '\topp-528000000 {\n\t\tstatus = "disabled";\n\t};\n\topp-666000000 {\n\t\topp-hz = /bits/ 64 <666000000>;\n\t\topp-microvolt = <1050000>;\n\t};\n')

GPU600 = frag("gpu_opp_table",   # 1200 MHz (gpll) / 2, exact without kernel changes; vdd_logic stays within 1.15 V
    '\topp-600000000 {\n\t\topp-hz = /bits/ 64 <600000000>;\n\t\topp-microvolt = <1150000>;\n\t};\n')

def ram(mhz, uv):   # still one single rate
    return frag("r36s_dmc_opp_table", '\topp-528000000 {\n\t\tstatus = "disabled";\n\t};\n'
        '\topp-%d000000 {\n\t\topp-hz = /bits/ 64 <%d000000>;\n\t\topp-microvolt = <%d>;\n\t};\n' % (mhz, mhz, uv))

RAMS = {"": "", "ram666": ram(666, 1050000), "ram786": ram(786, 1100000)}
CPUS = {"": "", "cpu1375": cpu(1375000), "cpu1400": cpu(1400000)}
GPUS = {"": "", "gpu600": GPU600}
for color in ("green", "blue", ""):   # "" = no zy_light= line on the card
    for r, c, g in itertools.product(RAMS, CPUS, GPUS):
        if not (r or c or g):
            continue
        name = "-".join(x for x in (color or "oc", r, c, g) if x)
        light = '&red_green_led {\n\tled-low-color = "%s";\n};\n' % color if color else ""
        src = "/dts-v1/;\n/plugin/;\n\n" + light + RAMS[r] + CPUS[c] + GPUS[g]
        stem = os.path.join(out, "light-" + name)
        open(stem + ".dtso", "w").write(src)
        subprocess.run(["dtc", "-q", "-@", "-I", "dts", "-O", "dtb", "-o", stem + ".dtbo", stem + ".dtso"], check=True)
print("built in", os.path.normpath(out))
