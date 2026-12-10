#!/usr/bin/env python3
"""pause_image_test.py - NG's texels for the pause menu's image, decoded by this test's own reader.

  pause_image_test.py <mark.bin> <card.bin> <games/gta6>

tools/gen_pause_image.py checks its output with its own decoder; this test reads it again with a second one, written
from the format's description and not from the tool: BC7 mode 4 (any rotation and index mode), and the game's tiling
of the texture (games/gta6/gametab.py IMG_*: 260 x 256 texels, 4 KiB tiles of 16 x 16 blocks, a row of 5 tiles).
It checks:
  - the size is the game texture's, and every block past the image's 65 block columns is zero, as the game's are
  - every texel decodes as mode 4; where alpha is above 0 the colour is the VI's own, 255 132 176
  - the mark: the letters' texels lie in x 1..249, y 33..102 (the VI's left and top edges), they reach each edge of
    that box, the strokes reach full alpha, and nothing is drawn below them where the VI's lower part was
  - the test card: a frame of 1 texel round the whole texture at full alpha, the VI's box (x 0..250, y 33..222) at
    half alpha inside it, nothing elsewhere
"""
import runpy
import sys
import os

fails = 0


def expect(cond, what):
    global fails
    if not cond:
        fails += 1
        print("FAIL " + what)


class Bits:
    def __init__(self, b):
        self.v, self.p = int.from_bytes(b, "little"), 0

    def take(self, n):
        r = (self.v >> self.p) & ((1 << n) - 1)
        self.p += n
        return r


def mode4(b):
    """16 RGBA texels of one block, or None when the block is not mode 4"""
    s = Bits(b)
    if s.take(5) != 0b10000:  # mode 4: four zero bits, then a one
        return None
    rot, imode = s.take(2), s.take(1)
    col = [[s.take(5) for _ in range(2)] for _ in range(3)]  # R0 R1 G0 G1 B0 B1
    al = [s.take(6) for _ in range(2)]
    two = [s.take(2 - (i == 0)) for i in range(16)]    # the 2-bit indices come first, the anchor one bit shorter
    three = [s.take(3 - (i == 0)) for i in range(16)]
    w2, w3 = (0, 21, 43, 64), (0, 9, 18, 27, 37, 46, 55, 64)

    def mix(a, z, w):
        return ((64 - w) * a + w * z + 32) // 64

    c = [[(e << 3) | (e >> 2) for e in pair] for pair in col]
    a = [(e << 2) | (e >> 4) for e in al]
    out = []
    for i in range(16):  # index mode 0: colour by the 2-bit indices, alpha by the 3-bit; mode 1 the other way round
        cw, aw = (w2[two[i]], w3[three[i]]) if imode == 0 else (w3[three[i]], w2[two[i]])
        px = [mix(c[k][0], c[k][1], cw) for k in range(3)] + [mix(a[0], a[1], aw)]
        if rot:
            px[rot - 1], px[3] = px[3], px[rot - 1]
        out.append(tuple(px))
    return out


def block_offset(bx, by):
    """byte offset of block (bx, by): tiles of 16 x 16 blocks in rows of 5; inside a tile the bits, low to high, are
    y0 y1 x0 x1 y2 x2 y3 x3"""
    tx, ty, x, y = bx >> 4, by >> 4, bx & 15, by & 15
    inner = ((y & 1) | (y & 2) | (x & 1) << 2 | (x & 2) << 2 | (y & 4) << 2 | (x & 4) << 3 | (y & 8) << 3 | (x & 8) << 4)
    return ((ty * 5 + tx) * 256 + inner) * 16


def decode(d, w, h):
    img = [[None] * w for _ in range(h)]
    pad = True
    for by in range(h // 4):
        for bx in range(80):
            b = d[block_offset(bx, by):block_offset(bx, by) + 16]
            if bx * 4 >= w:
                pad = pad and not any(b)
                continue
            px = mode4(b)
            if px is None:
                return None, pad
            for i, p in enumerate(px):
                if bx * 4 + i % 4 < w:
                    img[by * 4 + i // 4][bx * 4 + i % 4] = p
    return img, pad


def main():
    mark_path, card_path, gamedir = sys.argv[1:4]
    game = runpy.run_path(os.path.join(gamedir, "gametab.py"))
    w, h, n = game["IMG_WIDTH"], game["IMG_HEIGHT"], game["IMG_TEXEL_BYTES"]
    expect((w, h, n) == (260, 256, 0x14000) and n == 5 * 4 * 4096, "the game's texture: 260 x 256, 5 x 4 tiles")
    expect(game["IMG_DESC"][2] & 0x3FFF == (w - 1) >> 2 and (game["IMG_DESC"][2] >> 14) & 0x3FFF == h - 1,
           "the descriptor's width and height are the texture's")
    out = {}
    for name, path in (("mark", mark_path), ("card", card_path)):
        d = open(path, "rb").read()
        expect(len(d) == n, f"{name}: {len(d)} bytes, the texture has {n}")
        img, pad = decode(d, w, h)
        expect(img is not None, f"{name}: every block mode 4")
        expect(pad, f"{name}: the blocks past the image are zero")
        if img is None:
            continue
        expect(all(p[:3] == (255, 132, 176) for row in img for p in row if p[3]), f"{name}: the VI's colour where drawn")
        out[name] = img
    if "mark" in out:
        img = out["mark"]
        xs = [x for y in range(h) for x in range(w) if img[y][x][3]]
        ys = [y for y in range(h) for x in range(w) if img[y][x][3]]
        expect(xs and (min(xs), max(xs), min(ys), max(ys)) == (1, 249, 33, 102),
               f"the mark in x 1..249, y 33..102 (it is in x {min(xs)}..{max(xs)}, y {min(ys)}..{max(ys)})" if xs else "the mark drawn")
        expect(max(p[3] for row in img for p in row) >= 250, "the mark's strokes reach full alpha")
        full = sum(1 for row in img for p in row if p[3] >= 250)
        expect(1500 < full < 8000, f"the mark: outline strokes ({full} texels at full alpha)")
    if "card" in out:
        img = out["card"]
        ok = True
        for y in range(h):
            for x in range(w):
                a = img[y][x][3]
                if x in (0, w - 1) or y in (0, h - 1):
                    ok = ok and a >= 250
                elif 0 <= x <= 250 and 33 <= y <= 222:
                    ok = ok and abs(a - 128) <= 20
                else:
                    ok = ok and a <= 20
        expect(ok, "the test card: the frame, the VI's box at half alpha, nothing else")
    print(("FAILED" if fails else "ok") + " pause_image_test (FGNG and the test card, BC7 mode 4 in the game's tiling)")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
