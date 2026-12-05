"""Generates package/Assets/*.png and FengoConvert.ico (stdlib only).

Draws a rounded gradient square with two white arrows pointing opposite ways.
Run: python tools/make_icons.py
"""
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "package", "Assets")

TOP = (109, 93, 252)     # #6D5DFC
BOTTOM = (43, 179, 243)  # #2BB3F3
SS = 4                   # supersampling per axis


def in_round_rect(x, y, x0, y0, x1, y1, r):
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r and x0 <= x <= x1 and y0 <= y <= y1


def in_tri(x, y, a, b, c):
    def s(p, q, r):
        return (p[0] - r[0]) * (q[1] - r[1]) - (q[0] - r[0]) * (p[1] - r[1])
    d1, d2, d3 = s((x, y), a, b), s((x, y), b, c), s((x, y), c, a)
    neg = d1 < 0 or d2 < 0 or d3 < 0
    pos = d1 > 0 or d2 > 0 or d3 > 0
    return not (neg and pos)


def in_arrows(x, y):
    t = 0.05
    if 0.22 <= x <= 0.60 and abs(y - 0.37) <= t:
        return True
    if in_tri(x, y, (0.56, 0.24), (0.80, 0.37), (0.56, 0.50)):
        return True
    if 0.40 <= x <= 0.78 and abs(y - 0.63) <= t:
        return True
    return in_tri(x, y, (0.44, 0.50), (0.20, 0.63), (0.44, 0.76))


def render(size):
    px = bytearray(size * size * 4)
    inset, radius = 0.06, 0.2
    for py in range(size):
        for pxi in range(size):
            cov_bg = cov_fg = 0
            for sy in range(SS):
                for sx in range(SS):
                    x = (pxi + (sx + 0.5) / SS) / size
                    y = (py + (sy + 0.5) / SS) / size
                    if in_round_rect(x, y, inset, inset, 1 - inset, 1 - inset, radius):
                        cov_bg += 1
                        if in_arrows(x, y):
                            cov_fg += 1
            n = SS * SS
            if cov_bg == 0:
                continue
            t = py / max(size - 1, 1)
            bg = [TOP[i] + (BOTTOM[i] - TOP[i]) * t for i in range(3)]
            f = cov_fg / cov_bg
            rgb = [round(bg[i] * (1 - f) + 255 * f) for i in range(3)]
            o = (py * size + pxi) * 4
            px[o:o + 4] = bytes(rgb + [round(255 * cov_bg / n)])
    return bytes(px)


def png_bytes(size, rgba):
    raw = b"".join(b"\x00" + rgba[y * size * 4:(y + 1) * size * 4] for y in range(size))

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9))
            + chunk(b"IEND", b""))


def main():
    os.makedirs(ASSETS, exist_ok=True)
    cache = {}

    def png(size):
        if size not in cache:
            cache[size] = png_bytes(size, render(size))
        return cache[size]

    for name, size in [("StoreLogo.png", 50), ("Square44x44Logo.png", 44), ("Square150x150Logo.png", 150)]:
        with open(os.path.join(ASSETS, name), "wb") as f:
            f.write(png(size))

    sizes = [16, 20, 24, 32, 40, 48, 64, 256]
    images = [png(s) for s in sizes]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    offset = 6 + 16 * len(sizes)
    entries = b""
    for s, data in zip(sizes, images):
        entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    with open(os.path.join(ASSETS, "FengoConvert.ico"), "wb") as f:
        f.write(header + entries + b"".join(images))
    print("icons written to", ASSETS)


if __name__ == "__main__":
    main()
