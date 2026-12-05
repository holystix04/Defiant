#!/usr/bin/env python3
"""Draw Defiant's application icon, DS9.ico (src/Launch/Res/DS9.rc).

Our own drawing, made here so that it can be read and remade: a dark blue
disc with a gold ring, open at the upper right, and a white star in the
opening. Each size is drawn on its own, antialiased by sampling every pixel
on a grid, and stored as a PNG in the .ico.

    python3 src/Launch/Res/make_icon.py src/Launch/Res/DS9.ico
"""

from __future__ import annotations

import math
import struct
import sys
import zlib

SIZES = (16, 24, 32, 48, 64, 256)
SAMPLES = 4  # a side of the grid of samples a pixel takes


def colour_at(x: float, y: float) -> tuple[float, float, float, float]:
    """The colour (r, g, b, a, 0..1) at a point of the unit square."""
    dx, dy = x - 0.5, y - 0.5
    r = math.hypot(dx, dy)
    angle = math.degrees(math.atan2(-dy, dx)) % 360  # counterclockwise from the right

    # The star: four points, in the ring's opening.
    sx, sy = x - 0.70, y - 0.30
    star = abs(sx) * abs(sy) * 900 + (abs(sx) + abs(sy)) * 9 < 1.0
    if star and r < 0.47:
        return (1.0, 1.0, 1.0, 1.0)

    # The ring, open from 20 to 70 degrees.
    if 0.29 <= r <= 0.37 and not 20 <= angle <= 70:
        shade = 0.8 + 0.2 * (1 - abs(r - 0.33) / 0.04)
        return (0.95 * shade, 0.68 * shade, 0.22 * shade, 1.0)

    # The disc, lighter toward its middle.
    if r <= 0.47:
        t = r / 0.47
        return (0.06 + 0.06 * (1 - t), 0.11 + 0.17 * (1 - t), 0.26 + 0.30 * (1 - t), 1.0)
    return (0.0, 0.0, 0.0, 0.0)


def draw(size: int) -> bytes:
    """The icon at size x size, as RGBA rows."""
    rows = bytearray()
    for py in range(size):
        rows.append(0)  # PNG filter: none
        for px in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SAMPLES):
                for sx in range(SAMPLES):
                    r, g, b, a = colour_at((px + (sx + 0.5) / SAMPLES) / size, (py + (sy + 0.5) / SAMPLES) / size)
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            n = SAMPLES * SAMPLES
            alpha = acc[3] / n
            if alpha > 0:
                rows += bytes(round(255 * min(1.0, c / acc[3])) for c in acc[:3])
            else:
                rows += b"\0\0\0"
            rows.append(round(255 * alpha))
    return bytes(rows)


def png(size: int) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(draw(size), 9)) + chunk(b"IEND", b""))


def ico(images: list[tuple[int, bytes]]) -> bytes:
    out = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for size, data in images:
        dim = 0 if size >= 256 else size
        out += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return out + b"".join(data for _, data in images)


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "wb") as f:
        f.write(ico([(size, png(size)) for size in SIZES]))


if __name__ == "__main__":
    main()
