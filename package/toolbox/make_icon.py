#!/usr/bin/env python3
"""Disegna l'icona dello store (una borsa con una console) in pixel art, in tre varianti: kraft (borsa di cartone,
accent solo sull'invader), accent (borsa bianca, console nel colore accent), bag (borsa nel colore accent, console
bianca). Su ZyperOS l'accent e' quello scelto dall'utente.
Uso: make_icon.py FILE.png [accent] [kraft|accent|bag]      accent = nome ZyperOS (lime, green, teal, blue, purple, pink, red, orange,
                                         yellow, silver), "#rrggbb", oppure "auto" (legge zyperos.db)"""
import os, struct, sys, zlib

ACCENTS = {"lime": (190, 242, 60), "green": (94, 224, 138), "teal": (63, 212, 192), "blue": (116, 176, 255),
           "purple": (181, 155, 255), "pink": (255, 148, 200), "red": (255, 122, 112), "orange": (255, 160, 77),
           "yellow": (255, 216, 77), "silver": (211, 213, 207)}


def zyperos_accent():
    """L'accent scelto in ZyperOS (MENU > Display > Theme): chiave look.accent del database delle impostazioni."""
    try:
        import sqlite3
        db = os.path.join(os.environ.get("USERDATA_PATH", ""), "zyperos.db")
        con = sqlite3.connect("file:%s?mode=ro" % db, uri=True, timeout=1)
        row = con.execute("SELECT value FROM settings WHERE key='look.accent'").fetchone()
        con.close()
        return (row[0] if row else "lime")
    except Exception:
        return "lime"


def parse(a):
    if a == "auto":
        a = zyperos_accent()
    a = (a or "lime").strip().lower()
    if a in ACCENTS:
        return ACCENTS[a]
    if a.startswith("#") and len(a) == 7:
        try:
            return tuple(int(a[i:i + 2], 16) for i in (1, 3, 5))
        except ValueError:
            pass
    return ACCENTS["lime"]


def render(accent, mode="kraft"):
    W = H = 64
    C = [[None] * W for _ in range(H)]
    px = lambda x, y, c: C.__getitem__(y).__setitem__(x, c) if 0 <= x < W and 0 <= y < H else None

    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                px(x, y, c)

    def outline(m, col):
        for y in range(H):
            for x in range(W):
                if (x, y) not in m and any((x + dx, y + dy) in m for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                    px(x, y, col)

    mask = lambda: {(x, y) for y in range(H) for x in range(W) if C[y][x] is not None}
    acc = tuple(accent) + (255,)
    mix = lambda c, t, a: tuple(int(c[i] * (1 - a) + t[i] * a) for i in range(3)) + (255,)
    if mode == "kraft":   # borsa di cartone, console color crema, accent solo sull'invader
        INK = (62, 46, 34, 255)
        K, KD, KL, KM = (214, 178, 128, 255), (160, 120, 76, 255), (238, 212, 168, 255), (190, 152, 104, 255)
        BODY, BODYD, SCR, INV, DET, DETD = KL, KM, (74, 56, 42, 255), acc, INK, KD
    elif mode == "bag":   # borsa nel colore accent, console bianco carta
        INK = (50, 52, 62, 255)
        K, KD, KL, KM = acc, mix(acc[:3], (0, 0, 0), 0.32), mix(acc[:3], (255, 255, 255), 0.4), mix(acc[:3], (0, 0, 0), 0.14)
        BODY, BODYD, SCR, INV = (252, 251, 247, 255), (214, 212, 202, 255), (36, 40, 50, 255), acc
        DET, DETD = (96, 98, 110, 255), (176, 174, 164, 255)
    else:                 # borsa bianco carta, console nel colore accent
        INK = (50, 52, 62, 255)
        K, KD, KL, KM = (238, 236, 228, 255), (176, 174, 164, 255), (252, 251, 247, 255), (214, 212, 202, 255)
        BODY, BODYD = acc, mix(acc[:3], (0, 0, 0), 0.28)
        SCR, INV, DET, DETD = (36, 40, 50, 255), (246, 246, 240, 255), mix(acc[:3], (0, 0, 0), 0.5), mix(acc[:3], (0, 0, 0), 0.28)
    # manico
    rect(20, 4, 43, 24, KD)
    rect(24, 8, 39, 24, None)
    px(20, 4, None); px(43, 4, None)
    rect(22, 6, 41, 6, KD)
    rect(21, 5, 21, 12, KM)
    # corpo della borsa
    for y in range(19, 61):
        inset = (y - 19) // 14
        rect(8 + inset, y, 55 - inset, y, K)
    rect(8, 19, 55, 23, KM)
    rect(8, 23, 55, 23, KD)
    for y in range(25, 59):
        inset = (y - 19) // 14
        px(10 + inset, y, KL); px(11 + inset, y, KL)
        px(53 - inset, y, KD); px(52 - inset, y, KD)
    rect(14, 59, 49, 60, KD)
    px(10, 60, None); px(53, 60, None)
    outline(mask(), INK)
    # console "stampata" sul cartone: stessi toni, contorno pieno con gli angoli arrotondati
    x0, y0, x1, y1 = 23, 28, 40, 53
    rect(x0 - 1, y0 - 1, x1 + 1, y1 + 1, INK)
    for (x, y) in ((x0 - 1, y0 - 1), (x1 + 1, y0 - 1), (x0 - 1, y1 + 1), (x1 + 1, y1 + 1)):
        px(x, y, K)  # angolo fuori dal contorno: torna cartone
    rect(x0, y0, x1, y1, BODY)
    for (x, y) in ((x0, y0), (x1, y0), (x0, y1), (x1, y1)):
        px(x, y, INK)
    rect(x1, y0 + 2, x1, y1 - 2, BODYD); rect(x0 + 2, y1, x1 - 2, y1, BODYD)   # ombra destra e in basso
    rect(25, 30, 38, 41, INK); rect(26, 31, 37, 40, SCR)   # schermo
    for j, row in enumerate([".#.#.", "#####", "#.#.#"]):
        for i, ch in enumerate(row):
            if ch == "#":
                px(29 + i, 34 + j, INV)
    rect(26, 46, 30, 47, DET); rect(27, 45, 29, 48, DET)                 # croce
    rect(35, 45, 36, 46, DETD); rect(33, 47, 34, 48, DETD)               # pulsanti
    rect(28, 51, 31, 51, DETD); rect(33, 51, 36, 51, DETD)               # start/select
    return C


def png(C, scale=4):
    h, w = len(C) * scale, len(C[0]) * scale
    raw = bytearray()
    for srow in C:   # una riga sorgente = una riga di byte (ogni pixel ripetuto), poi la riga si ripete scale volte
        line = b"\x00" + b"".join(bytes(c or (0, 0, 0, 0)) * scale for c in srow)
        raw += line * scale

    def ch(t, d):
        b = struct.pack(">I", len(d)) + t + d
        return b + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + ch(b"IDAT", zlib.compress(bytes(raw), 6)) + ch(b"IEND", b""))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    accent, mode = parse(sys.argv[2] if len(sys.argv) > 2 else "lime"), sys.argv[3] if len(sys.argv) > 3 else "kraft"
    # le combinazioni gia' disegnate si tengono da parte: ricambiare icona o tornare su una gia' vista e' immediato
    cdir = os.path.join(os.environ.get("USERDATA_PATH") or os.path.expanduser("~"), ".r36s-store-cache")
    cfile = os.path.join(cdir, "icon-%s-%02x%02x%02x.png" % ((mode,) + tuple(accent)[:3]))
    try:
        data = open(cfile, "rb").read()
    except OSError:
        data = png(render(accent, mode))
        try:
            os.makedirs(cdir, exist_ok=True)
            open(cfile, "wb").write(data)
        except OSError:
            pass
    tmp = sys.argv[1] + ".tmp"
    open(tmp, "wb").write(data)
    os.replace(tmp, sys.argv[1])
