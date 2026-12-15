"""The home planet's trees, for Tools/Blender/build_trees.py.

Each kind is a function of (seed, detail) giving its wood (a kit Model: trunk and limbs, tapered
cylinders) and its foliage (a Foliage: cards with leaf sprays from T_TreeLeaves.png, drawn by
Tools/Content/make_leaf_atlas.py). detail 1 is the full tree, smaller values the same tree with fewer,
larger cards (the levels of detail the game switches between; the last level is a picture on crossed
cards). The cards' normals come from the crown's outline, not from the cards, so a crown is lit as one
rounded mass; their shade (vertex colour R) is darker deeper in it. Heights are real ones: the planet
is small, its trees are not.
"""

import math

import numpy as np

from kit import TAU, Model, Piece, cylinder

# Wood finishes (the site's bark), and the leaves' colours (linear; the game multiplies the atlas by them).
LOOKS = {
    'LeafSpruce': ((0.035, 0.065, 0.04), 0.0, 0.8), 'LeafPine': ((0.05, 0.08, 0.04), 0.0, 0.8),
    'LeafBroad': ((0.07, 0.11, 0.035), 0.0, 0.7), 'LeafBirch': ((0.1, 0.15, 0.05), 0.0, 0.7),
    'LeafTropic': ((0.036, 0.066, 0.021), 0.0, 0.6), 'LeafAcacia': ((0.1, 0.12, 0.045), 0.0, 0.7),
    'LeafScrub': ((0.09, 0.1, 0.05), 0.0, 0.8), 'LeafPalm': ((0.11, 0.15, 0.06), 0.0, 0.6), 'LeafFern': ((0.06, 0.11, 0.03), 0.0, 0.7),
    # Bark: dark and brown (MI_Tree_Bark); BarkPale: the smooth grey-brown of tropical trunks.
    'Bark': ((0.12, 0.09, 0.07), 0.0, 0.9), 'BarkPale': ((0.17, 0.15, 0.125), 0.0, 0.85), 'BarkBirch': ((0.62, 0.6, 0.55), 0.0, 0.8),
}
# Tiles of the leaf atlas (four across, two down).
BROAD, BIRCH, SPRUCE, PINE, TROPIC, ACACIA, SCRUB, FROND = range(8)
UP = np.array([0.0, 0.0, 1.0])


def _unit(v):
    v = np.asarray(v, dtype=float)
    n = np.linalg.norm(v)
    return v / n if n > 1e-9 else np.array([1.0, 0.0, 0.0])


def tile_uv(tile, u, v):
    """(u, v) in 0..1 of a tile to the atlas (Blender's way up: v from the bottom)."""
    column, row = tile % 4, tile // 4
    return ((column + u) / 4.0, 1.0 - (row + 1.0 - v) / 2.0)


class Crown:
    """An ellipsoid round a crown (or a clump of it): which way its outline faces near a point, and how
    deep in it the point lies."""

    def __init__(self, centre, radii, floor=0.32):
        self.centre, self.radii, self.floor = np.asarray(centre, dtype=float), np.asarray(radii, dtype=float), floor

    def light(self, p):
        q = (np.asarray(p) - self.centre) / self.radii
        r = float(np.linalg.norm(q))
        out = _unit(q / self.radii) if r > 1e-6 else UP
        rim = min(1.0, r)
        low = 0.5 + 0.5 * float(np.clip(q[2], -1.0, 1.0))
        return out, self.floor + (1.0 - self.floor) * rim ** 1.5 * (0.72 + 0.28 * low)


class Cone:
    """A conifer's cone: from z0 (radius at the bottom) up to z1."""

    def __init__(self, z0, z1, radius, floor=0.3):
        self.z0, self.z1, self.radius, self.floor = z0, z1, radius, floor
        self.slope = math.atan2(radius, z1 - z0)

    def light(self, p):
        h = float(np.clip((p[2] - self.z0) / (self.z1 - self.z0), 0.0, 1.0))
        flat = np.array([p[0], p[1], 0.0])
        d = float(np.linalg.norm(flat))
        away = flat / d if d > 1e-6 else np.array([1.0, 0.0, 0.0])
        out = _unit(away * math.cos(self.slope) + UP * math.sin(self.slope))
        rim = min(1.0, d / max(0.4, self.radius * (1.0 - h) + 0.2))
        return out, self.floor + (1.0 - self.floor) * rim ** 1.3 * (0.72 + 0.28 * h)


class Foliage:
    """Quads with leaf sprays: per vertex a position, atlas uv, normal and shade; per quad a material slot."""

    def __init__(self):
        self.v, self.uv, self.n, self.shade, self.faces, self.slots = [], [], [], [], [], []

    def _vertex(self, p, uv, envelope, facing, local=None):
        out, shade = envelope.light(p)
        if local is not None:
            local_out, local_shade = local.light(p)
            out = _unit(0.65 * out + 0.35 * local_out)
            shade *= 0.72 + 0.28 * (local_shade - local.floor) / (1.0 - local.floor)
        f = facing if np.dot(facing, out) >= 0.0 else -facing
        self.v.append(np.asarray(p, dtype=float))
        self.uv.append(uv)
        self.n.append(_unit(0.8 * out + 0.2 * f))
        self.shade.append(shade)
        return len(self.v) - 1

    def card(self, base, along, facing, width, length, tile, slot, envelope, random, local=None):
        """A spray: its base at base, growing along along, its face towards facing."""
        facing = _unit(facing)
        along = _unit(np.asarray(along) - facing * np.dot(along, facing))
        right = np.cross(along, facing)
        flip = random.uniform() < 0.5
        corners = [base - right * 0.5 * width, base + right * 0.5 * width,
                   base + right * 0.5 * width + along * length, base - right * 0.5 * width + along * length]
        us = (1.0, 0.0) if flip else (0.0, 1.0)
        uvs = [tile_uv(tile, us[0], 0.0), tile_uv(tile, us[1], 0.0), tile_uv(tile, us[1], 1.0), tile_uv(tile, us[0], 1.0)]
        quad = [self._vertex(c, uv, envelope, facing, local) for c, uv in zip(corners, uvs)]
        self.faces.append(quad)
        self.slots.append(slot)

    def strip(self, rows, tile, slot, envelope):
        """A bent strip (a palm frond): rows of (left, middle, right) points from its base to its tip."""
        index = []
        for k, row in enumerate(rows):
            v = k / (len(rows) - 1.0)
            facing = _unit(np.cross(row[2] - row[0], (rows[min(k + 1, len(rows) - 1)][1] - rows[max(k - 1, 0)][1])))
            index.append([self._vertex(p, tile_uv(tile, u, v), envelope, facing if facing[2] >= 0 else -facing) for p, u in zip(row, (0.0, 0.5, 1.0))])
        for k in range(len(rows) - 1):
            for j in range(2):
                self.faces.append([index[k][j], index[k][j + 1], index[k + 1][j + 1], index[k + 1][j]])
                self.slots.append(slot)

    def count(self):
        return len(self.faces)


def _limb(m, a, b, radius, slot, detail, radius2=None, minimum=0.04):
    """A tapered branch; thin ones are left out at low detail (the leaves hide them)."""
    if radius * detail < minimum * 0.5 and detail < 1.0:
        return
    sides = 9 if radius > 0.15 else 6 if radius > 0.05 else 4
    sides = max(4, int(round(sides * (0.5 + 0.5 * detail))))
    m.add(cylinder(a, b, radius, slot, sides, 0.0, radius2 if radius2 is not None else radius * 0.6))


def _cards(detail, count):
    return max(3, int(round(count * detail)))


def _size(detail, size):
    """Fewer cards, larger ones: about as much leaf at every level."""
    return size / math.sqrt(max(detail, 0.15))


def _clump(f, random, detail, crown, centre, size, count, card, tile, slot, up=0.3, inner=0.45, droop=0.0, low=-0.6, m=None, wood=None):
    """Sprays over an ellipsoid clump, most near its outside, each from inside it outwards."""
    centre, size = np.asarray(centre, dtype=float), np.asarray(size, dtype=float)
    local = Crown(centre, size)
    width = _size(detail, card)
    k, n = 0, _cards(detail, count)
    while k < n:
        p = random.normal(size=3)
        p /= np.linalg.norm(p)
        if p[2] < low:
            continue
        k += 1
        r = 1.0 - (1.0 - inner) * random.uniform() ** 2
        spot = centre + p * size * r
        out = _unit(p / size)
        facing = _unit(out + 0.35 * random.normal(size=3) + up * UP)
        along = out + 0.6 * random.normal(size=3) - droop * UP
        along = _unit(along - facing * np.dot(along, facing))
        f.card(spot - along * width * 0.45, along, facing, width, width, tile, slot, crown, random, local)
        if m is not None and detail >= 1.0 and random.uniform() < 0.1:  # twigs to some of them, seen from below
            _limb(m, centre + (spot - centre) * 0.2, spot - along * width * 0.3, 0.035, wood, detail, 0.012)


def spruce(seed=1, detail=1.0):
    """Boreal and mountain conifer: a tall, dense cone of drooping branches, 18-24 m."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    height = random.uniform(18.0, 24.0)
    lean = random.normal(size=2) * 0.12
    _limb(m, (0.0, 0.0, -0.4), (lean[0], lean[1], height), 0.3, 'Bark', 1.0, 0.04)
    z0 = random.uniform(0.8, 2.0)
    base = height * random.uniform(0.15, 0.18)
    cone = Cone(z0, height + 0.3, base)
    tiers = max(8, int(round(34 * (0.35 + 0.65 * detail))))
    card = _size(detail, 0.95)
    for k in range(tiers):
        t = k / (tiers - 1.0)
        z = z0 + (height - z0 - 0.6) * t
        reach = base * (1.0 - t) * random.uniform(0.85, 1.1) + 0.35
        axis = np.array([lean[0] * z / height, lean[1] * z / height, z])
        spokes = max(4, int(round(9 - 4 * t)))
        turn = random.uniform(0.0, TAU)
        sag = 0.3 * (1.3 - 0.7 * t)  # the lower branches hang more, their tips turned up
        for b in range(spokes):
            a = turn + TAU * b / spokes + random.uniform(-0.25, 0.25)
            d = np.array([math.cos(a), math.sin(a), 0.0])
            tip = axis + d * reach + UP * (0.08 * reach)
            if detail >= 1.0 and reach > 1.5 and b % 2 == 0:
                _limb(m, axis, axis + d * reach * 0.8 - UP * sag * 0.5 * reach, 0.05 * reach / 3.0 + 0.015, 'Bark', detail, 0.01)
            sprays = max(1, int(round(reach / (0.6 * card))))
            for j in range(sprays):
                s = (j + 0.35) / sprays
                p = axis + (tip - axis) * s - UP * (sag * reach * math.sin(math.pi * 0.85 * s))
                facing = UP + 0.5 * d + 0.3 * random.normal(size=3)
                along = d + 0.25 * random.normal(size=3) - UP * (sag * (1.0 - 2.0 * s))
                f.card(p - _unit(along) * card * 0.2, along, facing, card, card, SPRUCE, 'LeafSpruce', cone, random)
    for j in range(_cards(detail, 8)):  # the leader
        a = TAU * j / 8.0
        f.card(np.array([lean[0], lean[1], height - 1.4]), UP + 0.3 * np.array([math.cos(a), math.sin(a), 0.0]),
               np.array([math.cos(a), math.sin(a), 0.2]), 0.6 * card, 1.6, SPRUCE, 'LeafSpruce', cone, random)
    return m, f


def pine(seed=2, detail=1.0):
    """Temperate pine: a long bare trunk and an open crown of tufted branches, 16-24 m."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    height = random.uniform(16.0, 24.0)
    top = np.array([random.normal() * 0.4, random.normal() * 0.4, height])
    _limb(m, (0.0, 0.0, -0.4), top, 0.3, 'Bark', 1.0, 0.08)
    base = height * random.uniform(0.55, 0.65)
    crown = Crown(top * ((base + height) / (2.0 * height)) + UP * 0.6, (3.8, 3.8, 0.5 * (height - base) + 1.4))
    branches = 16
    for k in range(branches):
        t = k / (branches - 1.0)
        z = base + (height - base) * t
        a = 2.39996 * k + random.uniform(-0.3, 0.3)
        reach = (3.2 - 2.0 * t) * random.uniform(0.75, 1.1)
        root = top * (z / height)
        tip = root + np.array([reach * math.cos(a), reach * math.sin(a), 0.5 + 0.4 * reach])
        _limb(m, root, tip, 0.09 * (1.0 - 0.5 * t), 'Bark', detail, 0.03)
        _clump(f, random, detail, crown, tip + UP * 0.2, (1.7, 1.7, 0.9), 26, 1.2, PINE, 'LeafPine', up=0.8, inner=0.3, m=m, wood='Bark')
    _clump(f, random, detail, crown, top + UP * 0.2, (1.5, 1.5, 1.0), 24, 1.2, PINE, 'LeafPine', up=0.8, inner=0.3)
    return m, f


def _broadleaf(random, detail, height, trunk, crown, tile, slot, bark='Bark', clusters=9, card=1.1, count=55, droop=0.0, lowest=-0.6, girth=1.0, foot=-0.4):
    """A trunk that forks into limbs, each ending in a clump of sprays; together a rounded crown
    that hides most of the limbs (lowest: how far down its clumps go, -1 the bottom of the crown)."""
    m, f = Model(), Foliage()
    fork = np.array([random.normal() * 0.3, random.normal() * 0.3, trunk])
    # foot: where the trunk starts (above a flared foot, so that its shade isn't taken inside it).
    _limb(m, (0.0, 0.0, foot), fork, girth * 0.35 * height / 18.0, bark, 1.0, girth * 0.22 * height / 18.0)
    centre = fork + (0.0, 0.0, crown[2] * 0.55)
    whole = Crown(centre, np.array(crown) * 1.05)
    for k in range(clusters + 1):
        if k == clusters:  # one in the middle, so that it isn't hollow
            spot, size = centre + (0.0, 0.0, 0.25 * crown[2]), np.array(crown) * 0.5
        else:
            a = 2.39996 * k + random.uniform(-0.4, 0.4)
            up = 0.95 - (0.95 - lowest) * (k + 0.5) / clusters
            r = math.sqrt(max(0.0, 1.0 - up * up))
            spot = centre + np.array([crown[0] * 0.6 * r * math.cos(a), crown[1] * 0.6 * r * math.sin(a), crown[2] * 0.6 * up])
            size = np.array(crown) * random.uniform(0.45, 0.58) * np.array([1.0, 1.0, 0.8])
        elbow = fork + (spot - fork) * random.uniform(0.35, 0.5) + random.normal(size=3) * 0.25 * crown[0] / 6.0
        _limb(m, fork, elbow, 0.17 * height / 18.0, bark, detail, 0.11 * height / 18.0)
        _limb(m, elbow, spot, 0.11 * height / 18.0, bark, detail, 0.05)
        _clump(f, random, detail, whole, spot, size, count, card, tile, slot, droop=droop, m=m, wood=bark)
        if k < clusters and detail > 0.3:  # leafy shoots along the limb, so that it isn't a bare fan from below
            _clump(f, random, detail, whole, elbow + (spot - elbow) * 0.55, size * 0.38, max(4, count // 6), card * 0.9, tile, slot,
                   droop=droop, low=-0.9)
    return m, f


def oak(seed=3, detail=1.0):
    """Temperate broadleaf: a short trunk and a wide, domed crown, 14-20 m."""
    random = np.random.default_rng(seed)
    height = random.uniform(14.0, 20.0)
    w = random.uniform(5.5, 7.0)
    return _broadleaf(random, detail, height, height * 0.32, (w, w * random.uniform(0.85, 1.0), height * 0.36), BROAD, 'LeafBroad', clusters=10, card=1.15, count=58)


def birch(seed=4, detail=1.0):
    """Slender pale broadleaf of cool forests: a narrow, open crown with hanging twigs, 14-20 m."""
    random = np.random.default_rng(seed)
    height = random.uniform(14.0, 20.0)
    w = random.uniform(2.4, 3.2)
    return _broadleaf(random, detail, height, height * 0.38, (w, w, height * 0.34), BIRCH, 'LeafBirch', 'BarkBirch', clusters=8, card=0.9, count=44, droop=0.6)


def rainforest(seed=5, detail=1.0):
    """Tropical canopy tree: a tall straight trunk on buttresses, a broad, deep, billowing crown, 24-34 m."""
    random = np.random.default_rng(seed)
    height = random.uniform(24.0, 34.0)
    w = random.uniform(9.0, 11.0)
    m, f = _broadleaf(random, detail, height, height * 0.50, (w, w * random.uniform(0.8, 1.0), height * 0.27), TROPIC, 'LeafTropic', 'BarkPale', clusters=15, card=1.7, count=54,
                      lowest=-0.75, girth=0.75, foot=2.6)
    # The foot flares into buttress roots: a cone the trunk stands on, and thin fins running out from
    # it whose upper edge curves down to the ground.
    r = 0.75 * 0.35 * height / 18.0
    _limb(m, (0.0, 0.0, -0.4), (0.0, 0.0, 2.6), 1.7 * r, 'BarkPale', 1.0, r)
    for k in range(5 if detail > 0.3 else 0):
        a = TAU * k / 5.0 + random.uniform(-0.3, 0.3)
        out, side = np.array([math.cos(a), math.sin(a), 0.0]), np.array([-math.sin(a), math.cos(a), 0.0]) * 0.07
        top, root = np.array([0.0, 0.0, random.uniform(2.8, 3.8)]), np.array([0.0, 0.0, -0.3])
        reach = random.uniform(1.5, 2.3)
        bend, toe = out * 0.36 * reach + np.array([0.0, 0.0, 0.2 * top[2]]), out * reach + root
        m.add(Piece([top + side, top - side, root + side, root - side, bend, toe],
                    [(0, 4, 2), (2, 4, 5), (1, 3, 4), (3, 5, 4), (0, 1, 4)], None, 'BarkPale', False))
    return m, f


def acacia(seed=6, detail=1.0):
    """Savanna tree: a forked trunk under a flat umbrella of feathery foliage, 6-10 m."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    height = random.uniform(6.0, 10.0)
    fork = np.array([random.normal() * 0.3, random.normal() * 0.3, height * 0.35])
    _limb(m, (0.0, 0.0, -0.3), fork, 0.22, 'Bark', 1.0, 0.15)
    w = random.uniform(4.5, 6.0)
    whole = Crown((0.0, 0.0, height * 0.88), (w, w, 1.2))
    for k in range(7):
        a = TAU * k / 7.0 + random.uniform(-0.3, 0.3)
        r = w * random.uniform(0.3, 0.68)
        spot = np.array([r * math.cos(a), r * math.sin(a), height * random.uniform(0.84, 0.95)])
        _limb(m, fork, spot, 0.1, 'Bark', detail, 0.04)
        _clump(f, random, detail, whole, spot, (w * 0.42, w * 0.42, 0.55), 40, 1.15, ACACIA, 'LeafAcacia', up=1.6, inner=0.6, low=-0.3, m=m, wood='Bark')
    return m, f


def palm(seed=7, detail=1.0):
    """Tropical palm: a thin, slightly curved trunk and a head of long pinnate fronds, 10-18 m."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    height = random.uniform(10.0, 18.0)
    bow = random.normal(size=2) * 0.06 * height
    middle = np.array([0.5 * bow[0], 0.5 * bow[1], 0.5 * height])
    top = np.array([bow[0], bow[1], height])
    _limb(m, (0.0, 0.0, -0.3), middle, 0.22, 'BarkPale', 1.0, 0.19)
    _limb(m, middle, top, 0.19, 'BarkPale', 1.0, 0.17)
    _limb(m, top - UP * 0.8, top + UP * 0.3, 0.26, 'BarkPale', 1.0, 0.12)  # where the fronds grow
    crown = Crown(top + UP * 0.3, (3.6, 3.6, 2.2), floor=0.45)
    fronds = max(7, int(round(20 * (0.35 + 0.65 * detail))))
    segments = 5 if detail > 0.5 else 3
    for k in range(fronds):
        a = 2.39996 * k + random.uniform(-0.2, 0.2)
        d = np.array([math.cos(a), math.sin(a), 0.0])
        side = np.cross(UP, d)
        length, width = random.uniform(3.2, 4.0), random.uniform(1.15, 1.4)
        lift = 1.0 - 1.6 * k / (fronds - 1.0)  # the first ones up, the last hanging
        rise, droop = 0.55 + 0.45 * lift, 0.75 - 0.25 * lift
        rows = []
        for i in range(segments + 1):
            t = i / segments
            c = top + UP * 0.2 + d * (length * t * (1.0 - 0.15 * t)) + UP * (length * (rise * t - droop * t * t))
            fold = UP * (0.18 * width * t)
            rows.append((c + side * 0.5 * width - fold, c, c - side * 0.5 * width - fold))
        f.strip(rows, FROND, 'LeafPalm', crown)
    return m, f


def bush(seed=8, detail=1.0):
    """Scrub of dry country and woodland edges: a few clumps on the ground, 1.5-3 m."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    scale = random.uniform(0.9, 1.4)
    whole = Crown((0.0, 0.0, 0.9 * scale), (2.0 * scale, 2.0 * scale, 1.2 * scale))
    for k in range(4):
        a = TAU * k / 4.0 + random.uniform(-0.5, 0.5)
        r = 0.0 if k == 0 else random.uniform(0.7, 1.1) * scale
        size = np.array([1.1, 1.0, 0.9]) * scale * (1.0 if k == 0 else random.uniform(0.6, 0.85))
        spot = np.array([r * math.cos(a), r * math.sin(a), 0.8 * size[2]])
        _limb(m, (0.0, 0.0, -0.1), spot, 0.05, 'Bark', 1.0 if k == 0 else detail, 0.02)  # one stem at every level
        _clump(f, random, detail, whole, spot, size, 50 if k == 0 else 34, 0.75, SCRUB, 'LeafScrub', inner=0.4, low=-0.4)
    return m, f


def fern(seed=9, detail=1.0):
    """Ferns of the forest floor: a rosette of narrow fronds tapering to both ends, the young ones in
    the middle upright, the outer ones arching out and down to the ground; 0.6-1 m high, 2-2.5 m across."""
    random = np.random.default_rng(seed)
    m, f = Model(), Foliage()
    size = random.uniform(1.0, 1.4)
    _limb(m, (0.0, 0.0, -0.15), (0.0, 0.0, 0.0), 0.04 * size, 'Bark', 1.0, 0.03 * size)  # the rootstock, in the ground
    crown = Crown((0.0, 0.0, 0.35 * size), (0.9 * size, 0.9 * size, 0.55 * size), floor=0.45)
    fronds = max(6, int(round(18 * (0.35 + 0.65 * detail))))
    segments = 4 if detail > 0.5 else 3
    for k in range(fronds):
        a = 2.39996 * k + random.uniform(-0.25, 0.25)
        d = np.array([math.cos(a), math.sin(a), 0.0])
        side = np.cross(UP, d)
        inner = 1.0 - k / (fronds - 1.0)  # the first ones young and upright, in the middle
        length = size * random.uniform(0.75, 1.05) * (0.8 + 0.3 * (1.0 - inner))
        width = length * random.uniform(0.3, 0.36)
        rise, droop = 0.9 + 0.9 * inner + random.uniform(-0.15, 0.15), 1.1 + 0.5 * (1.0 - inner)
        rows = []
        for i in range(segments + 1):
            t = i / segments
            c = UP * 0.03 * size + d * (length * t * (1.0 - 0.15 * inner)) + UP * (0.75 * length * (rise * t - droop * t * t))
            c[2] = max(c[2], 0.03 + 0.05 * t)  # the tips lie on the ground
            w = width * max(0.0, math.sin(math.pi * (0.15 + 0.8 * t))) ** 0.5  # narrower at the base, tapering to the tip
            fold = UP * (0.12 * w * t)
            rows.append((c + side * 0.5 * w - fold, c, c - side * 0.5 * w - fold))
        f.strip(rows, FROND, 'LeafFern', crown)
    return m, f


def sapling(seed=10, detail=1.0):
    """The understory of the rain forest: a young tree waiting for a gap, a slender stem and a small
    crown of large leaves, 3-7 m."""
    random = np.random.default_rng(seed)
    height = random.uniform(3.0, 7.0)
    w = random.uniform(1.8, 2.6)
    return _broadleaf(random, detail, height, height * 0.4, (w, w * random.uniform(0.7, 0.95), height * 0.33), TROPIC, 'LeafTropic', 'BarkPale',
                      clusters=6, card=1.4, count=26, droop=0.35, lowest=-0.85, girth=0.9)

TREES = {'Spruce': (spruce, 1.2), 'Pine': (pine, 1.2), 'Oak': (oak, 1.5), 'Birch': (birch, 1.0),
         'Rainforest': (rainforest, 1.8), 'Acacia': (acacia, 1.0), 'Palm': (palm, 1.0), 'Bush': (bush, 0.8), 'Fern': (fern, 0.5),
         'Sapling': (sapling, 0.8)}
# A second model of each kind, from another seed (SM_Tree_<kind>_B; the game picks one per tree).
for _k, (_name, (_function, _reach)) in enumerate(list(TREES.items())):
    TREES[_name + '_B'] = ((lambda detail=1.0, function=_function, seed=101 + _k: function(seed=seed, detail=detail)), _reach)
DETAILS = (1.0, 0.45, 0.18)
