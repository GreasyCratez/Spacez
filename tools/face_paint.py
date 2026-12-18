#!/usr/bin/env python3
"""Spacez: paints the pedal's flat top print, tools/chassis/face.png (+ face_metal.png), for the 3D bake.

    python tools/face_paint.py            then: blender -b -P tools/render_pedal.py [-- --draft]

The print is the black brushed-aluminium top plate with everything silk-screened on it: the knob names and the white
scale arcs, the red hairline over the display, the footswitch legends, the Greasy.wtf mark where a maker's logo would
sit, and the wordmark. face_metal.png says where the bare metal shows (white) and where there is ink (black), so the
render can make the ink matt and the plate metallic. All drawn from code, fixed seeds, nothing copied or traced.
Positions come from face_geom.py (shared with the Blender script, so print and hardware cannot drift apart).
"""
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import face_geom as G
import gc_mark

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "chassis")
PX = 4                                                    # pixels per face unit
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_MONT = os.path.join(HERE, "fonts", "Montserrat-VF.ttf")

PLATE = (15, 15, 17)                                      # black anodised aluminium
WHITE = (238, 238, 234)
GREY = (150, 152, 156)
RED_LINE = (150, 22, 16)


def font(path, units):
    return ImageFont.truetype(path, int(round(units * PX)))


def mont(units, weight):
    f = ImageFont.truetype(FONT_MONT, int(round(units * PX)))
    f.set_variation_by_name(weight)
    return f


def brushed(w, h, seed=11):
    """Fine horizontal brushing: long streaks of slightly different black, plus a soft sheen band."""
    rng = np.random.default_rng(seed)
    lum = np.zeros((h, w), np.float32)
    for cell, amp in ((6, 3.2), (48, 2.2), (400, 1.4)):
        cols = w // cell + 3
        small = rng.normal(0, 1, (h, cols)).astype(np.float32)
        im = Image.fromarray(small, "F").resize((w, h), Image.BILINEAR, box=(1, 0, cols - 1, h))
        lum += amp * np.asarray(im, np.float32)
    lum += rng.normal(0, 1.1, (h, w)).astype(np.float32)
    base = np.array(PLATE, np.float32)
    arr = base[None, None, :] + lum[..., None] * np.array((1.0, 1.0, 1.06), np.float32)[None, None, :]
    return np.clip(arr, 0, 255).astype(np.uint8)


class Ink:
    """White (or coloured) silk-screen, drawn opaque on its own layer; the layer's alpha is the ink mask."""

    def __init__(self, w, h):
        self.im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)

    def text(self, u, v, s, fnt, fill=WHITE, anchor="mm", track=0.0):
        d = self.d
        if not track:
            d.text((u * PX, v * PX), s, font=fnt, fill=fill + (255,), anchor=anchor)
            return d.textlength(s, font=fnt) / PX
        widths = [d.textlength(ch, font=fnt) for ch in s]
        total = sum(widths) + track * PX * (len(s) - 1)
        x = u * PX - (total / 2 if anchor[0] == "m" else (total if anchor[0] == "r" else 0))
        for ch, w_ in zip(s, widths):
            d.text((x, v * PX), ch, font=fnt, fill=fill + (255,), anchor="l" + anchor[1])
            x += w_ + track * PX
        return total / PX

    def line(self, pts, width, fill=WHITE):
        self.d.line([(x * PX, y * PX) for x, y in pts], fill=fill + (255,), width=max(1, int(round(width * PX))), joint="curve")

    def arc(self, u, v, r, a0, a1, width, fill=WHITE):
        w = width * PX
        ro = r * PX + w / 2
        self.d.arc([u * PX - ro, v * PX - ro, u * PX + ro, v * PX + ro], a0, a1, fill=fill + (255,), width=int(round(w)))
        for a in (a0, a1):                                # round ends
            t = math.radians(a)
            cx, cy = u * PX + r * PX * math.cos(t), v * PX + r * PX * math.sin(t)
            self.d.ellipse([cx - w / 2, cy - w / 2, cx + w / 2, cy + w / 2], fill=fill + (255,))

    def poly(self, pts, fill=WHITE):
        self.d.polygon([(x * PX, y * PX) for x, y in pts], fill=fill + (255,))

    def ellipse(self, box, fill=WHITE):
        self.d.ellipse([c * PX for c in box], fill=fill + (255,))


def wordmark(ink, cu, cv, cap):
    """SPACEZ in thin, widely spaced capitals; the A has no crossbar: a little ringed record-planet floats in it."""
    size = cap / 0.70
    fnt = mont(size, "Regular")
    stroke = size * 0.092
    letters = ["S", "P", "A", "C", "E", "Z"]
    track = cap * 0.17
    widths = [ink.d.textlength(ch, font=fnt) / PX for ch in letters]
    widths[2] = cap * 0.86                                # our own A
    total = sum(widths) + track * (len(letters) - 1)
    x = cu - total / 2
    top, base = cv - cap / 2, cv + cap / 2
    for ch, w_ in zip(letters, widths):
        if ch == "A":
            ax = x + w_ / 2
            ink.line([(x + stroke * 0.5, base), (ax, top + stroke * 0.2), (x + w_ - stroke * 0.5, base)], stroke)
            # the record-planet: a disc with a spindle hole and a tilted orbit ring
            py = base - cap * 0.30
            r = cap * 0.15
            lay = Image.new("RGBA", ink.im.size, (0, 0, 0, 0))
            ld = ImageDraw.Draw(lay)
            rx, ry = cap * 0.47, cap * 0.105
            pts = []
            for k in range(73):
                t = math.tau * k / 72
                ex, ey = rx * math.cos(t), ry * math.sin(t)
                c, s = math.cos(math.radians(-18)), math.sin(math.radians(-18))
                pts.append(((ax + ex * c - ey * s) * PX, (py + ex * s + ey * c) * PX))
            ld.line(pts, fill=WHITE + (255,), width=max(1, int(round(stroke * 0.55 * PX))))
            ld.ellipse([(ax - r) * PX, (py - r) * PX, (ax + r) * PX, (py + r) * PX], fill=WHITE + (255,))
            ld.ellipse([(ax - r * 0.22) * PX, (py - r * 0.22) * PX, (ax + r * 0.22) * PX, (py + r * 0.22) * PX], fill=(0, 0, 0, 0))
            ink.im.alpha_composite(lay)
            ink.d = ImageDraw.Draw(ink.im)
        else:
            ink.d.text((x * PX, base * PX), ch, font=fnt, fill=WHITE + (255,), anchor="ls")
        x += w_ + track
    print('wordmark width (face units): %.0f' % total)
    return total


def paint():
    w, h = G.FW * PX, G.FH * PX
    ground = Image.fromarray(brushed(w, h), "RGB").convert("RGBA")
    ink = Ink(w, h)
    lab = font(FONT_SEMI, 22)
    small = font(FONT_MED, 17.5)

    # knob names, under each knob (standing knobs hide what is behind them, so nothing is printed above)
    for name in G.ROW1:
        u, _ = G.KNOBS[name]
        ink.text(u, G.LABEL1_V, name, lab, track=0.5)
    for name in G.ROW2:
        u, _ = G.KNOBS[name]
        ink.text(u, G.LABEL2_V, name, lab, track=0.5)
    ink.text(G.ENCODER[0], G.LABEL2_V + 3, "Algorithm", lab, track=0.3)
    # the scale arcs round Decay .. High (open at the bottom, as on the pedal; Mix has none)
    for name in G.ARCS:
        u, v = G.KNOBS[name]
        ink.arc(u, v, G.ARC_R, 128, 412, 2.3)
    # EQ: between the Low and High arcs, clear of the knob that stands in front of it
    ul, uh = G.KNOBS["Low"][0], G.KNOBS["High"][0]
    ink.text((ul + uh) / 2, 93, "EQ", font(FONT_SEMI, 20), track=0.8)
    # the red hairline over the display
    d0 = G.DISP
    ink.line([(d0[0], d0[1] - 4.5), (d0[2], d0[1] - 4.5)], 2.2, RED_LINE)

    # footswitch legends
    au, av = G.LEDS["Active"]
    ink.text(au + 15, av, "Active", lab, anchor="lm", track=0.5)
    fu, fv = G.LEDS["Freeze"]
    fx = G.FS["Freeze"][0]
    wd = ink.text(fu - 21, fv, "Freeze", lab, anchor="rm", track=0.5)
    ink.line([(fu - 21 - wd, fv + 12.5), (fu - 21, fv + 12.5)], 1.3)
    ink.poly([(fx - 6.5, fv + 17), (fx + 6.5, fv + 17), (fx, fv + 27)])                 # pointing down at the switch
    nx = G.FS["Next"][0]
    wd = ink.text(nx, fv, "Next", lab, track=0.5)
    ink.line([(nx - wd / 2, fv + 12.5), (nx + wd / 2, fv + 12.5)], 1.3)
    ink.poly([(nx - 6.5, fv + 27), (nx + 6.5, fv + 27), (nx, fv + 17)])                 # pointing up: the next algorithm

    # the Greasy.wtf mark where the maker's logo sits, and the wordmark
    mu, mv, mw = G.MARK
    m = gc_mark.mask(mw * PX)
    stamp = Image.new("RGBA", m.size, WHITE + (255,))
    stamp.putalpha(m)
    ink.im.alpha_composite(stamp, (int(mu * PX), int(mv * PX)))
    ink.d = ImageDraw.Draw(ink.im)
    wordmark(ink, *G.WORD)

    face = Image.alpha_composite(ground, ink.im).convert("RGB")
    metal = Image.eval(ink.im.getchannel("A"), lambda a: 255 - a)
    os.makedirs(OUT, exist_ok=True)
    face.save(os.path.join(OUT, "face.png"), optimize=True)
    metal.save(os.path.join(OUT, "face_metal.png"), optimize=True)
    face.resize((G.FW * 2, G.FH * 2), Image.LANCZOS).save(os.path.join(OUT, "face_look.png"))
    print("face_paint: %dx%d" % face.size)


if __name__ == "__main__":
    paint()
