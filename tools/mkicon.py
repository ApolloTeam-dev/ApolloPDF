#!/usr/bin/env python3
"""Draw the ApolloPDF tool icon (48x48 RGBA PNG, normal and selected).

  tools/mkicon.py OUTDIR     -> OUTDIR/ApolloPDF.png, OUTDIR/ApolloPDF_on.png

A page with text lines and a red band, and a magnifying glass. Drawn with
4x4 supersampling; no image libraries needed. The .info is then made with
ApolloOS-R10-Dev tools/mkpngicon.py (see Makefile target "icon").
"""
import math, os, struct, sys, zlib

S = 48
SS = 4


def blend(dst, src):
    a = src[3] / 255.0
    return (src[0] * a + dst[0] * (1 - a), src[1] * a + dst[1] * (1 - a),
            src[2] * a + dst[2] * (1 - a), 255 * a + dst[3] * (1 - a))


def sample(x, y, sel):
    c = (0, 0, 0, 0)
    # page with a folded corner
    if 9 <= x <= 35 and 3 <= y <= 44 and not (x - 27 > y - 3 and x > 27 and y < 11):
        edge = x < 10.2 or x > 33.8 or y < 4.2 or y > 42.8 or abs((x - 27) - (y - 3)) < 1.2
        c = blend(c, (70, 70, 80, 255) if edge else (250, 250, 250, 255))
        if 27 <= x <= 35 and 3 <= y <= 11 and x - 27 <= y - 3:
            c = blend(c, (205, 205, 215, 255))
        for ly in (14, 18, 22, 26):
            if ly <= y <= ly + 1.6 and 13 <= x <= (31 if ly != 26 else 24):
                c = blend(c, (140, 140, 150, 255))
        if 32 <= y <= 39 and 10.2 <= x <= 33.8:
            c = blend(c, (200, 30, 35, 255))
    # magnifying glass
    cx, cy, r = 31.0, 30.0, 8.5
    d = math.hypot(x - cx, y - cy)
    if d < r - 1.2:
        c = blend(c, (120, 180, 255, 90))
    if r - 1.8 <= d <= r + 0.8:
        c = blend(c, (40, 80, 170, 255))
    # handle
    t = ((x - cx) + (y - cy)) / 2.0
    dist = abs((x - cx) - (y - cy)) / math.sqrt(2)
    if r + 0.5 <= t * math.sqrt(2) <= r + 12 and dist <= 2.2:
        c = blend(c, (50, 50, 55, 255))
    if sel and c[3] > 0:
        c = (min(255, c[0] * 0.75 + 40), min(255, c[1] * 0.75 + 40), min(255, c[2] * 0.75 + 70), c[3])
    return c


def render(sel):
    rows = []
    for py in range(S):
        row = bytearray([0])
        for px in range(S):
            acc = [0.0] * 4
            for sy in range(SS):
                for sx in range(SS):
                    c = sample(px + (sx + 0.5) / SS, py + (sy + 0.5) / SS, sel)
                    a = c[3]
                    acc[0] += c[0] * a
                    acc[1] += c[1] * a
                    acc[2] += c[2] * a
                    acc[3] += a
            n = SS * SS
            a = acc[3] / n
            if a > 0:
                row += bytes((int(acc[0] / acc[3]), int(acc[1] / acc[3]), int(acc[2] / acc[3]), int(a)))
            else:
                row += b"\0\0\0\0"
        rows.append(bytes(row))
    return b"".join(rows)


def png(raw):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", S, S, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "ApolloPDF.png"), "wb").write(png(render(False)))
    open(os.path.join(out, "ApolloPDF_on.png"), "wb").write(png(render(True)))
