"""Draws packaging/icon.png (256x256): an open eye in FrameFX's palette. No dependencies."""
import math, struct, sys, zlib

N, SS = 256, 4
BG, ACC, WHITE = (23, 25, 30), (26, 159, 255), (240, 244, 248)

def inside_rounded(x, y, r=56):
    cx = min(max(x, r), N - r); cy = min(max(y, r), N - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r

def eye(x, y):
    # Almond: intersection of two big circles; ring = almond minus a smaller almond.
    def almond(scale):
        R = 150 * scale; d = 105 * scale
        return (x - 128) ** 2 + (y - 128 + d) ** 2 <= R * R and (x - 128) ** 2 + (y - 128 - d) ** 2 <= R * R
    if (x - 128) ** 2 + (y - 128) ** 2 <= 30 ** 2:
        return WHITE if (x - 140) ** 2 + (y - 116) ** 2 > 9 ** 2 else ACC
    if (x - 128) ** 2 + (y - 128) ** 2 <= 46 ** 2 and almond(1.0):
        return ACC
    if almond(1.0) and not almond(0.86):
        return ACC
    return None

rows = []
for py in range(N):
    row = bytearray([0])
    for px in range(N):
        acc = [0.0, 0.0, 0.0, 0.0]
        for sy in range(SS):
            for sx in range(SS):
                x = px + (sx + 0.5) / SS; y = py + (sy + 0.5) / SS
                if not inside_rounded(x, y):
                    continue
                c = eye(x, y) or BG
                acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2]; acc[3] += 255
        n = SS * SS
        a = acc[3] / n
        if a > 0:
            row += bytes([int(acc[0] / (acc[3] / 255)), int(acc[1] / (acc[3] / 255)), int(acc[2] / (acc[3] / 255)), int(a)])
        else:
            row += bytes([0, 0, 0, 0])
    rows.append(bytes(row))

def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) \
    + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")
open(sys.argv[1] if len(sys.argv) > 1 else "packaging/icon.png", "wb").write(png)
