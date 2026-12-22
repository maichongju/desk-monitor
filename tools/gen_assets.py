#!/usr/bin/env python3
"""Builds the bitmap fonts, UI icons and version 1 weather glyphs into ui/assets/.

    python tools/gen_assets.py [--font-file path/to/variable-font.ttf]

Needs Python 3 and Pillow. The output (the .bin files and the .c files that #embed them) is committed,
so building the firmware or the simulator does not need this script. Run it again only when the artwork,
the font or the size budget in docs/v2-guide.md changes. Version 1 (docs/design.md) and version 2 assets stand side by
side until the last version 1 page is gone.

Fonts: LVGL bitmap fonts, 4 or 2 bits per pixel, only the sizes, weights and characters of the font budget.
Icons: 8-bit alpha masks that the UI tints. Glyphs: RGB565A8 images, flat-colour parts A8 masks; the large glyph is built from
small layers so the page can animate them, the hourly and daily glyphs are single static images.
"""

import argparse
import math
import os
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "ui" / "assets"

# Latin text face for the built-in fonts: a variable font so Light and Regular come from one file.
# Archivo (SIL OFL 1.1, licence next to the file) is the face the mockups use; pass --font-file to
# use another variable font.
DEFAULT_FONT = str(ROOT / "tools" / "fonts" / "Archivo[wdth,wght].ttf")

ASCII = list(range(32, 127)) + [0xB0]

# Tabular figures, as the mockups use (font-variant-numeric: tabular-nums): every digit has the same advance.
TNUM = ["tnum"]

# name, pixel size, weight, characters, bits per pixel. This table IS the font budget of docs/design.md.
FONTS_V1 = [
    # Hero numbers, and the Flights callsign (so it also has the capital letters); the colon is for the Focus timer.
    ("font_light_112", 112, 200, [ord(c) for c in "-.:0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"] + [0xB0], 4),
    # The Home clock: digits and the colon only (docs/design.md, Home).
    ("font_light_206", 206, 200, [ord(c) for c in "-0123456789:"], 4),
    # The clock of the Home page with Columns = 3: the same digits at 176 px, so it fits a 440 px column.
    ("font_light_176", 176, 200, [ord(c) for c in "-0123456789:"], 4),
    # The middle row of the time picker drums: digits only.
    ("font_light_56", 56, 300, [ord(c) for c in "0123456789"], 4),
    # 30 px, one weight for the Home date line, AM or PM, and the medium values (prices, percentages, callsigns).
    ("font_regular_30", 30, 400, ASCII, 4),
    ("font_regular_24", 24, 400, ASCII, 4),
    ("font_regular_20", 20, 400, ASCII, 4),
]

TEXT = ASCII + [0x2022]                                  # and the bullet, for hidden passwords
CLOCK = [ord(c) for c in "0123456789:-"]                 # the dash is for "--:--", before the time is known

# Version 2: the nine text styles of docs/v2-guide.md, section 4. ui/style.h pairs each with its letter spacing.
FONTS_V2 = [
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

FONTS = FONTS_V1 + FONTS_V2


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
    fallback = "&lv_font_montserrat_%d" % size if name in ("font_regular_20", "font_regular_24") else "nullptr"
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
    .fallback = {fallback},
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


def argb_bytes(img):
    """ARGB8888 as LVGL stores it on a little-endian machine: B, G, R, A per pixel, straight alpha."""
    r, g, b, a = img.split()
    return Image.merge("RGBA", (b, g, r, a)).tobytes()


def rgb565a8_bytes(img):
    """RGB565A8 as LVGL stores it: the RGB565 plane (little endian), then the 8-bit straight alpha plane."""
    r, g, b, a = img.split()
    px = zip(r.tobytes(), g.tobytes(), b.tobytes())
    plane = bytearray()
    for rv, gv, bv in px:
        v = (round(rv * 31 / 255) << 11) | (round(gv * 63 / 255) << 5) | round(bv * 31 / 255)
        plane += v.to_bytes(2, "little")
    return bytes(plane) + a.tobytes()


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
    "aup": [("fill", "M12 5l8 12H4z")],
    "adn": [("fill", "M12 19L4 7h16z")],
    "sunrise": [("stroke", "M3 19h18M7 19a5 5 0 0 1 10 0M12 4v6M9.5 6.5L12 4l2.5 2.5")],
    "sunset": [("stroke", "M3 19h18M7 19a5 5 0 0 1 10 0M12 4v6M9.5 7.5L12 10l2.5-2.5")],
    "moonrise": [("stroke", "M3 20h18M14 16a5.5 5.5 0 1 1-6-8.5 4.2 4.2 0 0 0 6 8.5zM19 12V6M16.5 8.5L19 6l2.5 2.5")],
    "moonset": [("stroke", "M3 20h18M14 16a5.5 5.5 0 1 1-6-8.5 4.2 4.2 0 0 0 6 8.5zM19 6v6M16.5 9.5L19 12l2.5-2.5")],
    "drop": [("stroke", "M12 3s6 6.5 6 11a6 6 0 0 1-12 0c0-4.5 6-11 6-11z")],
    "sunuv": [("ring", (12, 12, 4)),
              ("stroke", "M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1"
                         "M18.7 5.3l-2.1 2.1M7.4 16.6l-2.1 2.1")],
    "wind": [("stroke", "M3 9h11a3 3 0 1 0-3-3M3 15h15a3 3 0 1 1-3 3M3 12h8")],
    "air": [("stroke", "M5 19C5 10 10 5 19 5c0 9-5 14-14 14zM5 19l8-8")],
    "clock": [("ring", (12, 12, 9)), ("stroke", "M12 7v5l3 2")],
    "check": [("stroke", "M5 12l5 5 9-10")],
    "close": [("stroke", "M6 6l12 12M18 6L6 18")],
    "wifi": [("stroke", "M3 9a13 13 0 0 1 18 0M6 12.5a8.5 8.5 0 0 1 12 0M9 16a4 4 0 0 1 6 0"), ("dot", (12, 19.2, 1))],
    "home": [("stroke", "M4 11l8-7 8 7M6 9.5V20h12V9.5")],
    "trend": [("stroke", "M3 17l6-6 4 4 8-8M15 7h6v6")],
    "pages": [("stroke", "M5 6h5a1.5 1.5 0 0 1 1.5 1.5v9A1.5 1.5 0 0 1 10 18H5a1.5 1.5 0 0 1-1.5-1.5v-9A1.5 1.5 0 0 1 5 6z"
                         "M14 6h5a1.5 1.5 0 0 1 1.5 1.5v9A1.5 1.5 0 0 1 19 18h-5a1.5 1.5 0 0 1-1.5-1.5v-9A1.5 1.5 0 0 1 14 6z")],
    "sd": [("stroke", "M7 3h8l4 4v12a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zM9 7v3M12 7v3M15 8v2")],
    "info": [("ring", (12, 12, 9)), ("stroke", "M12 11v6M12 7.5v.5")],
    "back": [("stroke", "M15 5l-7 7 7 7")],
    "chev": [("stroke", "M9 5l7 7-7 7")],
    "warn": [("stroke", "M12 3.5l9.5 16.5h-19z"), ("stroke", "M12 10v4.5M12 17.2v.3")],
    "bksp": [("stroke", "M9 5h11v14H9l-6-7z"), ("stroke", "M12.5 9.5l5 5M17.5 9.5l-5 5")],
    "shift": [("stroke", "M12 4l8 9h-5v7H9v-7H4z")],
    "gear": [("ring", (12, 12, 3)),
             ("stroke", "M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 0 1 0 2.83 2 2 0 0 1-2.83 0l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-2 2 2 2 0 0 1-2-2v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 0 1-2.83 0 2 2 0 0 1 0-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1-2-2 2 2 0 0 1 2-2h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 0 1 0-2.83 2 2 0 0 1 2.83 0l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 2-2 2 2 0 0 1 2 2v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 0 1 2.83 0 2 2 0 0 1 0 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 2 2 2 2 0 0 1-2 2h-.09a1.65 1.65 0 0 0-1.51 1z")],
    "plus": [("stroke", "M12 5v14M5 12h14")],
    "reload": [("stroke", "M20 12a8 8 0 1 1-2.6-5.9M20 4v5h-5")],
    "lock": [("stroke", "M7 11h10a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2v-6a2 2 0 0 1 2-2zM8 11V8a4 4 0 0 1 8 0v3")],
    "eye": [("stroke", "M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"), ("ring", (12, 12, 3))],
    "cpu": [("stroke", "M8 6h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z"),
            ("stroke", "M9.5 9.5h5v5h-5zM9 2.5v3M15 2.5v3M9 18.5v3M15 18.5v3M2.5 9h3M2.5 15h3M18.5 9h3M18.5 15h3")],
    "gpu": [("stroke", "M4.5 6h15a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z"), ("ring", (9, 11.5, 3)),
            ("stroke", "M16 9.5h3M16 13.5h3M5 20h14")],
    "down": [("stroke", "M12 4v14M6 12l6 6 6-6")],
    "upl": [("stroke", "M12 20V6M6 12l6-6 6 6")],
    "eyex": [("stroke", "M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"), ("ring", (12, 12, 3)), ("stroke", "M4 4l16 16")],
    # The System page (the system mockup).
    "mem": [("stroke", "M4 7h16a1.5 1.5 0 0 1 1.5 1.5v6A1.5 1.5 0 0 1 20 16H4a1.5 1.5 0 0 1-1.5-1.5v-6A1.5 1.5 0 0 1 4 7z"),
            ("stroke", "M6 10v3M10 10v3M14 10v3M18 10v3M6 16v3M10 16v3M14 16v3M18 16v3")],
    "vram": [("stroke", "M4.5 6h15a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z"),
             ("stroke", "M6 9.5v4M10 9.5v4M14 9.5v4M18 9.5v4M5 20h14")],
    "disk": [("stroke", "M20 6c0 1.66-3.58 3-8 3S4 7.66 4 6s3.58-3 8-3 8 1.34 8 3z"),
             ("stroke", "M4 6v12c0 1.7 3.6 3 8 3s8-1.3 8-3V6M4 12c0 1.7 3.6 3 8 3s8-1.3 8-3")],
    "power": [("stroke", "M13 3L5 14h6l-1 7 8-11h-6z")],
    "ping": [("stroke", "M3 12h4l2-6 4 12 2-6h6")],
    "speed": [("stroke", "M4 17a8 8 0 1 1 16 0M12 17l4-5")],
    "net": [("stroke", "M7 17V7M4 10l3-3 3 3M17 7v10M14 14l3 3 3-3")],
    "pc": [("stroke", "M5 4h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z"), ("stroke", "M9 20h6M12 16v4")],
    # The Flights page (the flights mockup): a plane seen from above, nose up, rotated to its heading.
    "plane": [("fill", "M12 1.5l1.8 7.2 8.2 4.3v2.2l-8.2-2.3-.6 5.6 2.6 1.9v1.6L12 20.7l-3.8 1.3v-1.6l2.6-1.9-.6-5.6L2 15.2V13l8.2-4.3z")],
    # The Printer page: a 3D printer (frame, nozzle, bed), the nozzle alone, and the heated bed.
    "printer": [("stroke", "M4 3h16v18H4z"), ("stroke", "M9 7h6v3l-3 3-3-3z"), ("stroke", "M7 18h10")],
    "nozzle": [("stroke", "M8 4h8v5l-4 5-4-5z"), ("stroke", "M12 17v3")],
    "bed": [("stroke", "M3 14h18v4H3z"), ("stroke", "M8 10V6M12 10V6M16 10V6")],
    "fan": [("dot", (12, 12, 1.8)),
            ("stroke", "M12 10.2C12 6 10 3.5 7.5 4.5 5.5 5.5 7 9 10.3 10.8M13.8 12c4.2 0 6.7 2 5.7 4.5-1 2-4.5.5-6.3-2.8"
                       "M12 13.8c0 4.2 2 6.7 4.5 5.7 2-1 .5-4.5-2.8-6.3M10.2 12c-4.2 0-6.7-2-5.7-4.5 1-2 4.5-.5 6.3 2.8")],
    # The Bambu Lab mark (Simple Icons), shown before the material of a spool with a Bambu RFID tag.
    "bambu": [("fill", "M12.662 24V8.959l8.535 3.369V24zm-9.859-.003v-7.521l8.534-3.371-.001 10.892zM2.803 0h8.533l.001 "
                       "11.672-8.534 3.369zm9.859 0h8.535v10.892l-8.535-3.371z")],
    # The Home slot: Focus (a target), play (outlined), and the layer count of a print.
    "focus": [("ring", (12, 12, 9)), ("ring", (12, 12, 4))],
    "play": [("stroke", "M8 5l11 7-11 7z")],
    "layers": [("stroke", "M12 3l9 5-9 5-9-5z"), ("stroke", "M3 12.5l9 5 9-5")],
    # Version 2: the pull-down menu. "resume" is the filled play sign that takes the place of "pause".
    "screenoff": [("stroke", "M12 3v8M6.6 6.8a8 8 0 1 0 10.8 0")],
    "pause": [("thick", ("M6.4 4v16M17.6 4v16", 4.8))],
    "stop": [("fill", "M7.2 4h9.6a3.2 3.2 0 0 1 3.2 3.2v9.6a3.2 3.2 0 0 1-3.2 3.2H7.2a3.2 3.2 0 0 1-3.2-3.2V7.2a3.2 3.2 0 0 1 3.2-3.2z")],
    "resume": [("fill", "M6.4 3.2L20 12L6.4 20.8z")],
}

V2_ONLY = ("screenoff", "pause", "stop", "resume")       # not made at 20 px: that size is version 1's

ICON_SIZES = (20, 24, 36, 72)   # 20 goes with the last version 1 page

# Icons drawn at one large size only: name -> pixels. The page empty states use these (icon_<name>_<px>).
BIG_ICONS = {"pc": 64, "plane": 48}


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
            if px == 20 and name in V2_ONLY:
                continue
            sym = f"icon_{name}_{px}"
            alpha = draw_icon(parts, px)
            (OUT / f"{sym}.bin").write_bytes(alpha.tobytes())
            names.append((sym, px, px * px))
    for name, px in BIG_ICONS.items():
        sym = f"icon_{name}_{px}"
        (OUT / f"{sym}.bin").write_bytes(draw_icon(ICONS[name], px).tobytes())
        names.append((sym, px, px * px))
    return names


# ---------------------------------------------------------------- weather glyphs (style A, layered flat)

CP = "M22 50A8 8 0 0 1 21 34.06A11 11 0 0 1 42.83 32.09A9 9 0 1 1 44 50Z"
MOON = "M38 10a22 22 0 1 0 16 36A18 18 0 0 1 38 10z"
CLOUD = {"l": ("#E1E7F5", "#A4AFCB"), "m": ("#B5BFD8", "#7F8AA8"), "d": ("#8D98B6", "#657090")}
GOLD, GOLD_LIGHT, MIST, CYAN, FOG = "#F2B84B", "#F8CF7A", "#E9ECF5", "#5CD6D0", "#8E96B0"


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5)) + (255,)


def cloud_el(t, anim, dx, dy, s):
    return dict(kind="cloud", tone=t, anim=anim, dx=dx, dy=dy, s=s)


def glyph_elements(name):
    """The mockup's `glyph()` function: a list of elements, each one a layer or part."""
    sun = lambda cx, cy, r, rl: [dict(kind="rays", cx=cx, cy=cy, r=r, rl=rl), dict(kind="disc", cx=cx, cy=cy, r=r)]
    moon = lambda tx, ty, s: [dict(kind="moon", tx=tx, ty=ty, s=s)]
    star = lambda x, y, r, c: [dict(kind="star", x=x, y=y, r=r, delay=c)]
    drop = lambda x, y, l, c, w: [dict(kind="drop", x=x, y=y, l=l, delay=c, w=w)]
    flake = lambda x, y, c: [dict(kind="flake", x=x, y=y, delay=c)]
    bolt = [dict(kind="bolt")]
    fog = lambda x1, x2, y, d: [dict(kind="fog", x1=x1, x2=x2, y=y, delay=d)]
    c = cloud_el
    return {
        "clear_day": sun(32, 32, 11, 7),
        "clear_night": moon(0, 0, 1) + star(50, 16, 1.8, "") + star(56, 30, 1.4, "b"),
        "partly_day": sun(23, 23, 9, 6) + [c("l", "drift", 8, 8, .85)],
        "partly_night": moon(-3, -3, .6) + star(46, 14, 1.6, "") + [c("m", "drift", 8, 8, .85)],
        "overcast": [c("l", "drift", -8, -8, 1.2)],
        "fog": [c("m", "drift", 0, -9, 1)] + fog(14, 50, 48, 0) + fog(20, 54, 55, -2),
        "drizzle": [c("m", "drift", 0, -6, 1)] + drop(22, 50, 3, "", 2.2) + drop(30, 50, 3, "b", 2.2)
                   + drop(38, 50, 3, "c", 2.2) + drop(46, 50, 3, "b", 2.2),
        "rain": [c("m", "drift", 0, -6, 1)] + drop(24, 48, 6, "", 3) + drop(34, 48, 6, "b", 3) + drop(44, 48, 6, "c", 3),
        "storm": [c("d", "drift", 0, -10, 1)] + bolt,
        "snow": [c("m", "drift", 0, -6, 1)] + flake(23, 50, "") + flake(33, 50, "b") + flake(43, 50, "c"),
        "sleet": [c("m", "drift", 0, -6, 1)] + drop(26, 48, 6, "", 3) + drop(42, 48, 6, "c", 3) + flake(34, 50, "b"),
    }


GLYPH_ORDER = ["clear_day", "clear_night", "partly_day", "partly_night", "overcast", "fog", "drizzle",
               "rain", "storm", "snow", "sleet"]   # matches weather_glyph_t after WEATHER_GLYPH_NONE


def draw_element(cv, e, still):
    kind = e["kind"]
    if kind == "cloud":
        back, front = rgb(CLOUD[e["tone"]][1]), rgb(CLOUD[e["tone"]][0])
        # cloud = back path (translate 14 -6, scale .7) under front path, inside translate(dx dy) scale(s)
        def tr(pts, m):
            return [(x * m[0] + m[1], y * m[0] + m[2]) for x, y in pts]
        s, dx, dy = e["s"], e["dx"], e["dy"]
        for pts, _ in parse_path(CP):
            cv.poly([(x * s + dx, y * s + dy) for x, y in tr(pts, (.7, 14, -6))], back)
        for pts, _ in parse_path(CP):
            cv.poly([(x * s + dx, y * s + dy) for x, y in pts], front)
    elif kind == "rays":
        cx, cy, r, rl = e["cx"], e["cy"], e["r"], e["rl"]
        for i in range(8):
            a = i * math.pi / 4
            cv.line([(cx + math.cos(a) * (r + 5), cy + math.sin(a) * (r + 5)),
                     (cx + math.cos(a) * (r + 5 + rl), cy + math.sin(a) * (r + 5 + rl))],
                    4.6 if still else 3.2, rgb(GOLD))
    elif kind == "disc":
        cv.circle(e["cx"], e["cy"], e["r"], rgb(GOLD))
        cv.circle(e["cx"], e["cy"], e["r"] * .6, rgb(GOLD_LIGHT))
    elif kind == "moon":
        s, tx, ty = e["s"], e["tx"], e["ty"]
        for pts, _ in parse_path(MOON):
            cv.poly([(x * s + tx, y * s + ty) for x, y in pts], rgb("#DCE2F5"))
        cv.circle(36 * s + tx, 26 * s + ty, 2.6 * s, rgb("#C3CBE6"))
        cv.circle(42 * s + tx, 36 * s + ty, 1.8 * s, rgb("#C3CBE6"))
    elif kind == "star":
        cv.circle(e["x"], e["y"], 2.6 if still else e["r"], rgb(MIST))
    elif kind == "drop":
        w = 4.6 if still else e["w"]
        cv.line([(e["x"], e["y"]), (e["x"] - e["l"] * .35, e["y"] + e["l"])], w, rgb(CYAN))
    elif kind == "flake":
        cv.circle(e["x"], e["y"], 3.8 if still else 2.4, rgb(MIST))
    elif kind == "bolt":
        cv.poly([(35, 40), (27, 52), (33, 52), (29, 62), (41, 48), (34, 48)], rgb(GOLD))
    elif kind == "fog":
        cv.line([(e["x1"], e["y"]), (e["x2"], e["y"])], 4.4 if still else 3.2, rgb(FOG))


def pose_bbox(elements, still):
    cv = Canvas(64, 64, ss=8)
    for e in elements:
        draw_element(cv, e, still)
    return cv.img.getbbox(), cv.scale


def glyph_transform(elements, still):
    """Same normalisation as the mockup: artwork scaled so its longest side is 46 (animated) or 58 (still)
    of the 64 unit box, and centred."""
    bb, scale = pose_bbox(elements, still)
    x0, y0, x1, y1 = [v / scale for v in bb]
    w, h = x1 - x0, y1 - y0
    if not still:
        extra = 7 if any(e["kind"] in ("drop", "flake") for e in elements) else 0
        x0, w, h = x0 - 2.5, w + 5, h + extra
    k = (58 if still else 46) / max(w, h)
    return k, 32 - (x0 + w / 2) * k, 32 - (y0 + h / 2) * k


def part_delay(e):
    """Start offset in ms, the same as the mockup's animation-delay classes."""
    kind, d = e["kind"], e.get("delay", "")
    if kind == "drop":
        return {"": 0, "b": 600, "c": 1200}[d]
    if kind == "flake":
        return {"": 0, "b": 1100, "c": 2200}[d]
    if kind == "star":
        return 1700 if d == "b" else 0
    if kind == "fog":
        return 0 if d == 0 else 3500   # the mockup's -2 s: already running when shown
    return 0


FLAT_TINT = {"rays": "0xF2B84B", "bolt": "0xF2B84B", "drop": "0x5CD6D0", "flake": "0xE9ECF5",
             "star": "0xE9ECF5", "fog": "0x8E96B0"}   # parts of one flat colour, stored as A8 masks

PART_ANIM = {"cloud": "none", "rays": "spin", "disc": "pulse", "star": "twinkle", "drop": "fall",
             "flake": "snow", "bolt": "flash", "fog": "drift", "moon": "none"}


def build_glyphs(px_large, px_hour, px_day):
    out_parts, descs, big_tables = [], [], []
    seen = {}
    for gi, name in enumerate(GLYPH_ORDER):
        els = glyph_elements(name)[name]
        # --- layered large glyph: one image per element, cropped to its pixels
        k, tx, ty = glyph_transform(els, False)
        parts = []
        for pi, e in enumerate(els):
            cv = Canvas(px_large, 64, ss=4, transform=(k, tx, ty))
            draw_element(cv, e, False)
            img = cv.result()
            bb = img.getbbox()
            if bb is None:
                continue
            pad = 2
            bb = (max(0, bb[0] - pad), max(0, bb[1] - pad), min(px_large, bb[2] + pad), min(px_large, bb[3] + pad))
            crop = img.crop(bb)
            tint = FLAT_TINT.get(e["kind"])
            if tint:   # one flat colour: keep only the alpha and tint it at run time
                data, cf = crop.getchannel("A").tobytes(), "A8"
            else:
                data, cf = rgb565a8_bytes(crop), "RGB565A8"
            key = (crop.width, crop.height, cf, data)
            if key in seen:   # identical drops, flakes and fog lines share one image
                sym = seen[key]
            else:
                sym = seen[key] = f"glyph_{name}_{pi}"
                (OUT / f"{sym}.bin").write_bytes(data)
                descs.append((sym, crop.width, crop.height, len(data), cf))
            amp = k * px_large / 64
            anim = PART_ANIM[e["kind"]]
            if e["kind"] == "cloud":
                anim_amp = 2.5 * amp
            elif e["kind"] == "fog":
                anim_amp = 2.5 * amp
            elif e["kind"] in ("drop", "flake"):
                anim_amp = 7 * amp
            else:
                anim_amp = 0
            if e["kind"] in ("rays", "disc"):
                pivot = (e["cx"] * k + tx) * px_large / 64 - bb[0], (e["cy"] * k + ty) * px_large / 64 - bb[1]
            else:
                pivot = (crop.width / 2, crop.height / 2)
            delay = part_delay(e)
            parts.append((sym, bb[0], bb[1], anim, delay, round(pivot[0]), round(pivot[1]), round(anim_amp),
                          tint or "0"))
        big_tables.append((name, parts))

        # --- static small glyphs
        for px, tag in ((px_hour, "hour"), (px_day, "day")):
            k2, tx2, ty2 = glyph_transform(els, True)
            cv = Canvas(px, 64, ss=8, transform=(k2, tx2, ty2))
            for e in els:
                draw_element(cv, e, True)
            img = cv.result()
            sym = f"glyph_{name}_{tag}"
            data = rgb565a8_bytes(img)
            (OUT / f"{sym}.bin").write_bytes(data)
            descs.append((sym, px, px, len(data), "RGB565A8"))
    return descs, big_tables


# ---------------------------------------------------------------- output

def write_sources(font_info, icons, descs, big_tables, px):
    # --- images
    c = ["/* Generated by tools/gen_assets.py, do not edit. Icons and flat glyph parts are A8 masks, other glyphs are RGB565A8. */",
         '#include "assets.h"', ""]
    for sym, size, n in icons:
        c.append(f"alignas(4) static const uint8_t {sym}_map[] = {{\n#embed \"{sym}.bin\"\n}};")
        c.append(image_desc(sym, "LV_COLOR_FORMAT_A8", size, size, size, n, sym))
    for sym, w, h, n, cf in descs:
        c.append(f"alignas(4) static const uint8_t {sym}_map[] = {{\n#embed \"{sym}.bin\"\n}};")
        c.append(image_desc(sym, f"LV_COLOR_FORMAT_{cf}", w, h, w if cf == "A8" else w * 2, n, sym))
    (OUT / "images.c").write_text("\n".join(c), newline="\n")

    # --- glyph tables
    g = ["/* Generated by tools/gen_assets.py, do not edit. */", '#include "assets.h"', ""]
    for name, parts in big_tables:
        g.append(f"static const glyph_part_t parts_{name}[] = {{")
        for sym, x, y, anim, delay, pvx, pvy, amp, tint in parts:
            g.append(f"    {{.img = &{sym}, .x = {x}, .y = {y}, .anim = GLYPH_ANIM_{anim.upper()}, "
                     f".delay_ms = {delay}, .pivot_x = {pvx}, .pivot_y = {pvy}, .amplitude = {amp}, "
                     f".tint = {tint}}},")
        g.append("};")
    g.append("\nconst glyph_art_t glyph_large[WEATHER_GLYPH_COUNT] = {")
    for name, parts in big_tables:
        g.append(f"    [WEATHER_GLYPH_{name.upper()}] = {{.parts = parts_{name}, .count = {len(parts)}}},")
    g.append("};")
    for tag in ("hour", "day"):
        g.append(f"\nconst lv_image_dsc_t *const glyph_{tag}[WEATHER_GLYPH_COUNT] = {{")
        for name, _ in big_tables:
            g.append(f"    [WEATHER_GLYPH_{name.upper()}] = &glyph_{name}_{tag},")
        g.append("};")
    (OUT / "glyphs.c").write_text("\n".join(g) + "\n", newline="\n")

    # --- icons by name
    ic = ["/* Generated by tools/gen_assets.py, do not edit. */", '#include "assets.h"', ""]
    for size in ICON_SIZES:
        ic.append(f"const lv_image_dsc_t *const icons_{size}[ICON_COUNT] = {{")
        for name in ICONS:
            if size == 20 and name in V2_ONLY:
                continue
            ic.append(f"    [ICON_{name.upper()}] = &icon_{name}_{size},")
        ic.append("};\n")
    (OUT / "icons.c").write_text("\n".join(ic), newline="\n")

    # --- shared declarations
    h = ["/* Generated by tools/gen_assets.py, do not edit. Hand-written types are in glyphs.h. */",
         "#ifndef ASSETS_H", "#define ASSETS_H", "", '#include "glyphs.h"', "",
         "#ifdef __cplusplus", 'extern "C" {', "#endif", "", "typedef enum : uint8_t {"]
    h += [f"    ICON_{n.upper()}," for n in ICONS] + ["    ICON_COUNT", "} icon_t;", ""]
    for name, *_ in FONTS:
        h.append(f"extern const lv_font_t {name};")
    h.append("")
    for sym, _, _ in icons:
        h.append(f"extern const lv_image_dsc_t {sym};")
    for sym, _, _, _, _ in descs:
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
    descs, big = build_glyphs(112, 48, 36)
    keep = {f"{sym}.bin" for sym, _, _, _, _ in descs}
    for stale in OUT.glob("glyph_*.bin"):
        if stale.name not in keep:
            stale.unlink()
    write_sources(FONTS, icons, descs, big, 112)
    glyph_bytes = sum(n for _, _, _, n, _ in descs)
    print(f"fonts {total} B, icons {sum(n for _, _, n in icons)} B, glyphs {glyph_bytes} B")


if __name__ == "__main__":
    sys.exit(main())
