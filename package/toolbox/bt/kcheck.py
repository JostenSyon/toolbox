#!/usr/bin/env python3
"""Toolbox: can the Bluetooth modules be loaded on the kernel that is running? Read only.
Usage: kcheck.py MODDIR [IMAGE]   prints  ver=ok|bad:<why>  and  sym=ok|missing:<names>|unreadable
1. every module's vermagic starts with `uname -r`, and carries the same flags as a module this kernel already runs (if one is found);
2. every symbol the modules need (and no other payload module defines) is a global symbol of the running kernel, from /proc/kallsyms; data symbols (init_net, jiffies...) are not listed there, so those are looked for by name (the linker may share the tail of a longer name) in the exported-symbol names of the kernel Image (IMAGE), when given."""
import os, struct, sys, glob

def elf(path):
    """(vermagic, undefined global names, defined global names) of a .ko (ELF64 little endian)"""
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        raise ValueError("not an ELF64 module")
    shoff, = struct.unpack_from("<Q", d, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 0x3A)
    sh = []
    for i in range(shnum):
        n, t, f, a, off, size, link, info, al, es = struct.unpack_from("<IIQQQQIIQQ", d, shoff + i * shentsize)
        sh.append((n, t, off, size, link, es))
    def name(idx, o):
        e = d.index(b"\0", sh[idx][2] + o)
        return d[sh[idx][2] + o:e].decode("latin1")
    vm = ""
    und, dfn = set(), set()
    for i, (n, t, off, size, link, es) in enumerate(sh):
        nm = name(shstrndx, n)
        if nm == ".modinfo":
            for kv in d[off:off + size].split(b"\0"):
                if kv.startswith(b"vermagic="):
                    vm = kv[9:].decode("latin1")
        if t == 2:   # SHT_SYMTAB
            for j in range(size // es):
                sn, info, other, shndx, val, sz = struct.unpack_from("<IBBHQQ", d, off + j * es)
                bind = info >> 4
                if sn == 0 or bind not in (1, 2):
                    continue
                s = name(link, sn)
                if shndx == 0:
                    if bind == 1:
                        und.add(s)
                else:
                    dfn.add(s)
    return vm, und, dfn

def main():
    mods = sorted(glob.glob(os.path.join(sys.argv[1], "**", "*.ko"), recursive=True))
    if not mods:
        print("ver=bad:no modules"); print("sym=unreadable"); return
    rel = os.uname().release
    vms, und, dfn = set(), set(), set()
    for m in mods:
        vm, u, d = elf(m); vms.add(vm); und |= u; dfn |= d
    if len(vms) != 1:
        print("ver=bad:the modules disagree on vermagic")
    else:
        vm = vms.pop()
        ref = ""
        for r in glob.glob("/lib/modules/%s/**/*.ko" % rel, recursive=True)[:3]:
            try:
                ref = elf(r)[0]; break
            except Exception:
                pass
        if vm.split()[0] != rel:
            print("ver=bad:modules are for kernel %s, this is %s" % (vm.split()[0], rel))
        elif ref and ref.split()[1:] != vm.split()[1:]:
            print("ver=bad:kernel flags differ (%s, this kernel: %s)" % (" ".join(vm.split()[1:]), " ".join(ref.split()[1:])))
        else:
            print("ver=ok")
    try:
        glob_syms = set()
        for ln in open("/proc/kallsyms"):
            p = ln.split()
            if len(p) == 3 and p[1].isupper():
                glob_syms.add(p[2])
        if len(glob_syms) < 1000:
            print("sym=unreadable"); return
    except Exception:
        print("sym=unreadable"); return
    miss = sorted(s for s in und - dfn if s not in glob_syms)
    if miss and len(sys.argv) > 2 and os.path.isfile(sys.argv[2]):
        img = open(sys.argv[2], "rb").read()
        miss = [s for s in miss if (s.encode() + b"\0") not in img]
    print("sym=ok" if not miss else "sym=missing:" + ",".join(miss[:3]) + ("..." if len(miss) > 3 else ""))

try:
    main()
except Exception as e:
    print("ver=bad:%s" % e); print("sym=unreadable")
