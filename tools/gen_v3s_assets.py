#!/usr/bin/env python3
"""Generate ats-mini/V3sAssets.h: the fonts and icons of the V3S LCD screens.

Needs Pillow and the Manrope variable font (SIL Open Font License 1.1):
  python3 tools/gen_v3s_assets.py path/to/manrope-latin-wght-normal.ttf

Output: 4-bit alpha glyphs (ASCII 32..126) and 4-bit alpha icon bitmaps,
drawn by ats-mini/V3sUi.cpp. Icons are stroked SVG paths on a 24x24 view box.
"""
import math
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

FONTS = [  # name, pixel size, weight
    ("F10B", 10, 700), ("F10X", 10, 800), ("F105B", 10.5, 700), ("F105X", 10.5, 800),
    ("F11B", 11, 700), ("F11X", 11, 800), ("F115B", 11.5, 700), ("F115X", 11.5, 800),
    ("F12X", 12, 800), ("F13X", 13, 800), ("F15X", 15, 800), ("F17X", 17, 800),
]

PATHS = {
    "wifi": "M3 9a13 13 0 0 1 18 0M6.5 13a8 8 0 0 1 11 0M10 16.5a3 3 0 0 1 4 0M12 20h.01",
    "clock": "M12 3a9 9 0 1 0 .01 0M12 7v5l3 2",
    "up": "M12 16V4M7 9l5-5 5 5M5 20h14",
    "rx": "M12 4v12M7 11l5 5 5-5M5 20h14",
    "step": "M3 12h18M7 8l-4 4 4 4M17 8l4 4-4 4",
    "bw": "M2 19h3l4-13h6l4 13h3",
    "vol": "M3 9h4l5-4v14l-5-4H3zM16 9a4 4 0 0 1 0 6M19 6a8 8 0 0 1 0 12",
    "agc": "M4 18a9 9 0 1 1 16 0M12 15l5-6",
    "stereo": "M8.5 6a6 6 0 1 0 .01 0M15.5 6a6 6 0 1 0 .01 0",
    "tower": "M12 11v10M12 9h.01M8 13a6 6 0 0 1 0-8M16 5a6 6 0 0 1 0 8",
    "tune": "M5 9a10 10 0 0 1 14 0M8 12.5a5.5 5.5 0 0 1 8 0M12 16v6",
    "mode": "M3 18h3c4 0 3-12 6-12s2 12 6 12h3",
    "bars": "M5 20v-6M10 20V4M15 20V9M20 20v-3",
    "menu": "M4 6h16M4 12h16M4 18h16",
    "image": "M3 5H21V19H3ZM3 16L9 11L13 14L16 12L21 16M15 8.5H16.5",
    "bolt": "M13 3 6 13h5l-1 8 7-10h-5z",
    "save": "M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6",
}

ICONS = [  # C name, path, scale, stroke width (view box units)
    ("CLOCK13", "clock", .54, 2.4), ("WIFI15", "wifi", .62, 2.4), ("SAVE12", "save", .50, 2.4),
    ("STEP11", "step", .46, 2.4), ("BW11", "bw", .46, 2.4), ("VOL11", "vol", .46, 2.4), ("AGC11", "agc", .46, 2.4),
    ("STEREO16", "stereo", .66, 2.4), ("TOWER13", "tower", .56, 2.4),
    ("TUNE14", "tune", .58, 2.4), ("MODE14", "mode", .58, 2.4), ("BARS14", "bars", .58, 2.4), ("MENU14", "menu", .58, 2.4),
    ("CLOCK12", "clock", .50, 2.4), ("WIFI14", "wifi", .58, 2.4), ("CLOCK11", "clock", .46, 2.6),
    ("RX10", "rx", .42, 2.6), ("UP10", "up", .42, 2.6), ("BOLT10", "bolt", .42, 2.4),
    ("IMAGE14", "image", .58, 2.4),
]

SS = 8  # supersampling


def arc_points(x0, y0, rx, ry, rot, large, sweep, x1, y1):
    """SVG endpoint arc as a list of points (the end point included)."""
    if (x0, y0) == (x1, y1):
        return []
    phi = math.radians(rot)
    cp, sp = math.cos(phi), math.sin(phi)
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2
    xp, yp = cp * dx + sp * dy, -sp * dx + cp * dy
    rx, ry = abs(rx), abs(ry)
    lam = xp * xp / (rx * rx) + yp * yp / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp
    den = rx * rx * yp * yp + ry * ry * xp * xp
    co = math.sqrt(max(0.0, num / den))
    if large == sweep:
        co = -co
    cxp, cyp = co * rx * yp / ry, -co * ry * xp / rx
    cx = cp * cxp - sp * cyp + (x0 + x1) / 2
    cy = sp * cxp + cp * cyp + (y0 + y1) / 2
    t0 = math.atan2((yp - cyp) / ry, (xp - cxp) / rx)
    t1 = math.atan2((-yp - cyp) / ry, (-xp - cxp) / rx)
    dt = t1 - t0
    if sweep and dt < 0:
        dt += 2 * math.pi
    elif not sweep and dt > 0:
        dt -= 2 * math.pi
    pts = []
    for i in range(1, 65):
        t = t0 + dt * i / 64
        pts.append((cx + rx * math.cos(t) * cp - ry * math.sin(t) * sp,
                    cy + rx * math.cos(t) * sp + ry * math.sin(t) * cp))
    return pts


def polylines(d):
    """SVG path data (M L H V C S A Z, both cases) as a list of polylines."""
    tok = re.findall(r"[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)", d)
    out, cur = [], []
    x = y = sx = sy = 0.0
    last_c2 = None
    i, cmd = 0, None

    def num():
        nonlocal i
        i += 1
        return float(tok[i - 1])

    while i < len(tok):
        if tok[i].isalpha():
            cmd = tok[i]
            i += 1
        rel = cmd.islower()
        c = cmd.upper()
        ox, oy = (x, y) if rel else (0.0, 0.0)
        if c == "Z":
            cur.append((sx, sy))
            x, y = sx, sy
            cmd = None
        elif c == "M":
            if len(cur) > 1:
                out.append(cur)
            x, y = ox + num(), oy + num()
            sx, sy = x, y
            cur = [(x, y)]
            cmd = "l" if rel else "L"
        elif c in "LHV":
            if c == "L":
                x, y = ox + num(), oy + num()
            elif c == "H":
                x = ox + num()
            else:
                y = oy + num()
            cur.append((x, y))
        elif c in "CS":
            if c == "C":
                c1 = (ox + num(), oy + num())
            else:
                c1 = (2 * x - last_c2[0], 2 * y - last_c2[1]) if last_c2 else (x, y)
            c2 = (ox + num(), oy + num())
            end = (ox + num(), oy + num())
            for k in range(1, 33):
                t = k / 32
                u = 1 - t
                cur.append(tuple(u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3
                                 for p0, p1, p2, p3 in zip((x, y), c1, c2, end)))
            x, y = end
            last_c2 = c2
            continue
        elif c == "A":
            rx, ry, rot, large, sweep = num(), num(), num(), int(num()), int(num())
            ex, ey = ox + num(), oy + num()
            cur.extend(arc_points(x, y, rx, ry, rot, large, sweep, ex, ey))
            x, y = ex, ey
        else:
            raise ValueError("unsupported path command " + c)
        last_c2 = None
    if len(cur) > 1:
        out.append(cur)
    return out


def icon_bitmap(path, scale, stroke):
    side = int(math.ceil(24 * scale)) + 2  # 1 px padding all round
    img = Image.new("L", (side * SS, side * SS), 0)
    draw = ImageDraw.Draw(img)
    w = stroke * scale * SS
    for line in polylines(PATHS[path]):
        pts = [((px * scale + 1) * SS, (py * scale + 1) * SS) for px, py in line]
        draw.line(pts, fill=255, width=max(1, round(w)))
        for px, py in pts:  # round joins and caps
            draw.ellipse((px - w / 2, py - w / 2, px + w / 2, py + w / 2), fill=255)
    return img.resize((side, side), Image.BOX)


def pack4(img):
    data = [(p * 15 + 127) // 255 for p in img.tobytes()]
    if len(data) & 1:
        data.append(0)
    return [(data[i] << 4) | data[i + 1] for i in range(0, len(data), 2)]


def c_bytes(name, data):
    lines = ["static const uint8_t %s[] = {" % name]
    for i in range(0, len(data), 20):
        lines.append("  " + "".join("0x%02X," % b for b in data[i:i + 20]))
    lines.append("};")
    return "\n".join(lines)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    ttf = sys.argv[1]
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = ["// Generated by tools/gen_v3s_assets.py. Do not edit.",
           "// Glyphs from Manrope, (c) The Manrope Project Authors, SIL Open Font License 1.1.",
           "#ifndef V3S_ASSETS_H", "#define V3S_ASSETS_H", "#include <stdint.h>", "",
           "struct V3sGlyph { uint16_t offset; uint8_t w, h; int8_t xoff, yoff; uint8_t adv4; };",
           "struct V3sFont { const V3sGlyph *glyphs; const uint8_t *bits; };",
           "struct V3sIcon { const uint8_t *bits; uint8_t side; };", ""]
    total = 0
    for name, size, weight in FONTS:
        font = ImageFont.truetype(ttf, size)
        font.set_variation_by_name(b"Bold" if weight == 700 else b"ExtraBold")
        bits, glyphs = [], []
        for code in range(32, 127):
            ch = chr(code)
            x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
            w, h = max(0, x1 - x0), max(0, y1 - y0)
            adv4 = round(font.getlength(ch) * 4)
            if code == 32:
                w = h = 0
            glyphs.append("{%d,%d,%d,%d,%d,%d}" % (len(bits), w, h, x0 if w else 0, y0 if h else 0, adv4))
            if w and h:
                img = Image.new("L", (w, h), 0)
                ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
                bits += pack4(img)
        out.append(c_bytes("v3sBits%s" % name, bits))
        out.append("static const V3sGlyph v3sGlyphs%s[] = {\n  %s\n};" % (name, ",\n  ".join(
            ",".join(glyphs[i:i + 6]) for i in range(0, len(glyphs), 6))))
        out.append("static const V3sFont %s = { v3sGlyphs%s, v3sBits%s };\n" % (name, name, name))
        total += len(bits) + 95 * 8
    for name, path, scale, stroke in ICONS:
        img = icon_bitmap(path, scale, stroke)
        data = pack4(img)
        out.append(c_bytes("v3sBitsI%s" % name, data))
        out.append("static const V3sIcon I_%s = { v3sBitsI%s, %d };\n" % (name, name, img.width))
        total += len(data)
    out.append("#endif")
    path = os.path.join(root, "ats-mini", "V3sAssets.h")
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")
    print(path, total, "bytes of data")


if __name__ == "__main__":
    main()
