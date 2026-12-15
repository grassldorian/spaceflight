# The lettering of the instrument panels: one picture for each cabin, drawn from the same sections that
# cabin_kit.build_panel models (needs Pillow).
#
# Alpha says how much a place glows when the panel's lights are on: 0 the paint, 60 the lettering.

import glob
import math
import os

from PIL import Image, ImageDraw, ImageFont

from cabin_kit import arrange

FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Content', 'PlanetSim', 'UI', 'Fonts')
SCALE = 1566.0  # pixels a metre
PAINT, INK, DIAL = (138, 143, 146, 0), (240, 243, 244, 60), (12, 13, 14, 0)
BELOW = dict(toggle=-32, guarded=-35, knob=-39, lamp=30, key=-23, button=-21)  # where the name stands (pixels, down)


def font(size, bold=True):
    for path in glob.glob(os.path.join(FONTS, '*Condensed*SemiBold*.ttf' if bold else 'Barlow-*Medium*.ttf')) + ['C:/Windows/Fonts/bahnschrift.ttf']:
        return ImageFont.truetype(path, size)


def draw(sections):
    wide, high = arrange(sections)
    image = Image.new('RGBA', (int(round(wide * SCALE)), int(round(high * SCALE))), PAINT)
    d = ImageDraw.Draw(image)
    names, units = font(15), font(17, False)
    for s in sections:
        at = lambda x, y, s=s: ((s.corner[0] + 0.5 * s.w + x) * SCALE, (s.corner[1] + 0.5 * s.h - y) * SCALE)  # noqa: E731
        for x0, y0, x1, y1 in s.boxes:
            d.rounded_rectangle((*at(x0, max(y0, y1)), *at(x1, min(y0, y1))), 10, outline=INK, width=2)
        for kind, x, y, label, _ in s.items:
            px, py = at(x, y)
            if kind == 'gauge':
                d.ellipse((px - 57, py - 57, px + 57, py + 57), fill=DIAL)
                for j in range(11):
                    a, inner = math.radians(225 - 27 * j), 32 if j % 5 == 0 else 38
                    d.line((px + 50 * math.cos(a), py - 50 * math.sin(a), px + inner * math.cos(a), py - inner * math.sin(a)), fill=INK, width=3)
                d.text((px, py + 30), label, font=units, fill=INK, anchor='mm')
                continue
            d.text((px, py + BELOW[kind] * (-1 if s.flat or (s.steep and kind == 'lamp') else 1)), label, font=names, fill=INK, anchor='mm')
            if kind == 'knob':
                for j in range(7):
                    a = math.radians(210 - 40 * j)
                    d.line((px + 28 * math.cos(a), py - 28 * math.sin(a), px + 32 * math.cos(a), py - 32 * math.sin(a)), fill=INK, width=2)
    return image
