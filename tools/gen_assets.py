#!/usr/bin/env python3
"""Builds the bitmap fonts and UI icons into ui/assets/.

    python tools/gen_assets.py [--font-file path/to/variable-font.ttf]

Needs Python 3 and Pillow. The output (the .bin files and the .c files that #embed them) is committed,
so building the firmware or the simulator does not need this script. Run it again only when the artwork,
the font or the size budget in docs/v2-guide.md changes.

Fonts: LVGL bitmap fonts, 4 or 2 bits per pixel, only the sizes, weights and characters of the font budget.
Icons: 8-bit alpha masks that the UI tints.
"""

import argparse
import math
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "ui" / "assets"

# Latin text face for the built-in fonts: a variable font so every weight comes from one file.
# Archivo (SIL OFL 1.1, licence next to the file) is the face the mockups use; pass --font-file to
# use another variable font.
DEFAULT_FONT = str(ROOT / "tools" / "fonts" / "Archivo[wdth,wght].ttf")

ASCII = list(range(32, 127)) + [0xB0]

# Tabular figures, as the mockups use (font-variant-numeric: tabular-nums): every digit has the same advance.
TNUM = ["tnum"]

TEXT = ASCII + [0x2022]                                  # and the bullet, for hidden passwords
CLOCK = [ord(c) for c in "0123456789:-"]                 # the dash is for "--:--", before the time is known

# name, pixel size, weight, characters, bits per pixel: the nine text styles of docs/v2-guide.md, section 4.
# ui/style.h pairs each with its letter spacing.
FONTS = [
    ("font_medium_20", 20, 500, TEXT, 4),
    ("font_medium_24", 24, 500, TEXT, 4),
    ("font_semibold_30", 30, 600, TEXT, 4),
    ("font_semibold_44", 44, 600, TEXT, 4),
    ("font_semibold_56", 56, 600, TEXT, 4),
    ("font_semibold_80", 80, 600, TEXT, 4),
    ("font_semibold_104", 104, 600, [ord(c) for c in "0123456789-.:%"] + [0xB0], 4),
    ("font_semibold_172", 172, 600, CLOCK, 4),
    ("font_semibold_320", 320, 600, CLOCK, 2),   # at this size 2 bits look the same as 4, in half the room
]


# ---------------------------------------------------------------- fonts

def make_font(path, size, weight):
    f = ImageFont.truetype(path, size)
    # Set the weight axis by name and leave any other axis (Archivo also has width) at normal.
    f.set_variation_by_axes([weight if a["name"] == b"Weight" else a["default"] if a["name"] != b"Width" else 100
                             for a in f.get_variation_axes()])
    return f


def pack(levels, bpp):
    """Pixel values of `bpp` bits, the first in the high bits, padded to a whole number of bytes."""
    per = 8 // bpp
    levels = levels + [0] * (-len(levels) % per)
    out = bytearray()
    for i in range(0, len(levels), per):
        byte = 0
        for v in levels[i:i + per]:
            byte = byte << bpp | v
        out.append(byte)
    return out


def build_font(path, name, size, weight, chars, bpp):
    font = make_font(path, size, weight)
    ascent, descent = font.getmetrics()
    chars = sorted(set(chars))
    glyphs = [dict(bitmap_index=0, adv_w=0, box_w=0, box_h=0, ofs_x=0, ofs_y=0)]   # id 0 is reserved
    top, bottom = ascent, descent   # grown to the real glyph extents below, or LVGL clips descenders
    bitmap = bytearray()
    for cp in chars:
        ch = chr(cp)
        adv = round(font.getlength(ch, features=TNUM) * 16)
        l, t, r, b = font.getbbox(ch, anchor="ls", features=TNUM)
        w, h = r - l, b - t
        top, bottom = max(top, -t), max(bottom, b)
        if w <= 0 or h <= 0:
            glyphs.append(dict(bitmap_index=len(bitmap), adv_w=adv, box_w=0, box_h=0, ofs_x=0, ofs_y=0))
            continue
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((-l, -t), ch, font=font, fill=255, anchor="ls", features=TNUM)
        # the limits of LVGL's glyph record (LV_FONT_FMT_TXT_LARGE is off)
        assert w < 256 and h < 256 and adv < 4096 and -128 <= l < 128 and -128 <= -b < 128 and len(bitmap) < 1 << 20, name
        glyphs.append(dict(bitmap_index=len(bitmap), adv_w=adv, box_w=w, box_h=h, ofs_x=l, ofs_y=-b))
        bitmap += pack([v >> 4 for v in img.tobytes()] if bpp == 4 else
                       [round(v * (2**bpp - 1) / 255) for v in img.tobytes()], bpp)   # each glyph starts on a whole byte

    def height_of(c):
        l, t, r, b = font.getbbox(c, anchor="ls")
        return -t

    cap = height_of("H") if ord("H") in chars else height_of("0")
    xh = height_of("x") if ord("x") in chars else cap

    # contiguous runs of code points share one cmap
    runs, gid = [], 1
    for cp in chars:
        if runs and cp == runs[-1][0] + runs[-1][1]:
            runs[-1][1] += 1
        else:
            runs.append([cp, 1, gid])
        gid += 1

    (OUT / f"{name}.bin").write_bytes(bitmap)
    gl = ",\n".join(
        "    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}"
        % (g["bitmap_index"], g["adv_w"], g["box_w"], g["box_h"], g["ofs_x"], g["ofs_y"]) for g in glyphs)
    cm = ",\n".join(
        "    {.range_start = %d, .range_length = %d, .glyph_id_start = %d, .unicode_list = nullptr,\n"
        "     .glyph_id_ofs_list = nullptr, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}" % tuple(r)
        for r in runs)
    src = f'''/* Generated by tools/gen_assets.py, do not edit. {size} px, weight {weight}, {bpp} bpp, {len(chars)} characters. */
#include "assets.h"

static const uint8_t bitmap[] = {{
#embed "{name}.bin"
}};

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {{
{gl}
}};

static const lv_font_fmt_txt_cmap_t cmaps[] = {{
{cm}
}};

static const lv_font_fmt_txt_dsc_t dsc = {{
    .glyph_bitmap = bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = nullptr,
    .kern_scale = 0,
    .cmap_num = {len(runs)},
    .bpp = {bpp},
    .kern_classes = 0,
    .bitmap_format = 0,
}};

const lv_font_t {name} = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {top + bottom},
    .base_line = {bottom},
    .cap_height = {cap},
    .x_height = {xh},
    .subpx = LV_FONT_SUBPX_NONE,
    .underline_position = -1,
    .underline_thickness = 1,
    .static_bitmap = 1,
    .dsc = &dsc,
    .fallback = nullptr,
    .user_data = nullptr,
}};
'''
    (OUT / f"{name}.c").write_text(src, newline="\n")
    return name, len(bitmap)


# ---------------------------------------------------------------- SVG-ish drawing

TOKEN = re.compile(r"[MmLlHhVvCcSsQqAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")


def arc_points(x1, y1, rx, ry, phi, fa, fs, x2, y2, steps=24):
    if rx == 0 or ry == 0 or (x1 == x2 and y1 == y2):
        return [(x2, y2)]
    rx, ry = abs(rx), abs(ry)
    cp, sp = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    x1p, y1p = cp * dx + sp * dy, -sp * dx + cp * dy
    lam = (x1p / rx) ** 2 + (y1p / ry) ** 2
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    co = math.sqrt(max(0, num / den)) * (-1 if fa == fs else 1)
    cxp, cyp = co * rx * y1p / ry, -co * ry * x1p / rx
    cx, cy = cp * cxp - sp * cyp + (x1 + x2) / 2, sp * cxp + cp * cyp + (y1 + y2) / 2

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t1 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    dt = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry)
    if not fs and dt > 0:
        dt -= 2 * math.pi
    elif fs and dt < 0:
        dt += 2 * math.pi
    pts = []
    for i in range(1, steps + 1):
        t = t1 + dt * i / steps
        x, y = rx * math.cos(t), ry * math.sin(t)
        pts.append((cp * x - sp * y + cx, sp * x + cp * y + cy))
    return pts


def parse_path(d):
    """Returns a list of (points, closed) polylines in the path's own units."""
    toks = TOKEN.findall(d)
    i, subs, cur, pos, start, cmd = 0, [], [], (0.0, 0.0), (0.0, 0.0), None
    last_ctrl = None

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v

    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]):
            cmd = toks[i]
            i += 1
            if cmd in "Zz":
                if cur:
                    subs.append((cur, True))
                cur, pos = [], start
                continue
        rel = cmd.islower()
        c = cmd.upper()
        ox, oy = pos if rel else (0.0, 0.0)
        if c == "M":
            if cur:
                subs.append((cur, False))
            pos = (ox + num(), oy + num())
            start, cur = pos, [pos]
            cmd = "l" if rel else "L"
        elif c == "L":
            pos = (ox + num(), oy + num())
            cur.append(pos)
        elif c == "H":
            pos = (ox + num(), pos[1])
            cur.append(pos)
        elif c == "V":
            pos = (pos[0], oy + num())
            cur.append(pos)
        elif c in "CS":
            if c == "C":
                p1 = (ox + num(), oy + num())
            else:
                p1 = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_ctrl else pos
            p2 = (ox + num(), oy + num())
            p3 = (ox + num(), oy + num())
            for k in range(1, 17):
                t = k / 16
                u = 1 - t
                cur.append((u**3 * pos[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0],
                            u**3 * pos[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]))
            last_ctrl, pos = p2, p3
            continue
        elif c == "Q":
            p1 = (ox + num(), oy + num())
            p2 = (ox + num(), oy + num())
            for k in range(1, 13):
                t = k / 12
                u = 1 - t
                cur.append((u * u * pos[0] + 2 * u * t * p1[0] + t * t * p2[0],
                            u * u * pos[1] + 2 * u * t * p1[1] + t * t * p2[1]))
            pos = p2
        elif c == "A":
            rx, ry, phi = num(), num(), num()
            fa, fs = int(num()), int(num())
            p2 = (ox + num(), oy + num())
            cur += arc_points(pos[0], pos[1], rx, ry, phi, fa, fs, p2[0], p2[1])
            pos = p2
        last_ctrl = None
    if cur:
        subs.append((cur, False))
    return subs


class Canvas:
    """RGBA drawing in a square of `units` user units, rendered at `ss` times the pixel size."""

    def __init__(self, px, units, ss=8, transform=(1.0, 0.0, 0.0)):
        self.px, self.units, self.ss = px, units, ss
        self.img = Image.new("RGBA", (px * ss, px * ss), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)
        self.scale = px * ss / units
        self.k, self.tx, self.ty = transform   # artwork scale and offset, in user units

    def _p(self, pts):
        return [((x * self.k + self.tx) * self.scale, (y * self.k + self.ty) * self.scale) for x, y in pts]

    def _w(self, w):
        return max(1.0, w * self.k * self.scale)

    def poly(self, pts, color):
        self.d.polygon(self._p(pts), fill=color)

    def circle(self, cx, cy, r, color):
        (x, y), = self._p([(cx, cy)])
        rr = r * self.k * self.scale
        self.d.ellipse([x - rr, y - rr, x + rr, y + rr], fill=color)

    def line(self, pts, width, color, closed=False):
        p = self._p(pts + ([pts[0]] if closed else []))
        w = self._w(width)
        self.d.line(p, fill=color, width=round(w), joint="curve")
        for x, y in ([] if closed else (p[0], p[-1])):   # round caps
            self.d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=color)

    def path(self, d, color, stroke=None, fill=False):
        for pts, closed in parse_path(d):
            if fill:
                self.poly(pts, color)
            if stroke:
                self.line(pts, stroke, color, closed)

    def result(self):
        small = self.img.convert("RGBa").resize((self.px, self.px), Image.BOX).convert("RGBA")
        return small


def image_desc(name, cf, w, h, stride, size, bin_name):
    return f'''const lv_image_dsc_t {name} = {{
    .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = {cf}, .flags = 0, .w = {w}, .h = {h}, .stride = {stride}}},
    .data_size = {size},
    .data = {name}_map,
}};
'''


# ---------------------------------------------------------------- icons

# 24 x 24 line icons, the same drawings as the mockups' js. Parts: ("stroke", path),
# ("fill", path), ("thick", (path, width)) for a wider line, ("ring", (cx, cy, r)) for a circle outline,
# ("dot", (cx, cy, r)) for a filled circle.
ICONS = {
    "pin": [("stroke", "M12 21s7-6.2 7-11.5a7 7 0 0 0-14 0C5 14.8 12 21 12 21z"), ("ring", (12, 9.5, 2.5))],
    "temp": [("stroke", "M10 14.5V5a2 2 0 0 1 4 0v9.5a4 4 0 1 1-4 0z")],
    "drop": [("stroke", "M12 3s6 6.5 6 11a6 6 0 0 1-12 0c0-4.5 6-11 6-11z")],
    "sunuv": [("ring", (12, 12, 4)),
              ("stroke", "M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1"
                         "M18.7 5.3l-2.1 2.1M7.4 16.6l-2.1 2.1")],
    "clock": [("ring", (12, 12, 9)), ("stroke", "M12 7v5l3 2")],
    "check": [("stroke", "M5 12l5 5 9-10")],
    "close": [("stroke", "M6 6l12 12M18 6L6 18")],
    "wifi": [("stroke", "M3 9a13 13 0 0 1 18 0M6 12.5a8.5 8.5 0 0 1 12 0M9 16a4 4 0 0 1 6 0"), ("dot", (12, 19.2, 1))],
    "home": [("stroke", "M4 11l8-7 8 7M6 9.5V20h12V9.5")],
    "trend": [("stroke", "M3 17l6-6 4 4 8-8M15 7h6v6")],
    "pages": [("stroke", "M5 6h5a1.5 1.5 0 0 1 1.5 1.5v9A1.5 1.5 0 0 1 10 18H5a1.5 1.5 0 0 1-1.5-1.5v-9A1.5 1.5 0 0 1 5 6z"
                         "M14 6h5a1.5 1.5 0 0 1 1.5 1.5v9A1.5 1.5 0 0 1 19 18h-5a1.5 1.5 0 0 1-1.5-1.5v-9A1.5 1.5 0 0 1 14 6z")],
    "info": [("ring", (12, 12, 9)), ("stroke", "M12 11v6M12 7.5v.5")],
    "back": [("stroke", "M15 5l-7 7 7 7")],
    "chev": [("stroke", "M9 5l7 7-7 7")],
    "warn": [("stroke", "M12 3.5l9.5 16.5h-19z"), ("stroke", "M12 10v4.5M12 17.2v.3")],
    "bksp": [("stroke", "M9 5h11v14H9l-6-7z"), ("stroke", "M12.5 9.5l5 5M17.5 9.5l-5 5")],
    "shift": [("stroke", "M12 4l8 9h-5v7H9v-7H4z")],
    "gear": [("ring", (12, 12, 3)),
             ("stroke", "M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 0 1 0 2.83 2 2 0 0 1-2.83 0l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-2 2 2 2 0 0 1-2-2v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 0 1-2.83 0 2 2 0 0 1 0-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1-2-2 2 2 0 0 1 2-2h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 0 1 0-2.83 2 2 0 0 1 2.83 0l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 2-2 2 2 0 0 1 2 2v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 0 1 2.83 0 2 2 0 0 1 0 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 2 2 2 2 0 0 1-2 2h-.09a1.65 1.65 0 0 0-1.51 1z")],
    "reload": [("stroke", "M20 12a8 8 0 1 1-2.6-5.9M20 4v5h-5")],
    "lock": [("stroke", "M7 11h10a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2v-6a2 2 0 0 1 2-2zM8 11V8a4 4 0 0 1 8 0v3")],
    "eye": [("stroke", "M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"), ("ring", (12, 12, 3))],
    "down": [("stroke", "M12 4v14M6 12l6 6 6-6")],
    "upl": [("stroke", "M12 20V6M6 12l6-6 6 6")],
    "eyex": [("stroke", "M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"), ("ring", (12, 12, 3)), ("stroke", "M4 4l16 16")],
    # The PC (the system mockup).
    "pc": [("stroke", "M5 4h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z"), ("stroke", "M9 20h6M12 16v4")],
    # The Flights page (the flights mockup): a plane seen from above, nose up, rotated to its heading.
    "plane": [("fill", "M12 1.5l1.8 7.2 8.2 4.3v2.2l-8.2-2.3-.6 5.6 2.6 1.9v1.6L12 20.7l-3.8 1.3v-1.6l2.6-1.9-.6-5.6L2 15.2V13l8.2-4.3z")],
    # The Printer page: a 3D printer (frame, nozzle, bed), the nozzle alone, and the heated bed.
    "printer": [("stroke", "M4 3h16v18H4z"), ("stroke", "M9 7h6v3l-3 3-3-3z"), ("stroke", "M7 18h10")],
    "nozzle": [("stroke", "M8 4h8v5l-4 5-4-5z"), ("stroke", "M12 17v3")],
    "bed": [("stroke", "M3 14h18v4H3z"), ("stroke", "M8 10V6M12 10V6M16 10V6")],
    # Version 2: the pull-down menu. "resume" is the filled play sign that takes the place of "pause".
    "screenoff": [("stroke", "M12 3v8M6.6 6.8a8 8 0 1 0 10.8 0")],
    "pause": [("thick", ("M6.4 4v16M17.6 4v16", 4.8))],
    "stop": [("fill", "M7.2 4h9.6a3.2 3.2 0 0 1 3.2 3.2v9.6a3.2 3.2 0 0 1-3.2 3.2H7.2a3.2 3.2 0 0 1-3.2-3.2V7.2a3.2 3.2 0 0 1 3.2-3.2z")],
    "resume": [("fill", "M6.4 3.2L20 12L6.4 20.8z")],
    "code": [("stroke", "M8 6l-6 6 6 6M16 6l6 6-6 6")],
    # The all-pages screen: the Weather page.
    "cloud": [("stroke", "M7 18a4 4 0 0 1-.5-7.97A5.5 5.5 0 0 1 17 9.5a4.3 4.3 0 0 1 0 8.5z")],
    # The AI usage page: a four-point sparkle and a small plus.
    "ai": [("stroke", "M11 4l1.8 5.2L18 11l-5.2 1.8L11 18l-1.8-5.2L4 11l5.2-1.8z"), ("stroke", "M19 16v5M16.5 18.5h5")],
    # "Bedside" in the pull-down menu. Lucide's "moon", https://lucide.dev. Its notice, as the ISC licence asks:
    #   Copyright (c) for portions of Lucide are held by Cole Bemis 2013-2022 as part of Feather (MIT). All other
    #   copyright (c) for Lucide are held by Lucide Contributors 2022. Permission to use, copy, modify, and/or
    #   distribute this software for any purpose with or without fee is hereby granted, provided that the above
    #   copyright notice and this permission notice appear in all copies. THE SOFTWARE IS PROVIDED "AS IS" AND THE
    #   AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE.
    "moon": [("stroke", "M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z")],
}

ICON_SIZES = (24, 36, 72)


def draw_icon(parts, px):
    cv = Canvas(px, 24, ss=16)
    white = (255, 255, 255, 255)
    for kind, spec in parts:
        if kind == "ring":
            cx, cy, r = spec
            cv.line([(cx + r * math.cos(t / 48 * 2 * math.pi), cy + r * math.sin(t / 48 * 2 * math.pi))
                     for t in range(49)], 2, white, closed=True)
        elif kind == "dot":
            cv.circle(*spec, white)
        elif kind == "fill":
            cv.path(spec, white, fill=True)
        elif kind == "thick":
            cv.path(spec[0], white, stroke=spec[1])
        else:
            cv.path(spec, white, stroke=2)
    return cv.result().split()[3]


def build_icons():
    names = []
    for name, parts in ICONS.items():
        for px in ICON_SIZES:
            sym = f"icon_{name}_{px}"
            alpha = draw_icon(parts, px)
            (OUT / f"{sym}.bin").write_bytes(alpha.tobytes())
            names.append((sym, px, px * px))
    return names


# ---------------------------------------------------------------- output

def write_sources(icons):
    # --- images
    c = ["/* Generated by tools/gen_assets.py, do not edit. The icons are A8 masks. */",
         '#include "assets.h"', ""]
    for sym, size, n in icons:
        c.append(f"alignas(4) static const uint8_t {sym}_map[] = {{\n#embed \"{sym}.bin\"\n}};")
        c.append(image_desc(sym, "LV_COLOR_FORMAT_A8", size, size, size, n, sym))
    (OUT / "images.c").write_text("\n".join(c), newline="\n")

    # --- icons by name
    ic = ["/* Generated by tools/gen_assets.py, do not edit. */", '#include "assets.h"', ""]
    for size in ICON_SIZES:
        ic.append(f"const lv_image_dsc_t *const icons_{size}[ICON_COUNT] = {{")
        for name in ICONS:
            ic.append(f"    [ICON_{name.upper()}] = &icon_{name}_{size},")
        ic.append("};\n")
    (OUT / "icons.c").write_text("\n".join(ic), newline="\n")

    # --- shared declarations
    h = ["/* Generated by tools/gen_assets.py, do not edit. */",
         "#ifndef ASSETS_H", "#define ASSETS_H", "", '#include "lvgl.h"', "",
         "#ifdef __cplusplus", 'extern "C" {', "#endif", "", "typedef enum : uint8_t {"]
    h += [f"    ICON_{n.upper()}," for n in ICONS] + ["    ICON_COUNT", "} icon_t;", ""]
    for name, *_ in FONTS:
        h.append(f"extern const lv_font_t {name};")
    h.append("")
    for sym, _, _ in icons:
        h.append(f"extern const lv_image_dsc_t {sym};")
    h.append("")
    for size in ICON_SIZES:
        h.append(f"extern const lv_image_dsc_t *const icons_{size}[ICON_COUNT];")
    h += ["", "#ifdef __cplusplus", "}", "#endif", "#endif", ""]
    (OUT / "assets.h").write_text("\n".join(h), newline="\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font-file", default=DEFAULT_FONT)
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    total = 0
    for name, size, weight, chars, bpp in FONTS:
        _, n = build_font(args.font_file, name, size, weight, chars, bpp)
        print(f"{name}: {n} bytes of bitmap")
        total += n
    icons = build_icons()
    write_sources(icons)
    print(f"fonts {total} B, icons {sum(n for _, _, n in icons)} B")


if __name__ == "__main__":
    sys.exit(main())
