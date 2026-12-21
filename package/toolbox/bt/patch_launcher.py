#!/usr/bin/env python3
"""Accende il menu Bluetooth di ZyperOS sulle console che non lo hanno (R36S e simili).
   Uso: patch_launcher.py status|apply|revert [percorso/zyperos.elf]
   - apply: copia l'originale in zyperos.elf.btorig (una volta sola), poi scrive una copia modificata con rename (il file in uso non si tocca).
   - revert: rimette l'originale.
   Cerca i profili dei dispositivi nel file per struttura (niente offset fissi): se la versione non e' riconosciuta, non tocca nulla."""
import os, struct, sys, shutil

ELF = "/mnt/SDCARD/ZyperOS/zyperos.elf"
BT_OFF = 217        # offset del campo "bluetooth" nel profilo (struct device_profile, ZyperOS 1.1.x); verificato sul file
PSIZE = 352         # dimensione del profilo
IDS = (b"r36s", b"r36splus", b"r36h", b"r46h", b"rgb20s", b"brick", b"brickpro", b"smartpro", b"smartpros", b"g350", b"pixel2", b"rg35xxsp")
# percorsi che il launcher cerca e che sul sistema (sola lettura) non esistono: li mettiamo su /tmp/bt, preparato dalla Toolbox
PATHS = {b"/usr/bin/bluetoothctl": b"/tmp/bt/bluetoothctl", b"/usr/bin/hcitool": b"/tmp/bt/hcitool",
         b"/etc/init.d/bluetooth": b"/tmp/bt/init", b"/var/lib/bluetooth": b"/tmp/bt/bonds"}

def profiles(d):
    phoff, = struct.unpack_from("<Q", d, 0x20); phs, phn = struct.unpack_from("<HH", d, 0x36)
    loads, dyn = [], None
    for i in range(phn):
        t, fl, off, va, pa, fs, ms, al = struct.unpack_from("<IIQQQQQQ", d, phoff + i * phs)
        if t == 1: loads.append((va, off, fs))
        if t == 2: dyn = (off, fs)
    def v2o(v):
        for va, off, fs in loads:
            if va <= v < va + fs: return off + v - va
    rela = relasz = None
    for i in range(0, dyn[1], 16):
        tag, val = struct.unpack_from("<qQ", d, dyn[0] + i)
        if tag == 7: rela = val
        if tag == 8: relasz = val
    hits = []
    ro = v2o(rela)
    for i in range(0, relasz, 24):
        off, info, add = struct.unpack_from("<QQq", d, ro + i)
        if info & 0xffffffff != 1027: continue
        so = v2o(add); fo = v2o(off)
        if so is None or fo is None: continue
        e = d.index(b"\0", so)
        if d[so:e] in IDS: hits.append(fo)
    hits.sort(); out = []
    for h in hits:
        if not out or h - out[-1] >= PSIZE: out.append(h)     # un id ripetuto dentro lo stesso profilo non e' un nuovo profilo
    # controllo di forma: dopo "bluetooth" ci sono gpu_shaders/gpu_frames; se la struttura non torna, non e' questa versione
    for p in out:
        if p + BT_OFF + 3 > len(d) or d[p + BT_OFF + 1] not in (0, 1) or d[p + BT_OFF] not in (0, 1): return None
    return out

def paths_at(d):
    r = []
    for old in PATHS:
        i = d.find(b"\0" + old + b"\0")
        while i >= 0: r.append((i + 1, old)); i = d.find(b"\0" + old + b"\0", i + 1)
    return r

def status(path):
    d = open(path, "rb").read(); ps = profiles(d)
    if ps is None or not ps: return "unknown"
    on = [d[p + BT_OFF] for p in ps]
    return "patched" if all(on) and not paths_at(d) else "stock" if not any(on) or True else "stock"

HOOK_MARK = "bluetooth/boot.sh"
HOOK2 = '\t[ -f "$USERDATA_PATH/bluetooth/boot.sh" ] && timeout 10 sh "$USERDATA_PATH/bluetooth/boot.sh" remount > /dev/null 2>&1   # Toolbox: Bluetooth\n'
HOOK = '[ -f "$USERDATA_PATH/bluetooth/boot.sh" ] && timeout 10 sh "$USERDATA_PATH/bluetooth/boot.sh" > /dev/null 2>&1   # Toolbox: Bluetooth\n'
LAUNCH = "/mnt/SDCARD/ZyperOS/launch.sh"

def safety_copy(path):
    """Copia di sicurezza di launch.sh PRIMA di ogni modifica, nella SD (non vicino al file: un OTA o una pulizia non la toccano).
    La prima volta anche launch.sh.orig-first (com'era all'origine). Si tengono le ultime 5. Non si rimette mai da sola:
    serve solo a una persona che vuole tornare indietro a mano."""
    import datetime, hashlib, glob
    d = os.path.join(os.environ.get("USERDATA_PATH") or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "backup-launch")
    try:
        os.makedirs(d, exist_ok=True)
        data = open(path, "rb").read()
        first = os.path.join(d, "launch.sh.orig-first")
        if not os.path.exists(first): shutil.copy2(path, first)
        h = hashlib.sha256(data).hexdigest()[:12]
        if not glob.glob(os.path.join(d, "launch.sh.*-" + h)):
            shutil.copy2(path, os.path.join(d, "launch.sh.%s-%s" % (datetime.datetime.now().strftime("%Y%m%d-%H%M%S"), h)))
        old = sorted(glob.glob(os.path.join(d, "launch.sh.2*")))
        for f in old[:-5]: os.remove(f)
    except OSError as e:
        print("safety copy failed: %s: nothing changed" % e, file=sys.stderr); return False
    return True

def hook(cmd, path):
    """Una riga in launch.sh, subito dopo device_card (prima che parta il launcher). Tolta con revert; il backup e' launch.sh.btorig."""
    t = open(path).read()
    lines = t.splitlines(keepends=True)
    has = sum(HOOK_MARK in l for l in lines) >= 2
    if cmd == "hook-status": print("hook=" + ("yes" if has else "no")); return 0
    if cmd == "hook-apply":
        if has: print("already there"); return 0
        if any(HOOK_MARK in l and l not in (HOOK, HOOK2) for l in lines): print("launch.sh: a line with bluetooth/boot.sh is not exactly ours: nothing changed", file=sys.stderr); return 2
        if not safety_copy(path): return 2
        idx = [i for i, l in enumerate(lines) if l.rstrip("\n") == "device_card"]
        if len(idx) != 1: print("launch.sh not recognized: nothing changed", file=sys.stderr); return 2
        if not os.path.exists(path + ".btorig"): shutil.copy2(path, path + ".btorig")
        pu = [i for i, l in enumerate(lines) if l.rstrip("\n") == "\tport_unmount"]
        if len(pu) != 1: print("launch.sh not recognized: nothing changed", file=sys.stderr); return 2
        lines = [l for l in lines if l not in (HOOK, HOOK2)]   # solo righe esattamente nostre (le estranee sono gia' rifiutate sopra)
        idx = [i for i, l in enumerate(lines) if l.rstrip("\n") == "device_card"]
        pu = [i for i, l in enumerate(lines) if l.rstrip("\n") == "\tport_unmount"]
        lines.insert(pu[0] + 1, HOOK2)
        lines.insert(idx[0] + 1, HOOK)
        tmp = path + ".btnew"; open(tmp, "w").write("".join(lines)); os.chmod(tmp, os.stat(path).st_mode); os.replace(tmp, path)
        print("hook added"); return 0
    if cmd == "hook-revert":
        # chirurgico: se launch.sh no lo vuelve a tocar nadie mas; se quitan SOLO las righe esattamente nostre (HOOK, HOOK2)
        # e nient'altro; il resto del file resta byte per byte. Mai si rimette launch.sh dal backup.
        marked = [l for l in lines if HOOK_MARK in l]
        if any(l not in (HOOK, HOOK2) for l in marked): print("launch.sh: a line with bluetooth/boot.sh is not exactly ours: nothing changed", file=sys.stderr); return 2
        if not marked: print("hook not there"); return 0
        out = [l for l in lines if l not in (HOOK, HOOK2)]
        import difflib, subprocess
        ops = [o for o in difflib.SequenceMatcher(None, lines, out, autojunk=False).get_opcodes() if o[0] != "equal"]
        if any(o[0] != "delete" for o in ops) or sum(o[2] - o[1] for o in ops) != len(marked): print("the change is not only our lines: nothing changed", file=sys.stderr); return 2
        if not safety_copy(path): return 2
        tmp = path + ".btnew"; open(tmp, "w").write("".join(out))
        if subprocess.call(["sh", "-n", tmp]) != 0: os.remove(tmp); print("the new file does not pass sh -n: nothing changed", file=sys.stderr); return 2
        os.chmod(tmp, os.stat(path).st_mode); os.replace(tmp, path)
        # los backups (launch.sh.btorig y backup-launch/) se quedan: solo sirven para volver atras a mano
        print("hook removed"); return 0

def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd.startswith("hook-"): return hook(cmd, sys.argv[2] if len(sys.argv) > 2 else LAUNCH)
    path = sys.argv[2] if len(sys.argv) > 2 else ELF
    orig = path + ".btorig"
    if cmd == "status":
        d = open(path, "rb").read(); ps = profiles(d)
        if not ps: print("state=unknown"); return 0
        patched = all(d[p + BT_OFF] for p in ps) and any(b"\0" + new + b"\0" in d for new in PATHS.values())
        print("state=patched" if patched else "state=stock"); print("backup=" + ("yes" if os.path.exists(orig) else "no")); return 0
    if cmd == "apply":
        d = bytearray(open(path, "rb").read()); ps = profiles(bytes(d))
        if not ps: print("version not recognized: nothing changed", file=sys.stderr); return 2
        if not os.path.exists(orig): shutil.copy2(path, orig)
        for p in ps: d[p + BT_OFF] = 1
        for off, old in paths_at(bytes(d)):
            new = PATHS[old]; d[off:off + len(old)] = new + b"\0" * (len(old) - len(new))
        tmp = path + ".btnew"; open(tmp, "wb").write(d); os.chmod(tmp, os.stat(path).st_mode); os.replace(tmp, path); print("patched %d profiles" % len(ps)); return 0
    if cmd == "revert":
        if not os.path.exists(orig): print("no backup", file=sys.stderr); return 3
        tmp = path + ".btnew"; shutil.copy2(orig, tmp); os.replace(tmp, path); os.remove(orig); print("restored"); return 0
    return 1
sys.exit(main())
