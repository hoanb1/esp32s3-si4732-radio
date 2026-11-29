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
    ("F22X", 22, 800), ("F42X", 40, 800),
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
    "back": "M9 6l-5 5 5 5M4 11h11a5 5 0 0 1 0 10h-3",
    "band": "M3 6h18M3 12h12M3 18h7",
    "view": "M2 12c3-5 6-7 10-7s7 2 10 7c-3 5-6 7-10 7s-7-2-10-7zM12 9a3 3 0 1 0 .01 0",
    "clear": "M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v5M14 11v5",
    "seek": "M4 6l7 6-7 6M13 6l7 6-7 6",
    "scan": "M3 8V4h4M17 4h4v4M21 16v4h-4M7 20H3v-4M3 12h18",
    "memory": "M6 3h12v18l-6-4-6 4z",
    "squelch": "M3 9h4l5-4v14l-5-4H3zM16 9l6 6M22 9l-6 6",
    "avc": "M3 12h4l3-7 4 14 3-7h4",
    "softmute": "M3 9h4l5-4v14l-5-4H3zM16 12h6",
    "gear": "M12 8.5a3.5 3.5 0 1 0 .01 0M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2",
    "target": "M12 4a8 8 0 1 0 .01 0M12 9a3 3 0 1 0 .01 0M12 1v5M12 18v5M1 12h5M18 12h5",
    "info": "M12 3a9 9 0 1 0 .01 0M12 11v6M12 7.5h.01",
    "sun": "M12 8a4 4 0 1 0 .01 0M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2",
    "rds": "M4 5h16v11H9l-5 4zM8 9h8M8 12h5",
    "globe": "M12 3a9 9 0 1 0 .01 0M3 12h18M12 3c-5 5-5 13 0 18M12 3c5 5 5 13 0 18",
    "palette": "M12 3a9 9 0 1 0 0 18c3 0 0-4 3-4h3c5 0 3-14-6-14zM8 10h.01M12 7.5h.01M16 10h.01",
    "layout": "M4 4h16v16H4zM4 10h16M10 10v10",
    "zoom": "M10 4a6 6 0 1 0 .01 0M15 15l6 6M7 10h6M10 7v6",
    "scroll": "M8 4v16M4 8l4-4 4 4M16 20V4M12 16l4 4 4-4",
    "moon": "M20 14A8.5 8.5 0 1 1 10 4a7 7 0 0 0 10 10z",
    "power": "M12 3v8M7 6a8 8 0 1 0 10 0",
    "download": "M12 4v11M7 10l5 5 5-5M5 20h14",
    "person": "M12 4a4 4 0 1 0 .01 0M4 21a8 8 0 0 1 16 0",
    "send": "M3 11l18-8-8 18-2-8z",
    "pencil": "M4 20l1-5L16 4l4 4L9 19zM14 6l4 4",
    "play": "M7 4l13 8-13 8z",
    "arrowup": "M12 20V4M6 10l6-6 6 6",
    "arrowdown": "M12 4v16M6 14l6 6 6-6",
    "check": "M4 12l5 6L20 6",
    "warning": "M12 3L2 21h20zM12 10v5M12 18h.01",
    "turn": "M20 12a8 8 0 1 1-3-6M18 2v5h-5",
    "push": "M12 3v9M8 8l4 4 4-4M5 16a7 4 0 0 0 14 0",
}

ICONS = [  # C name, path, scale, stroke width (view box units)
    ("CLOCK13", "clock", .54, 2.4), ("WIFI15", "wifi", .62, 2.4), ("SAVE12", "save", .50, 2.4),
    ("STEP11", "step", .46, 2.4), ("BW11", "bw", .46, 2.4), ("VOL11", "vol", .46, 2.4), ("AGC11", "agc", .46, 2.4),
    ("STEREO16", "stereo", .66, 2.4), ("TOWER13", "tower", .56, 2.4),
    ("TUNE14", "tune", .58, 2.4), ("VOL14", "vol", .58, 2.4), ("MEM14", "memory", .58, 2.4), ("MENU14", "menu", .58, 2.4),
    ("CLOCK12", "clock", .50, 2.4), ("WIFI14", "wifi", .58, 2.4), ("CLOCK11", "clock", .46, 2.6),
    ("RX10", "rx", .42, 2.6), ("UP10", "up", .42, 2.6), ("BOLT10", "bolt", .42, 2.4),
    ("BACK", "back", 0.66, 2.4),
    ("MODE", "mode", 0.66, 2.4),
    ("BAND", "band", 0.66, 2.4),
    ("VIEW", "view", 0.66, 2.4),
    ("CLEAR", "clear", 0.66, 2.4),
    ("VOLUME", "vol", 0.66, 2.4),
    ("STEPS", "step", 0.66, 2.4),
    ("SEEK", "seek", 0.66, 2.4),
    ("SCAN", "scan", 0.66, 2.4),
    ("MEMORY", "memory", 0.66, 2.4),
    ("SQUELCH", "squelch", 0.66, 2.4),
    ("BANDWIDTH", "bw", 0.66, 2.4),
    ("AGC", "agc", 0.66, 2.4),
    ("AVC", "avc", 0.66, 2.4),
    ("SOFTMUTE", "softmute", 0.66, 2.4),
    ("GEAR", "gear", 0.66, 2.4),
    ("TARGET", "target", 0.66, 2.4),
    ("INFO", "info", 0.66, 2.4),
    ("SUN", "sun", 0.66, 2.4),
    ("RDS", "rds", 0.66, 2.4),
    ("CLOCK", "clock", 0.66, 2.4),
    ("GLOBE", "globe", 0.66, 2.4),
    ("PALETTE", "palette", 0.66, 2.4),
    ("LAYOUT", "layout", 0.66, 2.4),
    ("ZOOM", "zoom", 0.66, 2.4),
    ("SCROLL", "scroll", 0.66, 2.4),
    ("MOON", "moon", 0.66, 2.4),
    ("POWER", "power", 0.66, 2.4),
    ("DOWNLOAD", "download", 0.66, 2.4),
    ("WIFI", "wifi", 0.66, 2.4),
    ("PERSON", "person", 0.66, 2.4),
    ("SEND", "send", 0.66, 2.4),
    ("PENCIL", "pencil", 0.66, 2.4),
    ("PLAY", "play", 0.66, 2.4),
    ("UP", "arrowup", 0.66, 2.4),
    ("DOWN", "arrowdown", 0.66, 2.4),
    ("CHECK", "check", 0.66, 2.4),
    ("WARNING", "warning", 0.66, 2.4),
    ("TURN", "turn", 0.5, 2.4),
    ("PUSH", "push", 0.5, 2.4),
    ("HOLD", "back", 0.5, 2.4),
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
