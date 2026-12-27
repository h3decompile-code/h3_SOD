"""Draws h3_game's own file icon (src/app/res/h3_game.ico): a heraldic shield with a sword, our original drawing.

The game's icon is a game asset and is never embedded; this one is generated so anyone can regenerate it:

    python -I tools/scripts/make_icon.py [OUT.ico]

Sizes 16, 32 and 48 are stored as 32-bit DIBs (with the AND mask), 256 as PNG, as Windows' own icons are.
Standard library only.
"""
import math
import os
import struct
import sys
import zlib

SIZES = (16, 32, 48, 256)
SAMPLES = 4  # per axis: 16 samples a pixel

# Colours (R, G, B).
RIM = (214, 168, 52)       # gold
RIM_DARK = (120, 86, 20)
FIELD_TOP = (40, 70, 150)  # blue, lighter at the top
FIELD_BOTTOM = (18, 32, 84)
BLADE = (232, 236, 242)
BLADE_EDGE = (150, 158, 172)
HILT = (214, 168, 52)
GRIP = (96, 52, 24)


def shield_distance(x, y):
    """Signed-ish test: True inside the shield. x, y in [0, 1], y down."""
    # The upper part: a rectangle with slightly rounded top corners; the lower part: two arcs meeting at a point.
    if y < 0.08 or y > 0.96:
        return False
    half = 0.40
    if y < 0.55:
        dx = abs(x - 0.5)
        if dx > half:
            return False
        # Rounded top corners.
        r = 0.08
        cy = 0.08 + r
        if y < cy and dx > half - r:
            return math.hypot(dx - (half - r), y - cy) <= r
        return True
    # From y 0.55 to the point at 0.96: the width shrinks along a circular arc.
    t = (y - 0.55) / (0.96 - 0.55)
    w = half * math.sqrt(max(0.0, 1.0 - t * t))
    return abs(x - 0.5) <= w


def inside_inner(x, y, inset):
    """The field: the shield shrunk by `inset` around its centre."""
    cx, cy = 0.5, 0.5
    s = 1.0 / (1.0 - 2 * inset)
    return shield_distance(cx + (x - cx) * s, cy + (y - cy) * s)


def sword(x, y):
    """The sword's colour at (x, y) or None."""
    dx = x - 0.5
    # Pommel.
    if math.hypot(dx, y - 0.20) <= 0.045:
        return HILT
    # Grip.
    if abs(dx) <= 0.028 and 0.22 <= y <= 0.33:
        return GRIP
    # Cross guard.
    if abs(dx) <= 0.20 and 0.33 <= y <= 0.38:
        return HILT
    # Blade: tapering to a point at 0.86.
    if 0.38 <= y <= 0.86:
        w = 0.055 if y < 0.74 else 0.055 * (0.86 - y) / 0.12
        if abs(dx) <= w:
            return BLADE if dx < 0.012 else BLADE_EDGE
    return None


def colour(x, y):
    """RGBA of one sample."""
    if not shield_distance(x, y):
        return (0, 0, 0, 0)
    # The rim: a dark outline, then gold.
    if not inside_inner(x, y, 0.035):
        return RIM_DARK + (255,)
    if not inside_inner(x, y, 0.08):
        return RIM + (255,)
    s = sword(x, y)
    if s:
        return s + (255,)
    t = min(1.0, max(0.0, (y - 0.12) / 0.8))
    c = tuple(int(a + (b - a) * t) for a, b in zip(FIELD_TOP, FIELD_BOTTOM))
    return c + (255,)


def render(size):
    """Rows (top first) of RGBA tuples, supersampled."""
    rows = []
    n = SAMPLES
    for py in range(size):
        row = []
        for px in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(n):
                for sx in range(n):
                    r, g, b, a = colour((px + (sx + 0.5) / n) / size, (py + (sy + 0.5) / n) / size)
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            a = acc[3]
            if a == 0:
                row.append((0, 0, 0, 0))
            else:
                row.append((acc[0] // a, acc[1] // a, acc[2] // a, a // (n * n)))
        rows.append(row)
    return rows


def png(size, rows):
    raw = b"".join(b"\0" + bytes(v for p in row for v in p) for row in rows)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def dib(size, rows):
    header = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pixels = b"".join(bytes((b, g, r, a)) for row in reversed(rows) for (r, g, b, a) in row)
    stride = ((size + 31) // 32) * 4
    mask = bytearray()
    for row in reversed(rows):
        line = bytearray(stride)
        for x, p in enumerate(row):
            if p[3] == 0:
                line[x // 8] |= 0x80 >> (x % 8)
        mask += line
    return header + pixels + bytes(mask)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(here, "..", "..", "src", "app", "res", "h3_game.ico"))
    images = []
    for size in SIZES:
        rows = render(size)
        images.append((size, png(size, rows) if size >= 256 else dib(size, rows)))
    data = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for size, blob in images:
        data += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    data += b"".join(blob for _, blob in images)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(data)
    print(f"{out}: {len(data)} bytes, sizes {', '.join(map(str, SIZES))}")


if __name__ == "__main__":
    main()
