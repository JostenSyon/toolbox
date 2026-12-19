#!/usr/bin/env python3
"""Icona di Toolbox: una cassetta degli attrezzi in pixel art (64x64, ingrandita x4 = 256x256).
Uso: make_toolbox_icon.py FILE.png [grey|red|accent|kraft] [accent]
  grey   = cassetta grigia, serratura nel colore accent
  red    = cassetta rossa, serratura nel colore accent
  kraft  = cartone come la borsa dello store, serratura accent
  accent = cassetta nel colore accent (grigia la serratura)
accent = nome ZyperOS (lime, green, ...), "#rrggbb" oppure "auto"."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_icon import parse, png

def render(mode="grey", accent=(190, 242, 60)):
    W = H = 64
    C = [[None] * W for _ in range(H)]
    def px(x, y, c):
        if 0 <= x < W and 0 <= y < H: C[y][x] = c
    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1): px(x, y, c)
    def P(x, y, c): rect(2 * x, 2 * y, 2 * x + 1, 2 * y + 1, c)
    def R(x0, y0, x1, y1, c): rect(2 * x0, 2 * y0, 2 * x1 + 1, 2 * y1 + 1, c)   # disegna sulla griglia 32 (pixel doppi)
    mix = lambda c, t, a: tuple(int(c[i] * (1 - a) + t[i] * a) for i in range(3)) + (255,)
    acc = tuple(accent[:3]) + (255,)
    INK = (20, 22, 32, 255)
    BG, EDGE = (20, 24, 38, 255), (52, 60, 88, 255)
    if mode == "red":      base = (214, 64, 58)
    elif mode == "accent": base = tuple(accent[:3])
    elif mode == "kraft":  base = (214, 178, 128)
    else:                  base = (150, 156, 168)
    B = base + (255,)
    BL, BD, BDD = mix(base, (255, 255, 255), 0.35), mix(base, (0, 0, 0), 0.25), mix(base, (0, 0, 0), 0.45)
    METAL, METALD = (206, 210, 218, 255), (120, 126, 140, 255)
    if mode == "kraft": INK = (62, 46, 34, 255)
    LATCH = (226, 229, 236, 255) if mode == "accent" else acc
    if mode == "kraft": METAL, METALD = (238, 212, 168, 255), (160, 120, 76, 255)
    LATCHD = mix(LATCH[:3], (0, 0, 0), 0.35)
    rect(0, 0, 63, 63, BG)
    rect(0, 0, 63, 1, EDGE); rect(0, 62, 63, 63, EDGE); rect(0, 0, 1, 63, EDGE); rect(62, 0, 63, 63, EDGE)
    WOOD, WOODD = (176, 120, 70, 255), (120, 80, 46, 255)
    # attrezzi che spuntano dalla cassetta (si disegnano prima: la cassa li copre)
    LD = mix(LATCH[:3], (0, 0, 0), 0.3)
    LH = mix(LATCH[:3], (255, 255, 255), 0.45)
    _r = rect
    rect = lambda x0, y0, x1, y1, c: _r(x0 - 3, y0, x1 - 3, y1, c)   # cacciavite spostato di 3 px a sinistra
    # cacciavite a taglio: punta piatta, gambo, ghiera e manico con le righe
    rect(16, 3, 21, 8, INK); rect(17, 4, 20, 8, METAL); rect(17, 7, 20, 8, METALD)   # punta piatta
    rect(16, 3, 16, 3, BG); rect(21, 3, 21, 3, BG)
    rect(17, 9, 20, 16, INK); rect(18, 9, 19, 16, METAL); rect(19, 9, 19, 16, METALD)    # gambo
    rect(15, 17, 22, 19, INK); rect(16, 17, 21, 18, METAL); rect(16, 18, 21, 18, METALD)   # ghiera
    rect(15, 20, 22, 29, INK); rect(16, 20, 21, 29, LATCH)                                  # manico sottile
    for x in (17, 19): rect(x, 20, x, 29, LD)                                                # righe verticali
    rect(21, 20, 21, 29, LD)
    rect(15, 20, 15, 20, BG); rect(22, 20, 22, 20, BG)
    rect = _r
    R(14, 4, 17, 15, INK); R(15, 6, 16, 15, METAL); R(14, 4, 14, 6, METAL); R(17, 4, 17, 6, METAL)  # chiave
    P(15, 4, INK); P(16, 4, INK); P(15, 5, BG); P(16, 5, BG)
    R(15, 6, 15, 15, METALD) if False else None
    # martello: testa 17 px (x 40..56) e manico 5 px (x 46..50), centro comune x 48
    rect(46, 6, 50, 31, INK); rect(46, 12, 50, 31, WOOD); rect(50, 12, 50, 31, WOODD)
    rect(40, 4, 56, 15, INK); rect(42, 6, 54, 13, METAL); rect(42, 12, 54, 13, METALD)
    # cassa
    R(2, 14, 29, 29, INK)
    R(3, 15, 28, 28, B)
    R(3, 15, 28, 16, BD)                       # bordo aperto
    R(3, 15, 28, 15, BDD)
    R(3, 17, 28, 17, BL)
    R(3, 21, 28, 21, BD)                       # nervatura
    R(28, 18, 28, 28, BD); R(3, 28, 28, 28, BD)
    # angolari e maniglia frontale
    for x in (3, 26):
        R(x, 24, x + 2, 27, METAL); P(x + 1, 25, INK)
    R(11, 23, 20, 24, INK); R(12, 23, 19, 23, METAL)
    # serratura (accent)
    R(14, 18, 17, 20, INK); R(15, 19, 16, 19, LATCH)
    return C

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    mode = sys.argv[2] if len(sys.argv) > 2 else "grey"
    accent = parse(sys.argv[3] if len(sys.argv) > 3 else "lime")
    open(sys.argv[1], "wb").write(png(render(mode, accent), 4))
