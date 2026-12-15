"""Draws the trees' leaf sprays: Data/Raw/derived/Trees/T_TreeLeaves.png, 2048 x 1024, eight tiles
of 512 x 512 (four across, two down), each a sprig seen from above with alpha where it is.

    python Tools/Content/make_leaf_atlas.py [preview.png]

Tiles: 0 broadleaf (oak), 1 birch, 2 spruce spray, 3 pine tufts, 4 tropical, 5 acacia (feathery),
6 scrub, 7 a palm frond (drawn for a card three times longer than wide). Each tile is a metre
across (the frond: 1.3 m by 3.6 m). Colours are near white with some warmth or coolness per leaf,
darker deeper in the sprig: the game multiplies them by each kind's leaf colour. Read by
Tools/Blender/build_trees.py (the trees' leaf cards) and Tools/Content/make_assets.py.
"""

import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
TILE = 512
SUPER = 2  # drawn larger, then scaled down: smooth edges
T = TILE * SUPER
COLUMNS, ROWS = 4, 2


class Tile:
    """Drawing in metres: x across (-0.5..0.5 of the width), y from the sprig's base (0..1 of the length)."""

    def __init__(self, image, index, width=1.0, length=1.0):
        self.image, self.index = image, index
        self.picture = Image.new('RGBA', (T, T), (0, 0, 0, 0))  # its own, so nothing spills into the next tile
        self.draw = ImageDraw.Draw(self.picture)
        self.left = self.top = 0
        self.width, self.length = width, length

    def done(self):
        self.image.paste(self.picture, ((self.index % COLUMNS) * T, (self.index // COLUMNS) * T))

    def px(self, p):
        return (self.left + (p[0] / self.width + 0.5) * T, self.top + (1.0 - p[1] / self.length) * T)

    def polygon(self, points, colour):
        self.draw.polygon([self.px(p) for p in points], fill=_rgb(colour))

    def line(self, a, b, width, colour):
        """width in metres (at least a pixel and a half of the final picture)."""
        w = max(1.5 * SUPER, width / self.width * T)
        self.draw.line([self.px(a), self.px(b)], fill=_rgb(colour), width=int(round(w)))

    def twig(self, points, w0, w1, colour=(0.3, 0.26, 0.21)):
        for k in range(len(points) - 1):
            t = k / max(1, len(points) - 2)
            self.line(points[k], points[k + 1], w0 + (w1 - w0) * t, colour)


def _rgb(colour):
    """Linear 0..1 to sRGB bytes, opaque."""
    c = np.clip(np.asarray(colour, dtype=float), 0.0, 1.0) ** (1.0 / 2.2)
    return tuple(int(round(255 * v)) for v in c) + (255,)


def _tint(random, value, warmth=0.12):
    a, b = random.uniform(-1.0, 1.0), random.uniform(-1.0, 1.0)
    return np.array([value * (1.0 + warmth * a), value, value * (0.92 - 0.6 * warmth * a + 0.08 * b)])


def _curve(start, direction, length, bend, steps=8):
    """A gently bending line: start, direction (radians from +y), length, bend (radians over its length)."""
    points, p, a = [np.array(start, dtype=float)], np.array(start, dtype=float), direction
    for _ in range(steps):
        p = p + (length / steps) * np.array([math.sin(a), math.cos(a)])
        a += bend / steps
        points.append(p.copy())
    return points


def leaf(tile, base, angle, length, width, colour, shape='ovate', lobes=0.0, rib=True):
    """One leaf: outline by its width along its length, a paler midrib, one half a little darker."""
    d = np.array([math.sin(angle), math.cos(angle)])
    side = np.array([d[1], -d[0]])
    n = 14
    profile = []
    for k in range(n + 1):
        t = k / n
        if shape == 'ovate':
            w = math.sin(math.pi * t ** 0.75) ** 0.85
        elif shape == 'lance':
            w = math.sin(math.pi * t ** 0.9) ** 1.1 * (1.0 - 0.25 * t)
        elif shape == 'round':
            w = math.sin(math.pi * t) ** 0.55
        elif shape == 'delta':  # birch: widest low down, pointed
            w = math.sin(math.pi * t ** 0.6) ** 0.8 * (1.0 - 0.15 * t)
        else:
            w = math.sin(math.pi * t)
        w *= 1.0 - lobes * abs(math.sin(5.0 * math.pi * t)) * (t > 0.15)
        profile.append((t, 0.5 * width * w))
    base = np.asarray(base, dtype=float)
    left = [base + d * length * t + side * w for t, w in profile]
    right = [base + d * length * t - side * w for t, w in profile]
    rib_line = [base + d * length * t for t, _ in profile]
    tile.polygon(left + rib_line[::-1], colour)
    tile.polygon(right + rib_line[::-1], colour * 0.86)
    if rib:
        tile.line(base, base + d * length * 0.88, 0.06 * width, np.minimum(colour * 1.15, 1.0))


def needle(tile, base, angle, length, colour, width=0.004):
    d = np.array([math.sin(angle), math.cos(angle)])
    tile.line(base, np.asarray(base) + d * length, width, colour)


def sprig(tile, random, twigs, spread=(0.5, 1.3), reach=(0.25, 0.42), colour=(0.3, 0.26, 0.21), width=0.012):
    """A main twig up the tile with side twigs; returns every point on them."""
    main = _curve((0.0, 0.02), random.uniform(-0.1, 0.1), 0.86, random.uniform(-0.3, 0.3))
    tile.twig(main, width, 0.004, colour)
    points = list(main)
    for k in range(twigs):
        t = 0.1 + 0.8 * k / max(1, twigs - 1)
        root = main[int(t * (len(main) - 1))]
        sign = 1 if k % 2 else -1
        a = sign * random.uniform(*spread)
        twig = _curve(root, a, random.uniform(*reach) * (1.0 - 0.45 * t), -sign * random.uniform(0.0, 0.5), 6)
        tile.twig(twig, 0.5 * width, 0.003, colour)
        points += twig
    return np.array(points)


def spread_leaves(tile, random, points, count, size, shape, lobes=0.0, slim=0.55, rib=True, dry=0.0, radii=(0.47, 0.48)):
    """Leaves over the sprig's oval outline, each growing from the nearest twig towards its spot; those
    deep in the sprig first and darker, the outer ones on top."""
    leaves = []
    while len(leaves) < count:
        q = np.array([random.uniform(-1, 1), random.uniform(-1, 1)])
        if q @ q > 1.0:
            continue
        rim = math.sqrt(q @ q)
        q = q * radii + (0.0, 0.5)
        p = points[int(np.argmin(np.sum((points - q) ** 2, axis=1)))]
        d = q - p
        a = math.atan2(d[0], d[1]) if d @ d > 1e-8 else random.uniform(-math.pi, math.pi)
        leaves.append((rim + random.uniform(-0.3, 0.3), p + 0.35 * d, a + random.normal() * 0.3, size * random.uniform(0.75, 1.25), rim))
    leaves.sort(key=lambda q: q[0])
    for _, p, a, length, rim in leaves:
        colour = _tint(random, (0.5 + 0.5 * rim ** 0.7) * random.uniform(0.78, 1.0))
        if random.uniform() < dry:
            colour = colour * np.array([1.6, 1.15, 0.6])
        leaf(tile, p, a, length, length * slim * random.uniform(0.85, 1.15), colour, shape, lobes, rib)


def spruce_spray(tile, random):
    """A flat branchlet: an axis with side shoots and their own side shoots, all thick with needles."""
    axis = _curve((0.0, 0.02), random.uniform(-0.05, 0.05), 0.92, random.uniform(-0.2, 0.2), 14)
    shoots = [axis]
    for k in range(16):
        t = 0.06 + 0.88 * k / 15.0
        root = axis[int(t * (len(axis) - 1))]
        sign = 1 if k % 2 else -1
        length = (0.42 * (1.0 - t) ** 0.55 + 0.08) * random.uniform(0.85, 1.1)
        shoot = _curve(root, sign * random.uniform(0.8, 1.05), length, -sign * 0.25, 8)
        shoots.append(shoot)
        for j in range(2, len(shoot) - 1, 2):
            shoots.append(_curve(shoot[j], sign * random.uniform(0.8, 1.05) + sign * random.choice((-0.7, 0.7)), 0.4 * length * (1.0 - j / len(shoot)), 0.0, 3))
    for shoot in shoots:
        tile.twig(shoot, 0.006, 0.003, (0.25, 0.2, 0.16))
    for depth in (0, 1):  # the under side's needles first, darker
        for shoot in shoots:
            for k in range(len(shoot) - 1):
                a, b = shoot[k], shoot[k + 1]
                d = b - a
                heading = math.atan2(d[0], d[1])
                steps = max(1, int(np.linalg.norm(d) / 0.0045))
                for j in range(steps):
                    p = a + d * (j / steps)
                    for side in (1, -1):
                        value = random.uniform(0.45, 0.7) if depth == 0 else random.uniform(0.7, 1.0)
                        needle(tile, p, heading + side * random.uniform(0.5, 1.3), random.uniform(0.022, 0.034), _tint(random, value, 0.06), 0.006)


def pine_tufts(tile, random):
    main = _curve((0.0, 0.02), random.uniform(-0.1, 0.1), 0.62, random.uniform(-0.3, 0.3), 8)
    tile.twig(main, 0.014, 0.008, (0.32, 0.25, 0.2))
    ends = [main[-1]]
    for k in range(7):
        root = main[1 + k]
        sign = 1 if k % 2 else -1
        twig = _curve(root, sign * random.uniform(0.45, 1.0), random.uniform(0.2, 0.32), 0.0, 4)
        tile.twig(twig, 0.008, 0.005, (0.32, 0.25, 0.2))
        ends += [twig[-1], twig[2]]
    for p in sorted(ends, key=lambda q: -abs(q[0])):
        heading = math.atan2(p[0], max(0.05, p[1]))
        for j in range(110):
            a = heading + random.normal() * 1.0
            needle(tile, p, a, random.uniform(0.09, 0.17), _tint(random, random.uniform(0.5, 1.0), 0.06), 0.0055)


def acacia_spray(tile, random):
    main = _curve((0.0, 0.02), random.uniform(-0.1, 0.1), 0.85, random.uniform(-0.2, 0.2), 10)
    tile.twig(main, 0.008, 0.004)
    for k in range(9):
        t = 0.08 + 0.84 * k / 8.0
        root = main[int(t * (len(main) - 1))]
        sign = 1 if k % 2 else -1
        pinna = _curve(root, sign * random.uniform(0.6, 1.0), random.uniform(0.3, 0.42) * (1.0 - 0.4 * t), -sign * 0.2, 12)
        tile.twig(pinna, 0.004, 0.002)
        for j in range(1, len(pinna)):
            p, q = pinna[j - 1], pinna[j]
            heading = math.atan2(*(q - p))
            for side in (1, -1):
                sub = _curve(q, heading + side * 0.9, 0.07, 0.0, 6)
                for m in range(1, len(sub)):
                    for s2 in (1, -1):
                        leaf(tile, sub[m], heading + side * 0.9 + s2 * 1.3, 0.018, 0.009, _tint(random, random.uniform(0.55, 1.0), 0.08), 'round', rib=False)


def scrub_spray(tile, random):
    points = []
    for k in range(9):
        a = random.uniform(-1.0, 1.0)
        twig = _curve((random.uniform(-0.08, 0.08), 0.02), a, random.uniform(0.5, 0.9), random.uniform(-0.8, 0.8), 8)
        tile.twig(twig, 0.008, 0.003, (0.28, 0.24, 0.2))
        points += twig
    spread_leaves(tile, random, np.array(points), 700, 0.04, 'ovate', slim=0.6, rib=False, dry=0.12)


def palm_frond(tile, random):
    """A pinnate frond: a rachis along the tile, leaflets out to both sides and forwards (in metres:
    1.3 wide, 3.6 long)."""
    tile.twig([(0.0, 0.0), (0.0, 3.55)], 0.03, 0.01, (0.55, 0.55, 0.4))
    y = 0.25
    while y < 3.45:
        t = (y - 0.25) / 3.2
        length = 0.62 * math.sin(math.pi * (0.12 + 0.88 * t)) ** 0.6 * random.uniform(0.9, 1.05)
        for side in (1, -1):
            a = side * random.uniform(0.75, 0.95) * (1.0 - 0.35 * t)
            value = random.uniform(0.6, 1.0)
            leaf(tile, (0.0, y), a, length, 0.045, _tint(random, value, 0.08), 'lance')
        y += random.uniform(0.045, 0.06)


def fill_edges(rgba):
    """Spreads the colour of the opaque texels into the clear ones round them, so that the mipmaps'
    edges keep the leaves' colour and don't darken."""
    colour = rgba[..., :3].astype(np.float64)
    weight = (rgba[..., 3] > 8).astype(np.float64)
    colour *= weight[..., None]
    for _ in range(24):
        if weight.min() > 0.0:
            break
        c_sum = np.zeros_like(colour)
        w_sum = np.zeros_like(weight)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                c_sum += np.roll(np.roll(colour, dy, 0), dx, 1)
                w_sum += np.roll(np.roll(weight, dy, 0), dx, 1)
        grow = (weight == 0.0) & (w_sum > 0.0)
        colour[grow] = c_sum[grow] / w_sum[grow][:, None]
        weight[grow] = 1.0
    mean = colour[weight > 0].mean(axis=0) if (weight > 0).any() else np.array([180.0, 180.0, 180.0])
    colour[weight == 0.0] = mean
    out = rgba.copy()
    out[..., :3] = np.clip(np.round(colour), 0, 255).astype(np.uint8)
    return out


def main():
    image = Image.new('RGBA', (COLUMNS * T, ROWS * T), (0, 0, 0, 0))
    tiles = [Tile(image, k) for k in range(7)] + [Tile(image, 7, 1.3, 3.6)]
    random = np.random.default_rng(10)
    spread_leaves(tiles[0], random, sprig(tiles[0], random, 9), 190, 0.11, 'ovate', lobes=0.18)
    spread_leaves(tiles[1], random, sprig(tiles[1], random, 11, spread=(0.7, 1.6), reach=(0.3, 0.45), width=0.008), 520, 0.055, 'delta', slim=0.7)
    spruce_spray(tiles[2], random)
    pine_tufts(tiles[3], random)
    spread_leaves(tiles[4], random, sprig(tiles[4], random, 5, spread=(0.5, 1.1), reach=(0.18, 0.3)), 40, 0.24, 'lance', slim=0.3, radii=(0.3, 0.33))
    acacia_spray(tiles[5], random)
    scrub_spray(tiles[6], random)
    palm_frond(tiles[7], random)
    for tile in tiles:
        tile.done()
    image = image.resize((COLUMNS * TILE, ROWS * TILE), Image.LANCZOS)
    rgba = fill_edges(np.array(image))
    out = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Trees', 'T_TreeLeaves.png')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    Image.fromarray(rgba, 'RGBA').save(out)
    print('wrote', out, 'alpha cover per tile:', [round(float((rgba[(k // COLUMNS) * TILE:(k // COLUMNS + 1) * TILE, (k % COLUMNS) * TILE:(k % COLUMNS + 1) * TILE, 3] > 102).mean()), 2) for k in range(8)])
    if len(sys.argv) > 1:  # the tiles as a forest-green sprig on a pale background, to look at
        tinted = rgba.astype(np.float64) / 255.0
        tint = np.array([0.32, 0.45, 0.22])
        background = np.array([0.85, 0.87, 0.9])
        a = tinted[..., 3:4]
        picture = tinted[..., :3] * tint * a + background * (1 - a)
        Image.fromarray(np.clip(picture * 255, 0, 255).astype(np.uint8), 'RGB').save(sys.argv[1])


if __name__ == '__main__':
    main()
