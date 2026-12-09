#!/usr/bin/env python3
"""gen_font.py - the text layer's font (shaders/text/text.comp, core/text.c), drawn here and made at build time.

  gen_font.py <out.bin> [--preview <out.pgm>] [--logo-preview <out.pgm>]

No font file is read: every glyph is a few pen strokes written below, on a design grid 6 units wide and 10 high
(0 = the top of a capital), drawn with a round pen and 4 x 4 samples a texel. The text layer's cells are 20 x 32
texels at 4K; one unit is 2 texels. Capitals, digits and the ASCII signs; lower case is drawn as capitals (the
look of ps5-mvfg's stats overlay, all capitals). Five more signs sit in the unused codes:
  0x7b left arrow, 0x7c bar, 0x7d dot, 0x7e right arrow, 0x7f degree.

Output: 96 glyphs (codes 32..127), each 20 x 32 texels of 2 bits (coverage 0..3), row after row, packed from the
low bits of little-endian 32-bit words: 40 words a glyph. Then the intro's logo (core/textinfo.c intro, the shader's
logo): a field of LOGO_W x LOGO_H bytes, row after row, four a word from the low byte. Each byte is the distance from
the texel's centre to the logo's edge, 128 + 8 a field texel outside, below 128 inside, held at 0 and 255: the shader
scales the field to any size and keeps the edges sharp, and draws a glow from the distance outside. For now the logo
is the word FGNG drawn with these glyphs' own strokes and a heavier pen. A real logo of one colour (its colours come
from the text layer's palette) can take its place: its outline as a mask, made into the same field here.
"""
import math
import struct
import sys

CELL_W, CELL_H = 20, 32
UNIT = 2.0
LOGO_W, LOGO_H = 160, 64   # core/text.h TEXT_LOGO_W, TEXT_LOGO_H; shaders/text/text.comp LOGO_W, LOGO_H
LOGO_WORD = "FGNG"
LOGO_UNIT = 4.0            # field texels a design unit: the letters 40 field texels high
LOGO_PEN = 3.6             # pen radius in field texels: bolder than the font's (0.8 of a unit, here 0.9)
LOGO_GAP = 2.5             # design units between two letters
LOGO_STEP = 8.0            # the field's steps a field texel
X0, Y0 = 4.0, 6.0  # where unit (0, 0) is in the cell
PEN = 1.6          # pen radius in texels
DOT = 2.1          # radius of a dot


def arc(cx, cy, rx, ry, a0, a1, step=10):
    """points on an ellipse from angle a0 to a1 in degrees: 0 = right, 90 = down (the screen's y runs down)"""
    n = max(2, int(abs(a1 - a0) / step) + 1)
    return [(cx + rx * math.cos(math.radians(a0 + (a1 - a0) * i / (n - 1))),
             cy + ry * math.sin(math.radians(a0 + (a1 - a0) * i / (n - 1)))) for i in range(n)]


def ring(cx, cy, rx, ry):
    return arc(cx, cy, rx, ry, 0, 360)


def L(*pts):
    return list(pts)


def dot(x, y):
    return ("dot", x, y)


def glyphs():
    g = {}
    g['!'] = [L((3, 0), (3, 7)), dot(3, 9.8)]
    g['"'] = [L((2, 0), (2, 3)), L((4, 0), (4, 3))]
    g['#'] = [L((2.2, 1), (1.8, 9)), L((4.2, 1), (3.8, 9)), L((0.5, 3.5), (5.5, 3.5)), L((0.5, 6.5), (5.5, 6.5))]
    s_top = arc(3, 2.7, 2.3, 2.7, 340, 160)
    s_bot = arc(3, 7.3, 2.5, 2.7, -20, 160)
    g['S'] = [s_top + s_bot]
    g['$'] = [s_top + s_bot, L((3, -1), (3, 11))]
    g['%'] = [ring(1.5, 2, 1.2, 1.5), ring(4.5, 8, 1.2, 1.5), L((5.2, 0.3), (0.8, 9.7))]
    g['&'] = [L((5.6, 10), (1.6, 4.4)) + arc(2.9, 2.2, 1.5, 1.9, 140, -40) + L((1.0, 6.2)) + arc(2.6, 7.8, 1.9, 2.2, 200, 90) + L((5.2, 6.8))]
    g["'"] = [L((3, 0), (3, 3))]
    g['('] = [L((4.2, -0.5), (2.8, 2), (2.3, 5), (2.8, 8), (4.2, 10.5))]
    g[')'] = [L((1.8, -0.5), (3.2, 2), (3.7, 5), (3.2, 8), (1.8, 10.5))]
    g['*'] = [L((3, 1.5), (3, 6.5)), L((0.9, 2.7), (5.1, 5.3)), L((5.1, 2.7), (0.9, 5.3))]
    g['+'] = [L((3, 2), (3, 8)), L((0.5, 5), (5.5, 5))]
    g[','] = [L((3.1, 9.2), (2.2, 11.6))]
    g['-'] = [L((1, 5.5), (5, 5.5))]
    g['.'] = [dot(3, 9.8)]
    g['/'] = [L((5, -0.5), (1, 10.5))]
    g['0'] = [ring(3, 5, 2.5, 5)]
    g['1'] = [L((1.3, 2), (3.4, 0), (3.4, 10)), L((1.3, 10), (5.4, 10))]
    g['2'] = [arc(3, 2.8, 2.4, 2.8, 195, 375) + L((0.6, 10), (5.5, 10))]
    g['3'] = [arc(3, 2.6, 2.3, 2.5, 210, 450), arc(3, 7.4, 2.6, 2.6, 270, 510)]
    g['4'] = [L((4.2, 10), (4.2, 0), (0.4, 7), (5.6, 7))]
    g['5'] = [L((5, 0), (1.2, 0), (0.9, 4.5)) + arc(3, 6.8, 2.5, 3.2, 230, 500)]
    g['6'] = [arc(4.6, 6.4, 4.1, 6.4, 265, 180) + arc(3, 7, 2.5, 3, 180, 540)]
    g['7'] = [L((0.5, 0), (5.5, 0), (2, 10))]
    g['8'] = [ring(3, 2.6, 2.1, 2.5), ring(3, 7.4, 2.5, 2.6)]
    g['9'] = [arc(1.4, 3.6, 4.1, 6.4, 85, 0) + arc(3, 3, 2.5, 3, 0, 360)]
    g[':'] = [dot(3, 3.2), dot(3, 9.8)]
    g[';'] = [dot(3, 3.2), L((3.1, 9.2), (2.2, 11.6))]
    g['<'] = [L((5, 1.5), (1, 5), (5, 8.5))]
    g['='] = [L((1, 3.5), (5, 3.5)), L((1, 6.5), (5, 6.5))]
    g['>'] = [L((1, 1.5), (5, 5), (1, 8.5))]
    g['?'] = [arc(3, 2.6, 2.4, 2.5, 200, 420) + L((3, 6), (3, 7.2)), dot(3, 9.8)]
    g['@'] = [ring(3.3, 5.6, 1.3, 1.9), L((4.6, 3.6), (4.6, 7.2), (5.6, 7.2)) + arc(3, 5, 2.8, 4.8, 15, -330)]
    g['A'] = [L((0.3, 10), (3, 0), (5.7, 10)), L((1.2, 6.8), (4.8, 6.8))]
    g['B'] = [L((3.2, 4.8), (0.8, 4.8), (0.8, 0), (3.2, 0)) + arc(3.2, 2.4, 2.1, 2.4, 270, 450),
              L((0.8, 4.8), (0.8, 10), (3.4, 10)) + arc(3.4, 7.4, 2.3, 2.6, 90, -90)]
    g['C'] = [arc(3.2, 5, 2.7, 5, 320, 40)]
    g['D'] = [L((2.6, 0), (0.8, 0), (0.8, 10), (2.6, 10)) + arc(2.6, 5, 2.9, 5, 90, -90)]
    g['E'] = [L((5.2, 0), (0.8, 0), (0.8, 10), (5.2, 10)), L((0.8, 4.9), (4.4, 4.9))]
    g['F'] = [L((5.2, 0), (0.8, 0), (0.8, 10)), L((0.8, 4.9), (4.4, 4.9))]
    g['G'] = [arc(3.2, 5, 2.7, 5, 320, 20) + L((5.8, 5.4), (3.4, 5.4))]
    g['H'] = [L((0.8, 0), (0.8, 10)), L((5.2, 0), (5.2, 10)), L((0.8, 4.9), (5.2, 4.9))]
    g['I'] = [L((3, 0), (3, 10)), L((1.6, 0), (4.4, 0)), L((1.6, 10), (4.4, 10))]
    g['J'] = [L((4.6, 0), (4.6, 7.3)) + arc(2.7, 7.3, 1.9, 2.7, 0, 180)]
    g['K'] = [L((0.8, 0), (0.8, 10)), L((5.3, 0), (0.8, 6)), L((2.4, 4.2), (5.4, 10))]
    g['L'] = [L((0.8, 0), (0.8, 10), (5.2, 10))]
    g['M'] = [L((0.5, 10), (0.7, 0), (3, 7), (5.3, 0), (5.5, 10))]
    g['N'] = [L((0.8, 10), (0.8, 0), (5.2, 10), (5.2, 0))]
    g['O'] = [ring(3, 5, 2.6, 5)]
    g['P'] = [L((0.8, 10), (0.8, 0), (3.2, 0)) + arc(3.2, 2.7, 2.2, 2.7, 270, 450) + L((0.8, 5.4))]
    g['Q'] = [ring(3, 5, 2.6, 5), L((3.4, 7.5), (5.6, 10.6))]
    g['R'] = [L((0.8, 10), (0.8, 0), (3.2, 0)) + arc(3.2, 2.7, 2.2, 2.7, 270, 450) + L((0.8, 5.4)), L((3, 5.4), (5.4, 10))]
    g['T'] = [L((0.3, 0), (5.7, 0)), L((3, 0), (3, 10))]
    g['U'] = [L((0.8, 0), (0.8, 7.2)) + arc(3, 7.2, 2.2, 2.8, 180, 0) + L((5.2, 0))]
    g['V'] = [L((0.3, 0), (3, 10), (5.7, 0))]
    g['W'] = [L((0.2, 0), (1.5, 10), (3, 3), (4.5, 10), (5.8, 0))]
    g['X'] = [L((0.5, 0), (5.5, 10)), L((5.5, 0), (0.5, 10))]
    g['Y'] = [L((0.4, 0), (3, 5), (5.6, 0)), L((3, 5), (3, 10))]
    g['Z'] = [L((0.7, 0), (5.3, 0), (0.7, 10), (5.3, 10))]
    g['['] = [L((4, -0.5), (2.4, -0.5), (2.4, 10.5), (4, 10.5))]
    g['\\'] = [L((1, -0.5), (5, 10.5))]
    g[']'] = [L((2, -0.5), (3.6, -0.5), (3.6, 10.5), (2, 10.5))]
    g['^'] = [L((1.2, 3), (3, 0), (4.8, 3))]
    g['_'] = [L((0, 11), (6, 11))]
    g['`'] = [L((2.4, 0), (3.6, 1.6))]
    g['\x7b'] = [L((5.5, 5), (0.5, 5)), L((2.5, 2.8), (0.5, 5), (2.5, 7.2))]
    g['\x7c'] = [L((3, -0.5), (3, 10.5))]
    g['\x7d'] = [("dot", 3, 5, 2.6)]
    g['\x7e'] = [L((0.5, 5), (5.5, 5)), L((3.5, 2.8), (5.5, 5), (3.5, 7.2))]
    g['\x7f'] = [ring(3, 1.8, 1.2, 1.3)]
    for c in range(ord('a'), ord('z') + 1):
        g[chr(c)] = g[chr(c - 32)]
    return g


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = 0.0 if dx == dy == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)


def raster(strokes):
    segs, dots = [], []
    for s in strokes:
        if isinstance(s, tuple) and s[0] == "dot":
            dots.append((X0 + s[1] * UNIT, Y0 + s[2] * UNIT, s[3] if len(s) > 3 else DOT))
            continue
        pts = [(X0 + x * UNIT, Y0 + y * UNIT) for x, y in s]
        segs += [(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]
        if len(pts) == 1:
            dots.append((pts[0][0], pts[0][1], PEN))
    cov = []
    for y in range(CELL_H):
        for x in range(CELL_W):
            hit = 0
            for sy in range(4):
                for sx in range(4):
                    px, py = x + (sx + 0.5) / 4, y + (sy + 0.5) / 4
                    if any(seg_dist(px, py, a[0], a[1], b[0], b[1]) <= PEN for a, b in segs) or \
                       any(math.hypot(px - cx, py - cy) <= r for cx, cy, r in dots):
                        hit += 1
            cov.append(min(3, int(hit * 3 / 16 + 0.5)))
    return cov


def logo_field(g):
    """the logo's distance field: LOGO_W x LOGO_H bytes, the word centred"""
    width = len(LOGO_WORD) * 6 + (len(LOGO_WORD) - 1) * LOGO_GAP
    ox, oy = (LOGO_W - width * LOGO_UNIT) / 2, (LOGO_H - 10 * LOGO_UNIT) / 2
    segs = []
    for k, ch in enumerate(LOGO_WORD):
        x0 = ox + k * (6 + LOGO_GAP) * LOGO_UNIT
        for s in g[ch]:
            pts = [(x0 + x * LOGO_UNIT, oy + y * LOGO_UNIT) for x, y in s]
            segs += [(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]
    field = bytearray(LOGO_W * LOGO_H)
    for y in range(LOGO_H):
        for x in range(LOGO_W):
            px, py = x + 0.5, y + 0.5
            d = min(seg_dist(px, py, a[0], a[1], b[0], b[1]) for a, b in segs) - LOGO_PEN
            field[y * LOGO_W + x] = max(0, min(255, int(round(128 + d * LOGO_STEP))))
    return field


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    g = glyphs()
    words, images = [], []
    for code in range(32, 128):
        cov = raster(g.get(chr(code), []))
        images.append(cov)
        bits = [0] * 40
        for i, c in enumerate(cov):
            bits[(2 * i) // 32] |= c << ((2 * i) % 32)
        words += bits
    field = logo_field(g)
    with open(sys.argv[1], "wb") as f:
        f.write(struct.pack("<%dI" % len(words), *words))
        f.write(bytes(field))
    if "--logo-preview" in sys.argv:  # the logo as the shader draws it at its field's own size: inside white
        out = sys.argv[sys.argv.index("--logo-preview") + 1]
        px = bytes(max(0, min(255, int((0.5 - (v - 128) / LOGO_STEP) * 255))) for v in field)
        with open(out, "wb") as f:
            f.write(b"P5 %d %d 255\n" % (LOGO_W, LOGO_H) + px)
    if "--preview" in sys.argv:  # all glyphs in a 16 x 6 grid, for a person to look at
        out = sys.argv[sys.argv.index("--preview") + 1]
        w, h = 16 * CELL_W, 6 * CELL_H
        px = bytearray(w * h)
        for k, cov in enumerate(images):
            ox, oy = (k % 16) * CELL_W, (k // 16) * CELL_H
            for i, c in enumerate(cov):
                px[(oy + i // CELL_W) * w + ox + i % CELL_W] = c * 85
        with open(out, "wb") as f:
            f.write(b"P5 %d %d 255\n" % (w, h) + bytes(px))


if __name__ == "__main__":
    main()
