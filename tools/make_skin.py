#!/usr/bin/env python3
"""Spacez skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

0.2.0: the pedal as a 3D object (handbook references/pedal-3d-process.md, the route of Junkz, Howlz and Chirpz).
tools/chassis/pedal.png is a path-traced colour plate of our own model (tools/render_pedal.py, Blender; the print is
tools/face_paint.py): a wide grey cast chassis, a black brushed top plate, six knobs along the back, the algorithm
encoder and four more knobs staggered under them, a smoked display lens right across, three chrome footswitches, the
Greasy.wtf mark and the wordmark between them. The plate and its anchors.json are checked in, so this script needs only
Pillow and numpy.

Live on the pedal: the ten knob pointers (film strips drawn in the plate's perspective from the anchors), the encoder's
dot, the red dot-matrix display (one frame per algorithm, warped onto the lens), the Active and Freeze lamps and the
three footswitches (Active, Freeze, Next algorithm).

One page, PEDAL. The CONTROL DECK on the right holds the Q-Link columns, read top to bottom:
A Mix / Decay / Size / Delay, B Knob 7 / 8 / 9 / 10, C Low / High / Level / Algorithm. Each live value window shows the
plugin's own text, which names what the knob does in the current algorithm ("Gravity Inverse 40%"). Under the pedal, the
twelve algorithms as keys.

0.2.2: the pedal, the deck and the keys lie on a butcher-block desk (tools/chassis/desk.png, tools/desk_wood.py) with
wood showing all round; the pedal is at 95 %.

No maker name, logo, product name or copied artwork anywhere.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>]
"""

import argparse
import json
import math
import os
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import face_geom as G  # noqa: E402
import gc_mark  # noqa: E402

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/sp_params.h (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Level", "Algorithm", "Mix", "Decay", "Size", "Delay", "Low", "High", "Knob 7", "Knob 8", "Knob 9", "Knob 10",
          "Freeze", "Active"]
P = {n: i for i, n in enumerate(PARAMS)}
ALGOS = ["Hall", "Room", "Plate", "Spring", "Dual", "Reverse", "ModEcho", "Abyss", "Mangle", "TremVerb", "Dynamic", "Shimmer"]
NALGO = len(ALGOS)
BOOLS = ["Freeze", "Active"]
DEFAULTS = {}                              # name -> (normalised default, display text), from params.json


def H(name):
    return "Parameter %d" % P[name]


def font(path, size):
    return ImageFont.truetype(path, int(round(size)))


def rgba(rgb, a=255):
    return tuple(rgb) + (a,)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))


def tracked(d, xy, text, fnt, fill, track=1.5, anchor="mm"):
    """Text with letter spacing. anchor 'mm' = centred on xy."""
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor[0] == "m" else (xy[0] - total if anchor[0] == "r" else xy[0])
    asc, desc = fnt.getmetrics()
    y = xy[1] - (asc + desc) / 2 + desc * 0.35 if anchor[1] == "m" else xy[1]
    for ch, w_ in zip(text, widths):
        d.text((x, y), ch, font=fnt, fill=fill)
        x += w_ + track
    return total


def downsample(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def metal(big, cx, cy, r, base=168, amp=70, lobes=2, rot=-35.0, spin=True, seed=1, tint=(1.0, 1.0, 1.02)):
    """Polished or spun metal disc (RGBA, big x big): brightness swings round the angle (the room reflected in it),
    a lit top-left, fine concentric spin lines."""
    yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
    dx, dy = xx - cx, yy - cy
    rr = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)
    b = base + amp * np.cos(lobes * (ang - math.radians(rot)))
    b += 22 * np.cos(ang - math.radians(-135))                         # top-left light
    if spin:
        rng = np.random.default_rng(seed)
        rings = rng.normal(0, 1, 4096).astype(np.float32)
        idx = np.clip((rr / max(r, 1) * 4000).astype(np.int32), 0, 4095)
        b += 7 * rings[idx]
    b = np.clip(b, 0, 255)
    rgb = np.stack([b * tint[0], b * tint[1], b * tint[2]], -1)
    a = np.clip((r - rr) * 1.5, 0, 1) * 255
    arr = np.concatenate([np.clip(rgb, 0, 255), a[..., None]], -1).astype(np.uint8)
    return Image.fromarray(arr, "RGBA")


# ------------------------------------------------------------------------------------------------------------------
# Palette: the pedal's own (black plate, grey chassis, white print, the display's red)
# ------------------------------------------------------------------------------------------------------------------
W, HT = 1280, 628
SS = 4
PS = 3
WHITE = (238, 238, 234)
DIM = (158, 160, 164)
RED = (255, 62, 38)                       # a lit display dot
RED_TEXT = (255, 96, 66)                  # live values: the display's red, lifted for contrast on the lens
RED_LINE = (176, 30, 22)
PLATE = (17, 17, 19)
CAST = (92, 94, 98)
KNOB_BASE, KNOB_LIT = (30, 30, 32), (112, 112, 118)
LAMP = {"Active": (255, 96, 40), "Freeze": (70, 255, 130)}

CHASSIS = os.path.join(HERE, "chassis")
with open(os.path.join(CHASSIS, "anchors.json"), encoding="utf-8") as _f:
    ANCH = json.load(_f)
FACE_S = 54                               # a face knob's film strip cell (pointer only): width
FACE_H = 51                               # and height (the two knob rows' cells must not overlap: desktop clicks)
FACE_UP = 22                              # the cap's centre is this far below the cell's top
ENC_S = 58

# The deck: a sheet on the desk, right of the pedal. Three Q-Link columns of four. Its left edge comes off the plate (the
# side jacks), so it follows the framing in render_pedal.py.
MARGIN, GAP = 26, 22                      # wood round the deck and keys; wood between pedal and deck


def _pedal_right():
    """The pedal's right-most solid pixel on the screen, read off the plate."""
    a = np.asarray(Image.open(os.path.join(CHASSIS, "pedal.png")).convert("RGBA"))[..., 3]
    return int(np.where((a > 200).any(axis=0))[0].max())


PX, PY = _pedal_right() + GAP, MARGIN
PW, PH = W - MARGIN - PX, HT - 2 * MARGIN
QPAD = 5
CELL_W, CELL_H = 198, 112
COL_PITCH = 216                           # Q-Link frames 208 wide, 8 apart
COL_X0 = PX + (PW - (2 * COL_PITCH + CELL_W + 2 * QPAD)) // 2 + QPAD     # the three frames centred in the deck
ROWS = tuple(PY + 90 + 118 * i for i in range(4))
D_KNOB = 60
NAME_Y = 70
VAL_Y, VAL_W, VAL_H = 82, 198, 30
# The algorithm keys: under the pedal
AX, AY = MARGIN, 390
AW, AH = PX - GAP - AX, HT - MARGIN - AY
KEY_W, KEY_H, KEY_GAP = 121, 50, 8
KEY_X0, KEY_Y0 = AX + (AW - (4 * KEY_W + 3 * KEY_GAP)) // 2, AY + 36

DECK_COLS = [("REVERB", ["Mix", "Decay", "Size", "Delay"]),
             ("CHARACTER", ["Knob 7", "Knob 8", "Knob 9", "Knob 10"]),
             ("TONE + OUTPUT", ["Low", "High", "Level", "Algorithm"])]
QCOLS = [c for _, c in DECK_COLS]
NAMES = {p: p.upper() for p in PARAMS}
NAMES["Level"] = "LEVEL  dB"
FACE_KNOBS = G.ROW1 + G.ROW2


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def to_img(rgb, alpha=None):
    a = np.clip(rgb, 0, 255).astype(np.uint8)
    if alpha is None:
        return Image.fromarray(a, "RGB")
    return Image.fromarray(np.dstack([a, (np.clip(alpha, 0, 1) * 255).astype(np.uint8)]), "RGBA")


class Print:
    """Everything printed on the deck, drawn at 3x and reduced."""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new("RGBA", (w * PS, h * PS), (255, 255, 255, 0))
        self.d = ImageDraw.Draw(self.im)

    def text(self, xy, s, size, fill=WHITE, track=1.0, anchor="mm", path=FONT_SEMI):
        return tracked(self.d, (xy[0] * PS, xy[1] * PS), s, font(path, size * PS), rgba(fill), track * PS, anchor) / PS

    def line(self, pts, width=2.0, fill=WHITE):
        self.d.line([(x * PS, y * PS) for x, y in pts], fill=rgba(fill), width=max(1, int(round(width * PS))))

    def rect(self, box, fill=WHITE, radius=0.0, outline=None, width=1.0):
        b = [v * PS for v in box]
        if outline is not None:
            self.d.rounded_rectangle(b, radius=radius * PS, outline=rgba(outline), width=max(1, int(round(width * PS))))
        else:
            self.d.rounded_rectangle(b, radius=radius * PS, fill=rgba(fill))

    def dot(self, x, y, r, fill=WHITE):
        self.d.ellipse([(x - r) * PS, (y - r) * PS, (x + r) * PS, (y + r) * PS], fill=rgba(fill))

    def flat(self):
        return downsample(self.im, self.w, self.h)


# ------------------------------------------------------------------------------------------------------------------
# Hardware drawn from above (the deck)
# ------------------------------------------------------------------------------------------------------------------
def knob_strip(size, base, lit, frames=127, sweep=300.0, pointer=(252, 252, 250)):
    """The deck's black knob from above, lit from the top left: a knurled skirt (a fine diamond knurl with bright ticks
    on the lit side), a bevel, a smooth top with a concentric sheen and a white line pointer. The family's deck knob
    (Chirpz / Howlz decks). Height map style: every pixel gets a shade from the light, then a colour from the shade."""
    big = size * SS
    c = big / 2
    R = big * 0.455
    yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
    dx, dy = xx - c, yy - c
    rr = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)
    rn = rr / R
    L = np.cos(ang - math.radians(-135))                       # +1 towards the light (top left)
    n_k = 54
    pat = 0.5 * (np.cos(n_k * ang + 24 * rn) + np.cos(n_k * ang - 24 * rn))
    lit_w = np.clip(L * 0.5 + 0.55, 0, 1.2)
    s_sk = 0.78 + 0.26 * L + 0.17 * pat * (0.55 + 0.45 * lit_w)
    s_sk += 0.34 * np.clip(pat - 0.50, 0, 1) * lit_w
    s_sk -= 0.30 * np.clip((rn - 0.93) / 0.07, 0, 1) * (1.15 - 0.6 * lit_w)
    t = np.clip(rn / 0.80, 0, 1)
    rng = np.random.default_rng(7)
    rings = rng.normal(0, 1, 2048).astype(np.float32)
    ridx = np.clip((rn * 2000).astype(np.int32), 0, 2047)
    s_top = 1.0 + 0.20 * L * t + 0.11 * np.cos(2 * (ang + math.radians(38))) * t ** 2 + 0.018 * rings[ridx]
    s_top += 0.018 * np.cos(rn * 60)
    bevel = np.clip((rn - 0.725) / 0.075, 0, 1)
    s_top += bevel * (0.46 * L - 0.04)
    shade = np.where(rn > 0.80, s_sk, s_top)
    shade = np.where(np.abs(rn - 0.80) < 0.012, 0.50, shade)
    base_a = np.array(base, np.float32)
    lit_a = np.array(lit, np.float32)
    dark_a = base_a * 0.18
    sh = shade[..., None]
    col = np.where(sh < 1.0, dark_a + (base_a - dark_a) * np.clip((sh - 0.2) / 0.8, 0, 1),
                   base_a + (lit_a - base_a) * np.clip((sh - 1.0) / 0.45, 0, 1))
    col += np.clip(sh - 1.45, 0, 1) * 160
    a = np.clip((R - rr) * 1.4, 0, 1) * 255
    body = Image.fromarray(np.concatenate([np.clip(col, 0, 255), a[..., None]], -1).astype(np.uint8), "RGBA")
    shadow = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse([c - R + big * 0.025, c - R + big * 0.06, c + R + big * 0.045, c + R + big * 0.085],
                                   fill=(0, 0, 0, 150))
    shadow = shadow.filter(ImageFilter.GaussianBlur(big * 0.03))
    ground = Image.alpha_composite(shadow, body)
    d0 = ImageDraw.Draw(ground)
    d0.ellipse([c - R, c - R, c + R, c + R], outline=tuple(int(v * 0.35) for v in base) + (200,), width=max(1, int(SS * 0.8)))
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        v = fi / (frames - 1)
        an = math.radians(-90 - sweep / 2 + sweep * v)
        im = ground.copy()
        ux, uy = math.cos(an), math.sin(an)
        px, py = -uy, ux
        half = big * 0.036

        def quad(r0, r1, hw, ox=0.0, oy=0.0):
            return [(c + ux * r0 + px * hw + ox, c + uy * r0 + py * hw + oy), (c + ux * r1 + px * hw + ox, c + uy * r1 + py * hw + oy),
                    (c + ux * r1 - px * hw + ox, c + uy * r1 - py * hw + oy), (c + ux * r0 - px * hw + ox, c + uy * r0 - py * hw + oy)]
        dd = ImageDraw.Draw(im)
        dd.polygon(quad(R * 0.02, R * 0.90, half + SS * 0.9, SS * 0.7, SS * 0.9), fill=tuple(int(v * 0.30) for v in base) + (150,))
        dd.polygon(quad(R * 0.02, R * 0.90, half), fill=tuple(pointer) + (255,))
        dd.line([(c + ux * R * 0.04 + px * half * 0.55, c + uy * R * 0.04 + py * half * 0.55),
                 (c + ux * R * 0.88 + px * half * 0.55, c + uy * R * 0.88 + py * half * 0.55)], fill=tuple(min(255, v + 30) for v in pointer) + (255,), width=max(1, SS // 2))
        strip.paste(downsample(im, size, size), (0, fi * size))
    return strip


def frame(img, k, frames):
    hh = img.height // frames
    return img.crop((0, k * hh, img.width, (k + 1) * hh))


def brushed(w, h, seed, base=PLATE, gain=1.0):
    """Black brushed aluminium, the pedal's top plate seen flat."""
    rng = np.random.default_rng(seed)
    lum = np.zeros((h, w), np.float32)
    for cell, amp in ((2, 2.6), (14, 2.0), (110, 1.6)):
        cols = w // cell + 3
        small = rng.normal(0, 1, (h, cols)).astype(np.float32)
        lum += amp * np.asarray(Image.fromarray(small, "F").resize((w, h), Image.BILINEAR, box=(1, 0, cols - 1, h)), np.float32)
    v = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    u = np.linspace(0, 1, w, dtype=np.float32)[None, :]
    sheen = 9.0 * np.exp(-((u - 0.30 - 0.25 * v) / 0.22) ** 2) - 5.0 * v           # a soft diagonal band of light
    arr = np.array(base, np.float32)[None, None, :] + ((lum * gain + sheen)[..., None] * np.array((1.0, 1.0, 1.06), np.float32))
    return np.clip(arr, 0, 255)


def panel(w, h, seed):
    """A deck panel in the pedal's own build: a grey cast frame round a black brushed plate."""
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    v = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
    rim = np.array(mix(CAST, (255, 255, 255), 0.10), np.float32) * (1 - v) + np.array(mix(CAST, (0, 0, 0), 0.42), np.float32) * v
    rim = np.broadcast_to(rim, (h, w, 3))
    m = Image.new("L", (w, h), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w - 1, h - 1], radius=15, fill=255)
    cast = to_img(rim).convert("RGBA")
    cast.putalpha(m)
    im.alpha_composite(cast)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=14, outline=rgba(mix(CAST, (255, 255, 255), 0.34), 255), width=1)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=15, outline=(10, 10, 11, 255), width=1)
    inset = 7
    pm = Image.new("L", (w, h), 0)
    ImageDraw.Draw(pm).rounded_rectangle([inset, inset, w - 1 - inset, h - 1 - inset], radius=9, fill=255)
    pl = to_img(brushed(w, h, seed)).convert("RGBA")
    pl.putalpha(pm)
    im.alpha_composite(pl)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([inset, inset, w - 1 - inset, h - 1 - inset], radius=9, outline=(0, 0, 0, 255), width=1)
    d.rounded_rectangle([inset + 1, inset + 1, w - 2 - inset, h - 2 - inset], radius=8, outline=(52, 52, 56, 255), width=1)
    return im


def value_slot(w, h):
    """The window a live value sits in: a strip of the display's smoked lens, a red hairline over it."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=4 * SS, fill=(9, 4, 4, 255), outline=(58, 58, 62, 255), width=SS)
    d.line([(5 * SS, 2 * SS), (w * SS - 5 * SS, 2 * SS)], fill=(0, 0, 0, 220), width=SS * 2)
    d.line([(6 * SS, h * SS - 2 * SS), (w * SS - 6 * SS, h * SS - 2 * SS)], fill=(120, 122, 128, 110), width=SS)
    return downsample(big, w, h)


# ------------------------------------------------------------------------------------------------------------------
# Live parts on the rendered pedal (positions from tools/chassis/anchors.json)
# ------------------------------------------------------------------------------------------------------------------
def face_origin(name):
    """Top left of a face knob's film strip cell on the screen."""
    c = ANCH["knobs"][name]["c"]
    return int(round(c[0] - FACE_S / 2.0)), int(round(c[1] - FACE_UP))


def face_pointer_strip(name, frames=127, sweep=300.0):
    """The white line on a rendered knob's cap. The cap's plane comes from projected points, so the line turns in the
    plate's own perspective. (No continuation down the knob's side: at this size it read as a hook.)"""
    a_ = ANCH["knobs"][name]
    c = np.array(a_["c"])
    ex, ey, ez = np.array(a_["ex"]) - c, np.array(a_["ey"]) - c, np.array(a_["ez"]) - c
    ox, oy = face_origin(name)
    strip = Image.new("RGBA", (FACE_S, FACE_H * frames), (0, 0, 0, 0))
    white = (250, 250, 246, 255)

    def px(rho, ang, drop=0.0):
        v = c + ex * (rho * math.sin(ang)) + ey * (rho * math.cos(ang)) + ez * drop
        return ((v[0] - ox) * SS, (v[1] - oy) * SS)

    wd = 2.7 * SS
    for fi in range(frames):
        ang = math.radians(-sweep / 2 + sweep * fi / (frames - 1))
        im = Image.new("RGBA", (FACE_S * SS, FACE_H * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        top = [px(0.12, ang), px(0.80, ang)]
        d.line(top, fill=white, width=int(wd))
        for q in top:
            d.ellipse([q[0] - wd / 2, q[1] - wd / 2, q[0] + wd / 2, q[1] + wd / 2], fill=white)
        strip.paste(downsample(im, FACE_S, FACE_H), (0, fi * FACE_H))
    return strip


def enc_origin():
    c = ANCH["encoder"]["c"]
    return int(round(c[0] - ENC_S / 2.0)), int(round(c[1] - ENC_S / 2.0 + 2))


def encoder_strip():
    """The encoder has no pointer: a small white dot in its cup steps round, one place per algorithm."""
    a_ = ANCH["encoder"]
    c = np.array(a_["c"])
    ex, ey = np.array(a_["ex"]) - c, np.array(a_["ey"]) - c
    ox, oy = enc_origin()
    strip = Image.new("RGBA", (ENC_S, ENC_S * NALGO), (0, 0, 0, 0))
    for k in range(NALGO):
        ang = math.radians(-165 + 330.0 * k / (NALGO - 1))
        im = Image.new("RGBA", (ENC_S * SS, ENC_S * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        v = c + ex * (0.44 * math.sin(ang)) + ey * (0.44 * math.cos(ang))
        x, y = (v[0] - ox) * SS, (v[1] - oy) * SS
        r = 2.5 * SS
        d.ellipse([x - r, y - r * 0.92, x + r, y + r * 0.92], fill=(250, 250, 246, 255))
        strip.paste(downsample(im, ENC_S, ENC_S), (0, k * ENC_S))
    return strip


def lamp_box(name):
    """The lamp's cell: its lens, a little room for the glow that led_glow.py adds."""
    L = ANCH["leds"][name]
    r = math.hypot(L["ex"][0] - L["c"][0], L["ex"][1] - L["c"][1])
    n = int(math.ceil(r * 2.0)) + 6
    return int(round(L["c"][0] - n / 2.0)), int(round(L["c"][1] - n / 2.0)), n, n, r


def lamp_strip(name):
    """Two frames: dark (nothing drawn, the plate's own lens shows) and lit (the lens glows)."""
    x, y, n, _, r = lamp_box(name)
    col = LAMP[name]
    big = n * SS
    c = big / 2
    lit = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    d = ImageDraw.Draw(lit)
    rr = r * SS * 1.06
    d.ellipse([c - rr, c - rr, c + rr, c + rr], fill=rgba(col))
    d.ellipse([c - rr * 0.62, c - rr * 0.62, c + rr * 0.62, c + rr * 0.62], fill=rgba(mix(col, (255, 255, 255), 0.55)))
    d.ellipse([c - rr * 0.60, c - rr * 0.78, c - rr * 0.05, c - rr * 0.30], fill=(255, 255, 255, 170))
    strip = Image.new("RGBA", (n, n * 2), (0, 0, 0, 0))
    strip.paste(downsample(lit, n, n), (0, n))
    return strip


def fs_box(name):
    f = ANCH["footswitch"][name]
    x0, x1 = int(f["left"][0]) - 5, int(f["right"][0]) + 6
    y0, y1 = int(f["top"][1]) - 4, int(f["bottom"][1]) + 6
    return x0, y0, x1 - x0, y1 - y0


# ------------------------------------------------------------------------------------------------------------------
# The display: a 12-character dot matrix behind the smoked lens, slanted like the pedal's
# ------------------------------------------------------------------------------------------------------------------
GLYPHS = {
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "B": ("11110", "10001", "10001", "11110", "10001", "10001", "11110"),
    "C": ("01110", "10001", "10000", "10000", "10000", "10001", "01110"),
    "D": ("11110", "10001", "10001", "10001", "10001", "10001", "11110"),
    "E": ("11111", "10000", "10000", "11110", "10000", "10000", "11111"),
    "G": ("01110", "10001", "10000", "10111", "10001", "10001", "01111"),
    "H": ("10001", "10001", "10001", "11111", "10001", "10001", "10001"),
    "I": ("01110", "00100", "00100", "00100", "00100", "00100", "01110"),
    "L": ("10000", "10000", "10000", "10000", "10000", "10000", "11111"),
    "M": ("10001", "11011", "10101", "10101", "10001", "10001", "10001"),
    "N": ("10001", "11001", "10101", "10011", "10001", "10001", "10001"),
    "O": ("01110", "10001", "10001", "10001", "10001", "10001", "01110"),
    "P": ("11110", "10001", "10001", "11110", "10000", "10000", "10000"),
    "R": ("11110", "10001", "10001", "11110", "10100", "10010", "10001"),
    "S": ("01111", "10000", "10000", "01110", "00001", "00001", "11110"),
    "T": ("11111", "00100", "00100", "00100", "00100", "00100", "00100"),
    "U": ("10001", "10001", "10001", "10001", "10001", "10001", "01110"),
    "V": ("10001", "10001", "10001", "10001", "10001", "01010", "00100"),
    "Y": ("10001", "10001", "01010", "00100", "00100", "00100", "00100"),
}
DS = 4.0                                   # flat display canvas: pixels per face unit
DOT_PX, DOT_PY = 6.9, 8.3                  # dot pitch across and down, face units (the pedal's characters are tall)
DOT_RX, DOT_RY = 2.75, 3.35
SLANT = 0.26                               # dots lean right by this much of a pitch per row above the baseline


def _homography(src, dst):
    """3 x 3 matrix taking src points to dst points (four pairs)."""
    a, b = [], []
    for (x, y), (u, v) in zip(src, dst):
        a.append([x, y, 1, 0, 0, 0, -u * x, -u * y])
        a.append([0, 0, 0, x, y, 1, -v * x, -v * y])
        b += [u, v]
    h = np.linalg.solve(np.array(a, np.float64), np.array(b, np.float64))
    return np.append(h, 1.0).reshape(3, 3)


def disp_box():
    q = ANCH["display"]["lens"]
    x0, y0 = int(math.floor(min(p[0] for p in q))), int(math.floor(min(p[1] for p in q)))
    x1, y1 = int(math.ceil(max(p[0] for p in q))), int(math.ceil(max(p[1] for p in q)))
    return x0, y0, x1 - x0, y1 - y0


def dot_centres(text=None):
    """Flat-canvas centres of the display's dots: every dot (text None) or the lit ones of a word."""
    d0 = G.DISP
    cols = G.DISP_CHARS * 6 - 1
    left = ((d0[0] + d0[2]) / 2.0 - (cols - 1) * DOT_PX / 2.0 - d0[0])
    top = ((d0[1] + d0[3]) / 2.0 - 3 * DOT_PY - d0[1])
    pts = []
    if text is None:
        cells = [(ch, r, c) for ch in range(G.DISP_CHARS) for r in range(7) for c in range(5)]
    else:
        text = text.upper()
        start = (G.DISP_CHARS - len(text)) // 2
        cells = [(start + i, r, c) for i, ch in enumerate(text) for r in range(7) for c in range(5) if GLYPHS[ch][r][c] == "1"]
    for ch, r, c in cells:
        x = left + (ch * 6 + c) * DOT_PX + (3 - r) * SLANT * DOT_PX
        y = top + r * DOT_PY
        pts.append((x * DS, y * DS))
    return pts


def warp_display(flat):
    """Lay a flat display canvas (lens rectangle at DS px per unit) onto the lens as the plate shows it."""
    x0, y0, w, h = disp_box()
    d0 = G.DISP
    fw, fh = (d0[2] - d0[0]) * DS, (d0[3] - d0[1]) * DS
    k = 3
    dst = [((p[0] - x0) * k, (p[1] - y0) * k) for p in ANCH["display"]["lens"]]
    hm = _homography(dst, [(0, 0), (fw, 0), (fw, fh), (0, fh)])                      # output pixel -> flat pixel
    co = (hm / hm[2, 2]).reshape(9)[:8]
    out = flat.transform((w * k, h * k), Image.PERSPECTIVE, tuple(co), Image.BICUBIC)
    return downsample(out, w, h)


def display_layer(text):
    """One word on the display: red dots with a hot core and a soft bloom, transparent elsewhere."""
    d0 = G.DISP
    size = (int((d0[2] - d0[0]) * DS), int((d0[3] - d0[1]) * DS))
    core = Image.new("RGBA", size, (0, 0, 0, 0))
    d = ImageDraw.Draw(core)
    rx, ry = DOT_RX * DS, DOT_RY * DS
    for x, y in dot_centres(text):
        d.ellipse([x - rx, y - ry, x + rx, y + ry], fill=rgba(RED))
        d.ellipse([x - rx * 0.52, y - ry * 0.52, x + rx * 0.52, y + ry * 0.52], fill=rgba(mix(RED, (255, 230, 200), 0.50)))
    bloom = core.filter(ImageFilter.GaussianBlur(DS * 4.2))
    bloom.putalpha(bloom.getchannel("A").point(lambda a: min(255, int(a * 1.5))))
    halo = core.filter(ImageFilter.GaussianBlur(DS * 14))
    halo.putalpha(halo.getchannel("A").point(lambda a: min(255, int(a * 1.25))))
    lay = Image.alpha_composite(Image.alpha_composite(halo, bloom), core)
    return warp_display(lay)


def display_dark():
    """The unlit matrix, just visible through the lens (baked into the page)."""
    d0 = G.DISP
    size = (int((d0[2] - d0[0]) * DS), int((d0[3] - d0[1]) * DS))
    lay = Image.new("RGBA", size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    rx, ry = DOT_RX * DS * 0.92, DOT_RY * DS * 0.92
    for x, y in dot_centres():
        d.ellipse([x - rx, y - ry, x + rx, y + ry], fill=(70, 13, 10, 78))
    return warp_display(lay)


def display_strip():
    x0, y0, w, h = disp_box()
    strip = Image.new("RGBA", (w, h * NALGO), (0, 0, 0, 0))
    for k, name in enumerate(ALGOS):
        strip.paste(display_layer(name), (0, k * h))
    return strip


# ------------------------------------------------------------------------------------------------------------------
# The algorithm keys
# ------------------------------------------------------------------------------------------------------------------
def key_pos(k):
    return KEY_X0 + (k % 4) * (KEY_W + KEY_GAP), KEY_Y0 + (k // 4) * (KEY_H + KEY_GAP)


def key_img(name, on):
    """A black key with a red lamp bar; lit, the bar and the name glow like the display."""
    w, h = KEY_W, KEY_H
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([SS, SS * 2, w * SS - SS, h * SS - 1], radius=8 * SS, fill=(0, 0, 0, 150))                 # seat
    top, bot = ((50, 50, 54), (27, 27, 30)) if not on else ((58, 44, 44), (30, 23, 24))
    body = Image.new("RGBA", big.size, (0, 0, 0, 0))
    grad = np.linspace(0, 1, h * SS, dtype=np.float32)[:, None, None]
    arr = np.array(top, np.float32) * (1 - grad) + np.array(bot, np.float32) * grad
    gi = to_img(np.broadcast_to(arr, (h * SS, w * SS, 3))).convert("RGBA")
    m = Image.new("L", big.size, 0)
    ImageDraw.Draw(m).rounded_rectangle([SS * 2, SS * 2, w * SS - SS * 2, h * SS - SS * 4], radius=7 * SS, fill=255)
    gi.putalpha(m)
    body.alpha_composite(gi)
    big.alpha_composite(body)
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([SS * 2, SS * 2, w * SS - SS * 2, h * SS - SS * 4], radius=7 * SS, outline=(86, 86, 92, 255) if not on else (150, 60, 50, 255), width=SS)
    d.line([(9 * SS, SS * 3.5), (w * SS - 9 * SS, SS * 3.5)], fill=(255, 255, 255, 40), width=SS)
    # the lamp bar
    bx0, bx1, by = 14 * SS, 20 * SS, (h * SS - SS * 2) / 2
    if on:
        glow = Image.new("RGBA", big.size, (0, 0, 0, 0))
        ImageDraw.Draw(glow).rounded_rectangle([bx0 - 5 * SS, by - 16 * SS, bx1 + 5 * SS, by + 16 * SS], radius=6 * SS, fill=rgba(RED, 150))
        big.alpha_composite(glow.filter(ImageFilter.GaussianBlur(SS * 4)))
        d = ImageDraw.Draw(big)
        d.rounded_rectangle([bx0, by - 11 * SS, bx1, by + 11 * SS], radius=3 * SS, fill=rgba(mix(RED, (255, 220, 190), 0.35)))
    else:
        d.rounded_rectangle([bx0, by - 11 * SS, bx1, by + 11 * SS], radius=3 * SS, fill=(70, 16, 12, 255), outline=(20, 6, 5, 255), width=SS // 2)
    im = downsample(big, w, h)
    p = Print(w, h)
    p.text((w / 2 + 11, (h - 2) / 2), name.upper(), 19, WHITE if on else (196, 197, 200), track=0.6, path=FONT_SEMI)
    im.alpha_composite(p.flat())
    return im


# ------------------------------------------------------------------------------------------------------------------
# Layout table: every live control, shared by TUI.json and the previews
# ------------------------------------------------------------------------------------------------------------------
def col_x(c):
    return COL_X0 + c * COL_PITCH


def face_widgets():
    wg = []
    x, y, w, h = disp_box()
    wg.append(dict(kind="display", param="Algorithm", x=x, y=y, cw=w, ch=h, strip="display.png", frames=NALGO))
    for p in FACE_KNOBS:
        x, y = face_origin(p)
        wg.append(dict(kind="face", param=p, x=x, y=y, cw=FACE_S, ch=FACE_H, strip="face_%s.png" % p.lower().replace(" ", "")))
    x, y = enc_origin()
    wg.append(dict(kind="encoder", param="Algorithm", x=x, y=y, cw=ENC_S, ch=ENC_S, strip="face_encoder.png"))
    for p in ("Active", "Freeze"):
        x, y, w, h, _ = lamp_box(p)
        wg.append(dict(kind="lamp", param=p, x=x, y=y, cw=w, ch=h, strip="led_%s.png" % p.lower(), frames=2))
    for p in ("Active", "Freeze"):
        x, y, w, h = fs_box(p)
        wg.append(dict(kind="stomp", param=p, x=x, y=y, cw=w, ch=h))
    x, y, w, h = fs_box("Next")
    for k in range(NALGO):                                    # NEXT: shown for algorithm k, it picks algorithm k + 1
        wg.append(dict(kind="next", param="Algorithm", x=x, y=y, cw=w, ch=h, step=k))
    return wg


def key_widgets():
    wg = []
    for k, name in enumerate(ALGOS):
        x, y = key_pos(k)
        wg.append(dict(kind="key", param="Algorithm", x=x, y=y, cw=KEY_W, ch=KEY_H, step=k,
                       on="key_%s_on.png" % name.lower(), off="key_%s_off.png" % name.lower()))
    return wg


def deck_widgets():
    wg = []
    for c, params in enumerate(QCOLS):
        for r, p in enumerate(params):
            wg.append(dict(kind="knob", param=p, x=col_x(c), y=ROWS[r], cw=CELL_W, ch=CELL_H, kx=(CELL_W - D_KNOB) // 2, ky=0,
                           size=D_KNOB, strip="knob_deck.png", col=c))
    return wg


def qrects():
    rects = []
    deck = deck_widgets()
    for c in range(len(QCOLS)):
        boxes = [(wd["x"], wd["y"], wd["cw"], wd["ch"]) for wd in deck if wd["col"] == c]
        l = min(b[0] for b in boxes) - QPAD
        t = min(b[1] for b in boxes) - QPAD
        r = max(b[0] + b[2] for b in boxes) + QPAD
        btm = max(b[1] + b[3] for b in boxes) + QPAD
        rects.append("%d %d %d %d" % (l, t, r - l, btm - t))
    return rects


# ------------------------------------------------------------------------------------------------------------------
# The page
# ------------------------------------------------------------------------------------------------------------------
MAP_W, MAP_H = 50, 30


def minimap(p, x, y, lit):
    """A thumbnail of the pedal's top: which of its knobs this column turns (red), the rest dim."""
    p.rect([x, y, x + MAP_W, y + MAP_H], radius=4, outline=(120, 122, 128), width=1.0)
    sx, sy = MAP_W / float(G.FW), MAP_H / float(G.FH)
    d0 = G.DISP
    p.rect([x + d0[0] * sx + 1, y + d0[1] * sy, x + d0[2] * sx - 1, y + d0[3] * sy], fill=(70, 20, 16), radius=0.5)
    spots = dict(G.KNOBS)
    spots["Algorithm"] = G.ENCODER
    for name, (u, v) in spots.items():
        on = name in lit
        p.dot(x + u * sx, y + v * sy + 0.5, 2.3 if on else 1.5, RED if on else (112, 114, 120))
    for u, v in G.FS.values():
        p.dot(x + u * sx, y + v * sy - 0.5, 1.5, (112, 114, 120))


def desk_bg():
    """Behind everything: the butcher-block desk, lit like the pedal (render_pedal.py --desk)."""
    im = Image.open(os.path.join(CHASSIS, "desk.png")).convert("RGBA")
    if im.size != (W, HT):
        raise ValueError("tools/chassis/desk.png must be %dx%d" % (W, HT))
    return im


def lay_panel(im, pan, x, y):
    """A panel lying on the desk: a tight contact shadow and a wider soft one, thrown right and down like the pedal's
    (the key light is up and to the left)."""
    a = pan.getchannel("A")
    for dx, dy, blur, alpha in ((2, 3, 2.5, 150), (7, 10, 13, 115)):
        sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
        sh.paste((18, 10, 4, alpha), (x + dx, y + dy), a)
        im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(blur)))
    im.alpha_composite(pan, (x, y))


def draw_page():
    plate = Image.open(os.path.join(CHASSIS, "pedal.png")).convert("RGBA")
    if plate.size != (W, HT):
        raise ValueError("tools/chassis/pedal.png must be %dx%d" % (W, HT))
    im = desk_bg()
    im.alpha_composite(plate)
    x, y, _, _ = disp_box()
    im.alpha_composite(display_dark(), (x, y))

    for (px_, py_, pw_, ph_, seed) in ((PX, PY, PW, PH, 9), (AX, AY, AW, AH, 23)):
        lay_panel(im, panel(pw_, ph_, seed), px_, py_)

    p = Print(W, HT)
    # deck header
    left, right = col_x(0) - QPAD + 2, col_x(2) + CELL_W + QPAD - 2
    p.text((left, PY + 28), "CONTROL DECK", 25, WHITE, track=2.6, anchor="lm")
    p.text((right, PY + 30), "Q-LINK COLUMNS", 15, DIM, track=1.8, anchor="rm")
    p.line([(left, PY + 45), (right, PY + 45)], width=1.6, fill=RED_LINE)
    for c, (title, params) in enumerate(DECK_COLS):
        x0 = col_x(c) - QPAD
        p.text((x0 + 4, PY + 67), title, 16, RED_TEXT, track=1.8, anchor="lm")
        minimap(p, x0 + CELL_W + 2 * QPAD - MAP_W - 2, PY + 51, set(params))
    for wd in deck_widgets():
        im.alpha_composite(value_slot(VAL_W, VAL_H), (wd["x"] + (CELL_W - VAL_W) // 2, wd["y"] + VAL_Y))
        p.text((wd["x"] + CELL_W / 2, wd["y"] + NAME_Y), NAMES[wd["param"]], 15.5, WHITE, track=1.9)
    # algorithm keys
    p.text((AX + 19, AY + 20), "ALGORITHM", 20, WHITE, track=2.4, anchor="lm")
    p.text((AX + AW - 19, AY + 21), "NEXT ON THE PEDAL STEPS THROUGH THEM", 15, DIM, track=1.0, anchor="rm")
    im.alpha_composite(p.flat())
    return im


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
FONT_NAME = "Titillium Web"


def label(kind, colour, height, just="horizontallyCentred verticallyCentred", style="SemiBold", text=None, handle="Data"):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", FONT_NAME), ("style", style), ("height", float(height)))),
                               ("colour", colour), ("justification", just), ("case", "Original"))),
             ("type", kind), ("handleName", handle)]
    if text is not None:
        pairs.append(("text", text))
    return Obj(pairs)


def focus_child(w, h, accent=(255, 255, 255)):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", argb(accent)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def acts(overlay="knob overlay"):
    return [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", overlay),
            action("Enter Pressed", "Show Overlay", "Data", overlay)]


def deck_cell_def(wd):
    w, h = wd["cw"], wd["ch"]
    children = [focus_child(w, h),
                entry("knob", "Knob", knob_filmstrip_data(wd["strip"], 127), "%d %d %d %d" % (wd["kx"], wd["ky"], wd["size"], wd["size"]),
                      "No", "Show", "Always"),
                entry("value", "Label", label("Value", argb(RED_TEXT), 22.0), "%d %d %d %d" % ((w - VAL_W) // 2, VAL_Y, VAL_W, VAL_H),
                      "No", "Show", "Always")]
    return component_definition(acts(), children, "00000000")


def face_def(wd, frames):
    """A live knob on the pedal itself: the pointer film strip only (its value shows on the deck)."""
    w, h = wd["cw"], wd["ch"]
    children = [focus_child(w, h),
                entry("knob", "Knob", knob_filmstrip_data(wd["strip"], frames), "0 0 %d %d" % (w, h), "No", "Show", "Always")]
    return component_definition(acts(), children, "00000000")


def strip_image(wd):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", wd["strip"]),
               ("numFrames", wd["frames"]), ("handleName", "Data"))


def children_for(widgets, cell_defs):
    ch = []
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        remap = [("Data", H(p))]
        bounds = "%d %d %d %d" % (wd["x"], wd["y"], wd["cw"], wd["ch"])
        if k in ("display", "lamp"):
            ch.append(entry("%s %s" % (p, k), "Image", strip_image(wd), bounds, "No", "Hide", "Always", remap=remap))
        elif k == "stomp":
            ch.append(entry("%s footswitch" % p, "Button", button_data("hit_area.png", "hit_area.png", 1, 1), bounds, "No", "Hide", "Always",
                            remap=remap))
        elif k == "next":
            ch.append(entry("Next %d" % wd["step"], "Button", button_data("hit_area.png", "hit_area.png", (wd["step"] + 1) % NALGO, NALGO),
                            bounds, "No", "Hide", "Always", remap=remap,
                            invalidating=["IndexedEnabling/%d/%d/%s" % (wd["step"], NALGO, H(p))]))
        elif k == "key":
            ch.append(entry("Algorithm key %s" % ALGOS[wd["step"]], "Button", button_data(wd["on"], wd["off"], wd["step"], NALGO), bounds,
                            "No", "Hide", "Always", remap=remap))
        else:
            name = {"face": "face_%s" % wd["strip"].split(".")[0], "encoder": "face_encoder", "knob": "deck_cell"}[k]
            if name not in cell_defs:
                cell_defs[name] = deck_cell_def(wd) if k == "knob" else face_def(wd, NALGO if k == "encoder" else 127)
            ch.append(entry(p + ("" if k == "knob" else " pedal"), name, obj(("version", 1), ("handleName", "Data")),
                            bounds, "Yes", "Hide", "Always", remap=remap))
    return ch


def all_widgets():
    return face_widgets() + key_widgets() + deck_widgets()


def build_tui():
    cell_defs = {}
    bgc = "ff5e4330"
    ch = children_for(all_widgets(), cell_defs)
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], ch, bgc, bg_image="bg_pedal.png")),
                ("qlinkBoundsData", qrects()))]
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    replacements = [obj(("key", H("Algorithm")), ("value", list(ALGOS)))]
    for n in BOOLS:
        replacements.append(obj(("key", H(n)), ("value", ["Off", "On"])))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


def build_qlinks():
    def qmap_cols(cols):
        """Column c of the 4 x 4 grid, read top to bottom (Q-Links 13, 9, 5, 1 for the first)."""
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap_cols(QCOLS)))]
    prog = qmap_cols(QCOLS + [["Freeze", "Active"]])
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", prog))


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        for i, (a, b) in enumerate(zip(names, PARAMS)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(PARAMS)))
    for p in params:
        if p["name"] == "Algorithm" and list(p.get("choices") or []) != ALGOS:
            sys.exit("make_skin: the Algorithm choices in params.json differ from the skin's list")
        DEFAULTS[p["name"]] = (float(p.get("default", 0.0)), str(p.get("display", "")), str(p.get("label", "")))


# ------------------------------------------------------------------------------------------------------------------
# Previews: the defaults the plugin reports (or one algorithm, to see every display frame)
# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, widgets, assets, rects=(), algo=None, demo=None):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    vf = font(FONT_SEMI, 22)
    demo = demo or {}

    def norm(p):
        if p == "Algorithm" and algo is not None:
            return algo / float(NALGO - 1)
        return demo.get(p, (DEFAULTS[p][0],))[0]

    def text(p):
        if p == "Algorithm" and algo is not None:
            return ALGOS[algo]
        if p in demo:
            return demo[p][1]
        v, disp, unit = DEFAULTS[p]
        return disp                                         # the MPC shows the display text, without the unit label

    a_now = int(round(norm("Algorithm") * (NALGO - 1)))
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        if k == "display":
            im.alpha_composite(frame(assets[wd["strip"]], a_now, NALGO), (wd["x"], wd["y"]))
        elif k == "face":
            im.alpha_composite(frame(assets[wd["strip"]], int(round(norm(p) * 126)), 127), (wd["x"], wd["y"]))
        elif k == "encoder":
            im.alpha_composite(frame(assets[wd["strip"]], a_now, NALGO), (wd["x"], wd["y"]))
        elif k == "lamp":
            im.alpha_composite(frame(assets[wd["strip"]], int(norm(p) >= 0.5), 2), (wd["x"], wd["y"]))
        elif k == "key":
            im.alpha_composite(assets[wd["on"] if wd["step"] == a_now else wd["off"]], (wd["x"], wd["y"]))
        elif k == "knob":
            im.alpha_composite(frame(assets[wd["strip"]], int(round(norm(p) * 126)), 127), (wd["x"] + wd["kx"], wd["y"] + wd["ky"]))
            tracked(d, (wd["x"] + wd["cw"] / 2.0, wd["y"] + VAL_Y + VAL_H / 2.0), text(p), vf, rgba(RED_TEXT), track=0.2)
    for qr in rects:
        x, y, w, h = map(int, qr.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


ABYSS_DEMO = {"Mix": (0.5, "Mix 50%"), "Decay": (0.0, "Gravity Inverse 100%"), "Size": (0.7, "Size 70%"), "Delay": (0.1, "PreDly 52 ms"),
              "Low": (0.5, "Low +0.0 dB"), "High": (0.5, "High +0.0 dB"), "Knob 7": (0.4, "MDepth 40%"), "Knob 8": (0.3, "M Rate 2.80 Hz"),
              "Knob 9": (0.4, "Fdbk 40%"), "Knob 10": (0.3, "Reson 30%"), "Freeze": (1.0, "On"), "Active": (1.0, "On")}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    a = ap.parse_args()
    check_params(a.params)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    for p in FACE_KNOBS:
        save("face_%s.png" % p.lower().replace(" ", ""), face_pointer_strip(p))
    save("face_encoder.png", encoder_strip())
    save("display.png", display_strip())
    for p in ("Active", "Freeze"):
        save("led_%s.png" % p.lower(), lamp_strip(p))
    save("hit_area.png", Image.new("RGBA", (8, 8), (0, 0, 0, 0)))
    save("knob_deck.png", knob_strip(D_KNOB, KNOB_BASE, KNOB_LIT))
    for name in ALGOS:
        save("key_%s_on.png" % name.lower(), key_img(name, True))
        save("key_%s_off.png" % name.lower(), key_img(name, False))
    bg = draw_page()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_tui()) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        wg = all_widgets()
        render_preview(bg, wg, assets, qrects()).convert("RGB").save(os.path.join(a.preview, "Spacez - PEDAL.png"))
        render_preview(bg, wg, assets).convert("RGB").save(os.path.join(a.preview, "Spacez - PEDAL (clean).png"))
        render_preview(bg, wg, assets, algo=7, demo=ABYSS_DEMO).convert("RGB").save(os.path.join(a.preview, "Spacez - PEDAL (Abyss, frozen).png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
