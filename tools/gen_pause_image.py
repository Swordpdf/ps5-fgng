#!/usr/bin/env python3
"""gen_pause_image.py - NG's texels for the pause menu's image (pause_image = 2, loader/gametab.c), made at build time.

  gen_pause_image.py <mark.bin> <card.bin> [--preview <out.pgm>]

The game's pause menu shows its VI mark from a texture of 260 x 256 texels in BC7, laid out in 4 KiB tiles
(games/gta6/gametab.py IMG_*; work/reports/vi-replace/design-18.md 2.2). NG answers that texture with its own, in the
same format and layout, so its texels need nothing but the game's own descriptor words with another address:

  - mark.bin: NG's mark FGNG, the outline letters of tools/gen_font.py (mark_letters, inset: NG's own geometric
    capitals, nothing of the game's), on one line, 249 x 70 texels at x 1..249, y 33..102: its left and top edges where
    the VI's are (the VI's own box is x 0..250, y 33..222), as the painted pause mark puts them. One line because it is
    the mark as NG shows it everywhere else, and the box is bound by its width: FG over NG would be only 23 % taller.
    The stroke is 3.8 texels (gen_font's inset takes the G up to 3.84 at this size). Colour RGB 255 132 176, the VI's
    own texel colour, with straight alpha (the stroke's cover of the texel, 6 x 6 samples); transparent texels 0 0 0 0
  - card.bin (debug builds, pause_image_step = 2): a test card, a frame of 1 texel round the whole 260 x 256 at full
    alpha and the VI's box filled at half alpha: it shows which part of the texture the menu draws

Encoding: every 4 x 4 block in BC7 mode 4 (rotation 0, index mode 0): colour endpoints R 31/31, G 16/16, B 21/22 with
every colour index 1 decode to 255 132 176 exactly; alpha 6-bit endpoints and 3-bit indices, the pair that keeps the
block's largest error least, with alpha 0 and 255 kept exact (no faint edge round the letters). A block with no alpha
is transparent black. 65 x 64 blocks are used; the row pitch is 80 blocks (5 tiles of 16 x 16 blocks, 4 KiB each, row
by row), the 15 blocks past the image zero, as the game's. Inside a tile a block's place has the bits
y0 y1 x0 x1 y2 x2 y3 x3 (low to high) of its x and y in the tile. The output is
decoded again here and checked: size, colour, alpha error, alpha 0 and 255 exact, the padding zero.
"""
import os
import runpy
import sys

W, H = 260, 256
BW, BH = 80, 64                 # blocks a row (the pitch: 320 texels) and rows
TILE = 16                       # blocks a tile side; a tile is 16 x 16 x 16 bytes = 4 KiB
ORDER = (("y", 0), ("y", 1), ("x", 0), ("x", 1), ("y", 2), ("x", 2), ("y", 3), ("x", 3))
BYTES = BW // TILE * BH // TILE * 4096
COLOUR = (255, 132, 176)
ENDPOINTS = (31, 31, 16, 16, 21, 22)   # R0 R1 G0 G1 B0 B1, 5 bits each
ART_BOX = (1, 33, 249, 70)      # x, y, width, height of the letters
STROKE = 3.8
VI_BOX = (0, 33, 251, 190)      # the game's VI: alpha above 0 at x 0..250, y 33..222
SS = 6                          # samples a texel side
W3 = (0, 9, 18, 27, 37, 46, 55, 64)
W2 = (0, 21, 43, 64)


def font():
    return runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), "gen_font.py"))


def art_polys():
    """the letters' shapes and the same moved in by STROKE, in texels"""
    f = font()
    letters = f["mark_letters"]()
    width = max(x for p in letters for x, _ in p)
    x0, y0, w, h = ART_BOX
    u = w / width
    if abs(100 * u - h) > 1:
        sys.exit(f"gen_pause_image.py: the letters are {100 * u:.1f} texels high, ART_BOX says {h}")
    polys = [[(x0 + x * u, y0 + y * u) for x, y in p] for p in letters]
    return polys + [f["inset"](p, STROKE) for p in polys]


def cover(polys):
    """alpha 0..255 of each texel: the share of its SS x SS samples inside an odd number of shapes (even-odd)"""
    a = [[0] * W for _ in range(H)]
    edges = [(p[i], p[(i + 1) % len(p)]) for p in polys for i in range(len(p))]
    ys = [y for p in polys for _, y in p]
    for ty in range(max(0, int(min(ys)) - 1), min(H, int(max(ys)) + 2)):
        count = [0] * W
        for j in range(SS):
            py = ty + (j + 0.5) / SS
            xs = sorted(ax + (py - ay) * (bx - ax) / (by - ay) for (ax, ay), (bx, by) in edges if (ay > py) != (by > py))
            for k in range(0, len(xs) - 1, 2):  # inside between each pair of crossings
                lo, hi = xs[k], xs[k + 1]
                for tx in range(max(0, int(lo) - 1), min(W, int(hi) + 2)):
                    for i in range(SS):
                        if lo < tx + (i + 0.5) / SS < hi:
                            count[tx] += 1
        for tx in range(W):
            a[ty][tx] = round(255 * count[tx] / (SS * SS))
    return a


def card():
    a = [[0] * W for _ in range(H)]
    x0, y0, w, h = VI_BOX
    for y in range(y0, y0 + h):
        for x in range(x0, x0 + w):
            a[y][x] = 128
    for x in range(W):
        a[0][x] = a[H - 1][x] = 255
    for y in range(H):
        a[y][0] = a[y][W - 1] = 255
    return a


def lerp(e0, e1, w):
    return ((64 - w) * e0 + w * e1 + 32) >> 6


def a6(v):
    return (v << 2) | (v >> 4)


def encode(al):
    """one block, mode 4: the colour fixed, alpha from its 16 values"""
    if not any(al):
        return (0x10).to_bytes(16, "little")  # mode 4, every endpoint 0: transparent black
    best = None
    for lo6 in range(max(0, (min(al) >> 2) - 1), min(63, (min(al) >> 2) + 1) + 1):
        for hi6 in range(max(0, (max(al) >> 2) - 1), min(63, (max(al) >> 2) + 1) + 1):
            if hi6 < lo6 or (min(al) == 0 and lo6) or (max(al) == 255 and hi6 != 63):
                continue  # a texel with no cover stays transparent and a full one full: no faint edge round the art
            e0, e1 = a6(lo6), a6(hi6)
            idx = [min(range(8), key=lambda i: abs(lerp(e0, e1, W3[i]) - v)) for v in al]
            err = max(abs(lerp(e0, e1, W3[i]) - v) for i, v in zip(idx, al))
            if best is None or err < best[0]:
                best = (err, lo6, hi6, idx)
    _, lo6, hi6, idx = best
    if idx[0] >= 4:  # the anchor's top bit is not stored: the endpoints swap, the indices turn round
        lo6, hi6, idx = hi6, lo6, [7 - i for i in idx]
    bits, pos = 0, 0
    for v, n in [(1 << 4, 5), (0, 2), (0, 1)] + [(e, 5) for e in ENDPOINTS] + [(lo6, 6), (hi6, 6)] + \
                [(1, 1 if i == 0 else 2) for i in range(16)] + [(idx[i], 2 if i == 0 else 3) for i in range(16)]:
        bits |= v << pos
        pos += n
    assert pos == 128
    return bits.to_bytes(16, "little")


def decode(b):
    """one block of mode 4 (rotation 0, index mode 0) back to 16 RGBA texels; None for any other block"""
    v = int.from_bytes(b, "little")
    if v & 0x1F != 0x10 or (v >> 5) & 7:
        return None
    pos = 8

    def take(n):
        nonlocal pos
        r = (v >> pos) & ((1 << n) - 1)
        pos += n
        return r
    e = [take(5) for _ in range(6)]
    a0, a1 = a6(take(6)), a6(take(6))
    ci = [take(1 if i == 0 else 2) for i in range(16)]
    ai = [take(2 if i == 0 else 3) for i in range(16)]
    c = [((x << 3) | (x >> 2)) for x in e]
    return [(lerp(c[0], c[1], W2[ci[i]]), lerp(c[2], c[3], W2[ci[i]]), lerp(c[4], c[5], W2[ci[i]]),
             lerp(a0, a1, W3[ai[i]])) for i in range(16)]


def where(bx, by):
    """the byte offset of block (bx, by)"""
    e = 0
    for bit, (axis, k) in enumerate(ORDER):
        if ((bx if axis == "x" else by) >> k) & 1:
            e |= 1 << bit
    return (((by // TILE) * (BW // TILE) + bx // TILE) * 256 + e) * 16


def texels(a):
    out = bytearray(BYTES)
    for by in range(BH):
        for bx in range(-(-W // 4)):
            al = [a[by * 4 + i // 4][bx * 4 + i % 4] if bx * 4 + i % 4 < W else 0 for i in range(16)]
            out[where(bx, by):where(bx, by) + 16] = encode(al)
    return bytes(out)


def check(out, a, what):
    """decoded again: the size, the padding zero, the colour where alpha is above 0, alpha within 20"""
    if len(out) != BYTES:
        sys.exit(f"gen_pause_image.py: {what}: {len(out)} bytes, the texture has {BYTES}")
    worst = 0
    for by in range(BH):
        for bx in range(BW):
            b = out[where(bx, by):where(bx, by) + 16]
            if bx * 4 >= W:
                if any(b):
                    sys.exit(f"gen_pause_image.py: {what}: a padding block is not zero")
                continue
            px = decode(b)
            if px is None:
                sys.exit(f"gen_pause_image.py: {what}: block {bx}, {by} does not decode")
            for i, p in enumerate(px):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                want = a[y][x] if x < W else 0
                if p[3] and p[:3] != COLOUR or not p[3] and p[:3] not in ((0, 0, 0), COLOUR):
                    sys.exit(f"gen_pause_image.py: {what}: texel {x}, {y} decodes to {p}")
                if want in (0, 255) and p[3] != want:
                    sys.exit(f"gen_pause_image.py: {what}: texel {x}, {y} has alpha {p[3]}, not {want}")
                worst = max(worst, abs(p[3] - want))
    if worst > 20:
        sys.exit(f"gen_pause_image.py: {what}: alpha off by {worst}")
    return worst


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    a = cover(art_polys())
    xs = [x for y in range(H) for x in range(W) if a[y][x]]
    ys = [y for y in range(H) for x in range(W) if a[y][x]]
    x0, y0, w, h = ART_BOX
    if not xs or min(xs) < x0 - 1 or max(xs) > x0 + w or min(ys) < y0 - 1 or max(ys) > y0 + h:
        sys.exit("gen_pause_image.py: the letters run outside ART_BOX")
    mark = texels(a)
    e1 = check(mark, a, "mark")
    c = card()
    test = texels(c)
    e2 = check(test, c, "card")
    with open(sys.argv[1], "wb") as f:
        f.write(mark)
    with open(sys.argv[2], "wb") as f:
        f.write(test)
    if "--preview" in sys.argv:  # the mark's alpha, for a person to look at
        with open(sys.argv[sys.argv.index("--preview") + 1], "wb") as f:
            f.write(b"P5 %d %d 255\n" % (W, H) + bytes(v for row in a for v in row))
    print(f"{sys.argv[1]}: FGNG at x {min(xs)}..{max(xs)}, y {min(ys)}..{max(ys)}, {len(mark)} bytes (alpha within {e1}); "
          f"{sys.argv[2]}: the test card (alpha within {e2})")


if __name__ == "__main__":
    main()
