# The launch site's models (run inside Blender by build_site.py).
#
# Site space: metres, x east, y north, z up. The pad's own pieces have their origin at the middle of
# the pad at sea level; everything else stands on its own origin. The numbers the game shares
# with them are in Data/Sites/cape.json ("pad").

import math

import numpy as np

from kit import (TAU, Model, Piece, bolt_ring, box, chamfered, cylinder, ellipsoid, flange, harness, hex_bolt, lathe, pipe, polar, ring, rot_z, sweep, turned,
                 with_ends)

# The pad: a mound with a flame trench through it, north to south.
HARDSTAND = 12.0      # its top, above the ground
TABLE = 14.0          # the top of the launch table the vessel stands on
TOP_X, TOP_Y = 52.0, 45.0   # half the size of the mound's top
SLOPE = 2.0           # its sides: so much out for each metre down
TRENCH = 8.0          # half the trench's width
OPENING = 4.0         # half the hole in the launch table
RAMP_Y = (-41.0, -27.0)
RAMP_LENGTH = 150.0
TOWER_X = -21.0       # the middle of the service tower
TOWER_HALF = 5.0


# --- Helpers ----------------------------------------------------------------------------


def beam(a, b, width, height=None, slot='Steel', up=(0.0, 0.0, 1.0), kind='box', caps=True):
    """A straight member between two points: a box, an I or a channel ('C') section."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    height = width if height is None else height
    d = b - a
    length = np.linalg.norm(d)
    d /= length
    side = np.cross(up, d)
    if np.linalg.norm(side) < 1e-3:
        side = np.cross((0.0, 1.0, 0.0), d)
    side /= np.linalg.norm(side)
    top = np.cross(d, side)
    w, h = 0.5 * width, 0.5 * height
    if kind == 'box':
        outline = [(-w, -h), (w, -h), (w, h), (-w, h)]
    elif kind == 'I':
        t, f = 0.06 * width + 0.006, 0.07 * height + 0.006
        outline = [(-w, -h), (w, -h), (w, -h + f), (t, -h + f), (t, h - f), (w, h - f), (w, h), (-w, h), (-w, h - f), (-t, h - f), (-t, -h + f), (-w, -h + f)]
    else:
        t = 0.12 * min(width, height)
        outline = [(-w, -h), (w, -h), (w, -h + t), (-w + t, -h + t), (-w + t, h - t), (w, h - t), (w, h), (-w, h)]
    n = len(outline)
    around = [0.0]
    for i in range(n):
        p, q = outline[i], outline[(i + 1) % n]
        around.append(around[-1] + math.hypot(q[0] - p[0], q[1] - p[1]))
    v = [end + side * x + top * y for end in (a, b) for x, y in outline]
    f = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    uv = [[(around[i], 0.0), (around[i + 1], 0.0), (around[i + 1], length), (around[i], length)] for i in range(n)]
    if caps and kind == 'box':
        f += [(3, 2, 1, 0), (4, 5, 6, 7)]
        uv += [[outline[i] for i in (3, 2, 1, 0)], [outline[i] for i in (0, 1, 2, 3)]]
    return Piece(v, f, uv, slot, False)


def slab(x0, x1, y0, y1, z0, z1, slot, cell=4.0, bottom=True):
    """A box cut into cells, so that what darkens a place stays there. No bevels: for big things."""
    out = []
    for axis, low, high in ((2, z0, z1), (1, y0, y1), (0, x0, x1)):
        if axis == 2:
            ranges, levels = ((x0, x1), (y0, y1)), ((z1, 1.0), (z0, -1.0)) if bottom else ((z1, 1.0),)
        elif axis == 1:
            ranges, levels = ((x0, x1), (z0, z1)), ((y1, 1.0), (y0, -1.0))
        else:
            ranges, levels = ((y0, y1), (z0, z1)), ((x1, 1.0), (x0, -1.0))
        for level, sign in levels:
            facing = np.zeros(3)
            facing[axis] = sign
            out.append(sheet(lambda s, t: _spread(axis, level, s, t), ranges[0], ranges[1], slot, cell).looking(facing))
    return out


def _spread(axis, level, s, t):
    return (s, t, level) if axis == 2 else (s, level, t) if axis == 1 else (level, s, t)


def sheet(place, across, up, slot, cell=4.0, uv=None):
    """A surface place(s, t) -> point over two ranges, in cells."""
    nx = max(int(math.ceil((across[1] - across[0]) / cell)), 1)
    ny = max(int(math.ceil((up[1] - up[0]) / cell)), 1)
    v, c = [], []
    for j in range(ny + 1):
        for i in range(nx + 1):
            s = across[0] + (across[1] - across[0]) * i / nx
            t = up[0] + (up[1] - up[0]) * j / ny
            v.append(place(s, t))
            c.append((s, t) if uv is None else uv(s, t))
    w = nx + 1
    f = [(j * w + i, j * w + i + 1, (j + 1) * w + i + 1, (j + 1) * w + i) for j in range(ny) for i in range(nx)]
    return Piece(v, f, [[c[k] for k in q] for q in f], slot)


def quad(a, b, c, d, slot, facing, cell=4.0):
    """A four-sided plate with straight edges (a, b, c, d round it), in cells, textured in metres."""
    a, b, c, d = (np.asarray(p, dtype=float) for p in (a, b, c, d))
    wide, tall = max(np.linalg.norm(b - a), np.linalg.norm(c - d)), max(np.linalg.norm(d - a), np.linalg.norm(c - b))
    e = (b - a) / max(np.linalg.norm(b - a), 1e-9)
    n = np.cross(b - a, d - a)
    n /= np.linalg.norm(n)
    g = np.cross(n, e)

    def place(s, t):
        u, w = s / wide, t / tall
        return (a * (1 - u) + b * u) * (1 - w) + (d * (1 - u) + c * u) * w

    return sheet(place, (0.0, wide), (0.0, tall), slot, cell, lambda s, t: (float(np.dot(place(s, t) - a, e)), float(np.dot(place(s, t) - a, g)))).looking(facing)


def handrail(points, slot='Steel', height=1.1, spacing=2.0, posts=True):
    """Two rails and posts along a line of floor points."""
    out = []
    up = np.array([0.0, 0.0, 1.0])
    points = [np.asarray(p, dtype=float) for p in points]
    for a, b in zip(points, points[1:]):
        for h in (height, 0.55 * height):
            out.append(beam(a + up * h, b + up * h, 0.045, 0.045, slot))
        length = np.linalg.norm(b - a)
        count = max(int(round(length / spacing)), 1)
        if posts:
            for i in range(count + 1):
                p = a + (b - a) * i / count
                out.append(beam(p, p + up * height, 0.05, 0.05, slot, caps=False))
    return out


def stairs(a, b, width, side, slot='Steel'):
    """A flight from a up to b (the middle of its edge), its width towards `side`."""
    a, b, side = (np.asarray(p, dtype=float) for p in (a, b, side))
    out = []
    count = max(int(round((b[2] - a[2]) / 0.21)), 1)
    flat = np.array([b[0] - a[0], b[1] - a[1], 0.0])
    along = flat / np.linalg.norm(flat)
    deep = np.linalg.norm(flat) / count
    turn = np.column_stack([along, np.cross((0, 0, 1), along), (0, 0, 1)])
    for i in range(count):
        p = a + (b - a) * (i + 0.5) / count
        out.append(box(p + np.array([0, 0, 0.05]), (deep * 1.15, width, 0.04), 'Grating', 0.0, turn))
    for s in (-0.5, 0.5):
        o = side * width * s
        out.append(beam(a + o, b + o, 0.06, 0.28, slot))
        out += handrail([a + o, b + o], slot, spacing=1.6)
    return out


def ladder(x, y, z0, z1, out_x, out_y, slot='Steel'):
    """A caged ladder on a wall, its back towards (out_x, out_y)."""
    o = np.array([out_x, out_y, 0.0])
    s = np.array([-out_y, out_x, 0.0]) * 0.22
    base = np.array([x, y, 0.0])
    up = np.array([0.0, 0.0, 1.0])
    out = [beam(base + s * k + up * z0, base + s * k + up * z1, 0.05, 0.05, slot) for k in (-1.0, 1.0)]
    z = z0 + 0.3
    while z < z1:
        out.append(beam(base - s + up * z, base + s + up * z, 0.025, 0.025, slot, caps=False))
        z += 0.3
    z = z0 + 2.2
    while z < z1:
        path = [base + o * (0.38 + 0.38 * math.sin(math.pi * k / 6)) * (0 if k in (0, 6) else 1) + s * 1.8 * math.cos(math.pi * k / 6) + up * z for k in range(7)]
        for p, q in zip(path, path[1:]):
            out.append(beam(p, q, 0.05, 0.012, slot, caps=False))
        z += 1.2
    for k in (-0.8, 0.0, 0.8):
        p = base + s * 1.8 * k + o * 0.72 * math.sqrt(1.0 - k * k * 0.6)
        out.append(beam(p + up * (z0 + 2.2), p + up * z1, 0.04, 0.01, slot, caps=False))
    return out


def lattice(half_low, half_high, z0, z1, bays, slot='Steel', leg=0.3, brace=0.14, legs=4, kind='box', rings=True):
    """A tapering tower section: legs, rings and crossed braces in each bay."""
    out = []
    phase = math.pi / legs

    def corner(i, t):
        half = half_low + (half_high - half_low) * t
        return polar(half / math.cos(math.pi / legs), phase + TAU * i / legs, z0 + (z1 - z0) * t)

    for i in range(legs):
        out.append(beam(corner(i, 0.0), corner(i, 1.0), leg, leg, slot, kind=kind))
        for b in range(bays):
            t0, t1 = b / bays, (b + 1) / bays
            out.append(beam(corner(i, t0), corner(i + 1, t1), brace, brace, slot, caps=False))
            out.append(beam(corner(i + 1, t0), corner(i, t1), brace, brace, slot, caps=False))
            if rings:
                out.append(beam(corner(i, t1), corner(i + 1, t1), brace, brace, slot, caps=False))
    return out


def pipe_run(points, radius, slot='White', joints=6.0, supports=None):
    """A pipe with a flange every so often."""
    out = [pipe(points, radius, slot, 2.5 * radius, 14)]
    for a, b in zip(points, points[1:]):
        a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
        length = np.linalg.norm(b - a)
        for i in range(1, int(length / joints)):
            c = a + (b - a) * i * joints / length
            d = (b - a) / length
            out.append(cylinder(c - d * 0.04, c + d * 0.04, 1.35 * radius, 'Metal', 16))
    return out


def lamp_head(centre, direction, width=0.5, height=0.35, slot='Dark'):
    """A floodlight: a housing and its glowing face."""
    centre, d = np.asarray(centre, dtype=float), np.asarray(direction, dtype=float)
    d = d / np.linalg.norm(d)
    side = np.cross((0.0, 0.0, 1.0), d)
    side /= np.linalg.norm(side)
    up = np.cross(d, side)
    turn = np.column_stack([d, side, up])
    return [box(centre, (0.2, width, height), slot, 0.02, turn, 1), box(centre + d * 0.101, (0.01, width * 0.88, height * 0.84), 'Lamp', 0.0, turn)]


# --- The pad ----------------------------------------------------------------------------


def pad_mound():
    """The mound's two halves on either side of the flame trench, the ramp, the trench's floor."""
    m = Model()
    z, s, low = HARDSTAND, SLOPE, -1.5
    foot = s * (z - low)
    for side in (-1.0, 1.0):
        inner, outer = side * TRENCH, side * TOP_X
        # Top, in two strips: a brick-paved one by the trench, the hardstand.
        strip = side * (TRENCH + 6.0)
        m.add(quad((inner, -TOP_Y, z), (strip, -TOP_Y, z), (strip, TOP_Y, z), (inner, TOP_Y, z), 'Brick', (0, 0, 1), 3.0))
        m.add(quad((strip, -TOP_Y, z), (outer, -TOP_Y, z), (outer, TOP_Y, z), (strip, TOP_Y, z), 'Hardstand', (0, 0, 1), 4.0))
        # Sides.
        far = outer + side * foot
        m.add(quad((outer, -TOP_Y, z), (outer, TOP_Y, z), (far, TOP_Y + foot, low), (far, -TOP_Y - foot, low), 'Slope', (side, 0, 0.5), 5.0))
        for end in (-1.0, 1.0):
            y, yf = end * TOP_Y, end * (TOP_Y + foot)
            m.add(quad((inner, y, z), (outer, y, z), (far, yf, low), (inner, yf, low), 'Slope', (0, end, 0.5), 5.0))
            # The trench's wing wall under the slope.
            m.add(quad((inner, y, z), (inner, y, low), (inner, yf, low), (inner, yf, low + 0.01), 'Concrete', (-side, 0, 0), 3.0))
        m.add(quad((inner, -TOP_Y, low), (inner, TOP_Y, low), (inner, TOP_Y, z), (inner, -TOP_Y, z), 'Firebrick', (-side, 0, 0), 2.0))
        # A kerb along the trench, and one round the mound's top.
        m.add(box((inner + side * 0.25, 0.0, z + 0.15), (0.5, 2.0 * TOP_Y, 0.3), 'Concrete', 0.03))
        m.add(box((outer - side * 0.2, 0.0, z + 0.12), (0.3, 2.0 * TOP_Y, 0.24), 'Concrete', 0.03) if side > 0.0 else
              [box((outer - side * 0.2, 0.5 * (a + b), z + 0.12), (0.3, b - a, 0.24), 'Concrete', 0.03) for a, b in ((-TOP_Y, RAMP_Y[0]), (RAMP_Y[1], TOP_Y))])
        for end in (-1.0, 1.0):
            m.add(box((0.5 * (inner + outer), end * (TOP_Y - 0.15), z + 0.12), (TOP_X - TRENCH, 0.3, 0.24), 'Concrete', 0.03))
    # The trench's floor, out to both ends and beyond as aprons.
    m.add(quad((-TRENCH, -TOP_Y - 60.0, 0.12), (TRENCH, -TOP_Y - 60.0, 0.12), (TRENCH, TOP_Y + 60.0, 0.12), (-TRENCH, TOP_Y + 60.0, 0.12), 'Firebrick', (0, 0, 1), 4.0))
    for side in (-1.0, 1.0):
        m.add(box((side * (TRENCH + 0.3), 0.0, -0.2), (0.6, 2.0 * TOP_Y + 120.0, 1.2), 'Concrete', 0.04))
    # The ramp up from the west.
    x0, x1 = -TOP_X, -TOP_X - RAMP_LENGTH
    y0, y1 = RAMP_Y
    m.add(quad((x0, y0, z), (x0, y1, z), (x1, y1, 0.1), (x1, y0, 0.1), 'Hardstand', (0, 0, 1), 5.0))
    for y, end in ((y0, -1.0), (y1, 1.0)):
        m.add(quad((x0 + 2.0, y, z), (x1, y, 0.1), (x1, y + end * s * (0.1 - low), low), (x0 + 2.0, y + end * foot, low), 'Slope', (0, end, 0.5), 5.0))
        m.add(beam((x0, y - end * 0.2, z + 0.12), (x1, y - end * 0.2, 0.22), 0.3, 0.35, 'Concrete'))
    # Crane rails and tie-down pits on the hardstand.
    for x in (-30.0, -36.0, 30.0, 36.0):
        m.add(beam((x, -TOP_Y + 4.0, z + 0.02), (x, TOP_Y - 4.0, z + 0.02), 0.12, 0.1, 'Metal'))
        m.add(box((x, 0.0, z + 0.005), (0.7, 2.0 * TOP_Y - 8.0, 0.03), 'Concrete', 0.0))
    for x in (-44.0, 18.0, 24.0, 44.0):
        for y in (-32.0, -12.0, 12.0, 32.0):
            if x < -40.0 and y < -20.0:
                continue
            m.add(box((x, y, z + 0.02), (1.4, 1.4, 0.06), 'Grating', 0.01))
    return m


def flame_deflector():
    """The ridge under the launch table that turns the flames both ways along the trench."""
    m = Model()
    half = TRENCH - 0.25
    ridge, reach = 8.2, 15.0
    steps = 12
    profile = [(0.0, ridge)]
    for i in range(1, steps + 1):
        t = i / steps
        y = reach * t
        profile.append((y, 0.15 + (ridge - 0.15) * (1.0 - t) ** 1.9))
    for end in (-1.0, 1.0):
        points = [(end * y, z) for y, z in profile]
        length = [0.0]
        for (a, b), (c, d) in zip(points, points[1:]):
            length.append(length[-1] + math.hypot(c - a, d - b))
        v, f, uv = [], [], []
        columns = 8
        for (y, z), l in zip(points, length):
            for i in range(columns + 1):
                v.append((-half + 2.0 * half * i / columns, y, z))
        for j in range(len(points) - 1):
            for i in range(columns):
                q = (j * (columns + 1) + i, j * (columns + 1) + i + 1, (j + 1) * (columns + 1) + i + 1, (j + 1) * (columns + 1) + i)
                f.append(q)
                uv.append([(v[k][0], length[k // (columns + 1)]) for k in q])
        m.add(Piece(v, f, uv, 'Refractory').looking((0.0, end, 1.0)))
        for side in (-1.0, 1.0):
            outline = [(side * half, y, z) for y, z in points] + [(side * half, 0.0, 0.1)]
            f = [(len(outline) - 1, i, i + 1) for i in range(len(outline) - 2)]
            m.add(Piece(outline, f, None, 'Steel', False).looking((side, 0.0, 0.0)))
            m.add([beam((side * (half + 0.05), end * y, 0.1), (side * (half + 0.05), end * y, z - 0.05), 0.25, 0.25, 'Steel') for y, z in profile[1:9:2]])
    m.add(cylinder((-half, 0.0, ridge), (half, 0.0, ridge), 0.28, 'Refractory', 16))
    # Water pipes along the crest.
    for end in (-1.0, 1.0):
        m.add(cylinder((-TRENCH, end * 1.2, ridge + 0.75), (TRENCH, end * 1.2, ridge + 0.75), 0.16, 'Metal', 12))
    return m


def launch_table():
    """The steel platform across the trench, with a hole for the flames."""
    m = Model()
    x1, y1, o = 12.5, 10.0, OPENING
    top, bottom = TABLE, HARDSTAND + 0.15
    # Deck round the hole.
    for x0, x2, y0, y2 in ((-x1, x1, o, y1), (-x1, x1, -y1, -o), (-x1, -o, -o, o), (o, x1, -o, o)):
        m.add(slab(x0, x2, y0, y2, top - 0.08, top, 'DeckPlate', 2.0))
    # Box girders: the outer frame and the four round the hole.
    for y in (-y1 + 0.35, -o - 0.4, o + 0.4, y1 - 0.35):
        m.add(box((0.0, y, 0.5 * (top + bottom) - 0.05), (2.0 * x1 - 0.1, 0.7, top - bottom - 0.12), 'Steel', 0.03))
        for x in np.arange(-x1 + 1.2, x1 - 1.0, 1.45):
            m.add(box((x, y, 0.5 * (top + bottom) - 0.05), (0.04, 0.96, top - bottom - 0.2), 'Steel', 0.0))
    for x in (-x1 + 0.35, -o - 0.4, o + 0.4, x1 - 0.35):
        m.add(box((x, 0.0, 0.5 * (top + bottom) - 0.06), (0.7, 2.0 * y1 - 0.1, top - bottom - 0.16), 'Steel', 0.03))
        for y in np.arange(-y1 + 1.2, y1 - 1.0, 1.45):
            m.add(box((x, y, 0.5 * (top + bottom) - 0.06), (0.96, 0.04, top - bottom - 0.24), 'Steel', 0.0))
    # Heat-scarred lining of the hole, flaring downwards.
    for i in range(4):
        turn = rot_z(0.5 * math.pi * i)
        m.add(quad((-o, o, top + 0.02), (o, o, top + 0.02), (o + 0.35, o + 0.35, bottom - 1.2), (-o - 0.35, o + 0.35, bottom - 1.2), 'Scorched', (0, -1, 0), 1.0).moved(turn))
        m.add(box((0.0, o + 0.3, top + 0.06), (2.0 * o + 1.2, 0.6, 0.12), 'Scorched', 0.02).moved(turn))
    # Deluge nozzles ("rainbirds") on the deck, with their feed ring.
    feed = [(o + 2.6, -o - 2.6, top + 0.35), (o + 2.6, o + 2.6, top + 0.35), (-o - 2.6, o + 2.6, top + 0.35), (-o - 2.6, -o - 2.6, top + 0.35), (o + 2.6, -o - 2.6, top + 0.35)]
    m.add(pipe_run(feed, 0.22, 'Steel', 3.0))
    for i in range(8):
        a = TAU * (i + 0.5) / 8
        r = (o + 2.6) / max(abs(math.cos(a)), abs(math.sin(a)))
        x, y = r * math.cos(a), r * math.sin(a)
        inward = -np.array([math.cos(a), math.sin(a), 0.0])
        base = np.array([x, y, top + 0.35])
        m.add(cylinder(base, base + (0, 0, 0.9), 0.17, 'Steel', 14))
        m.add(pipe([base + (0, 0, 0.8), base + (0, 0, 1.25), base + (0, 0, 1.3) + inward * 0.6], 0.2, 'Steel', 0.35, 14))
        m.add(cylinder(base + (0, 0, 1.3) + inward * 0.55, base + (0, 0, 1.24) + inward * 0.95, 0.2, 'Metal', 16, 0.0, 0.3))
        m.add(flange(base + (0, 0, 0.2), (0, 0, 1), 0.3, 0.1, 'Metal', 8))
    # Rails round the deck (gaps on the tower's side and over the trench's stairs), feet, steps.
    z = top
    m.add(handrail([(-x1 + 0.2, -3.0, z), (-x1 + 0.2, -y1 + 0.2, z), (x1 - 0.2, -y1 + 0.2, z), (x1 - 0.2, y1 - 0.2, z), (-x1 + 0.2, y1 - 0.2, z), (-x1 + 0.2, 3.0, z)]))
    for x in (-x1 + 1.2, x1 - 1.2):
        for y in (-y1 + 1.0, y1 - 1.0):
            m.add(box((x, y, HARDSTAND + 0.1), (2.2, 1.9, 0.3), 'Concrete', 0.04))
    m.add(stairs((-x1 - 2.6, -2.0, HARDSTAND), (-x1, -2.0, top), 1.4, (0, 1, 0)))
    m.add(stairs((x1 + 2.6, 2.0, HARDSTAND), (x1, 2.0, top), 1.4, (0, 1, 0)))
    return m


def hold_down():
    """One of the four arms that hold the vessel: the origin at its hinge, x towards the vessel."""
    m = Model()
    for s in (-1.0, 1.0):
        outline = [(-0.55, 0.0), (0.35, 0.0), (0.5, 0.55), (0.75, 1.15), (1.15, 1.35), (1.15, 1.62), (0.45, 1.7), (-0.1, 1.15), (-0.45, 0.45)]
        v = [(x, s * 0.32 + t, z) for t in (-0.05, 0.05) for x, z in outline]
        n = len(outline)
        f = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)] + [tuple(range(n)), tuple(range(n, 2 * n))]
        m.add(Piece(v, f, None, 'Steel', False))
    m.add(box((0.15, 0.0, 0.7), (0.5, 0.62, 0.9), 'Steel', 0.03), box((1.0, 0.0, 1.47), (0.42, 0.56, 0.22), 'Metal', 0.02))
    m.add(box((1.2, 0.0, 1.3), (0.16, 0.5, 0.42), 'Scorched', 0.02))
    m.add(cylinder((0.0, -0.45, 0.2), (0.0, 0.45, 0.2), 0.16, 'Metal', 20, 0.015))
    m.add(cylinder((-0.45, 0.0, 0.1), (-0.1, 0.0, 0.95), 0.11, 'Metal', 16, 0.01))
    return m


def hold_down_base():
    """What it is hinged on (slides in and out on the deck to fit the vessel)."""
    m = Model()
    m.add(box((-0.2, 0.0, -0.05), (1.8, 1.2, 0.16), 'Steel', 0.02))
    # The beam it runs on, out over the hole from the deck.
    m.add(box((-3.3, 0.0, -0.5), (7.6, 0.9, 0.8), 'Steel', 0.03), box((0.52, 0.0, -0.5), (0.08, 1.0, 0.9), 'Scorched', 0.02))
    for x in np.arange(-6.4, 0.3, 1.1):
        m.add(box((x, 0.0, -0.5), (0.05, 1.06, 0.8), 'Steel', 0.0))
    for s in (-1.0, 1.0):
        m.add(box((-3.3, s * 0.36, -0.08), (7.4, 0.1, 0.06), 'Metal', 0.0))
    for s in (-1.0, 1.0):
        m.add(box((0.0, s * 0.45, 0.17), (0.5, 0.08, 0.42), 'Steel', 0.03))
        m.add(bolt_ring((-0.8, s * 0.42, 0.03), (0, 0, 1), 0.08, 4, 0.025))
    m.add(cylinder((-0.85, 0.0, 0.12), (-0.45, 0.0, 0.14), 0.15, 'White', 16, 0.01))
    return m


def pad_furniture():
    """Rails, lights and small things on the mound."""
    m = Model()
    z = HARDSTAND
    for side in (-1.0, 1.0):
        x = side * (TRENCH + 0.25)
        for a, b in ((-TOP_Y, -11.0), (11.0, TOP_Y)):
            m.add(handrail([(x, a, z + 0.3), (x, b, z + 0.3)], spacing=2.5))
        if side > 0.0:
            m.add(handrail([(x, -TOP_Y, z + 0.3), (TOP_X - 0.2, -TOP_Y + 0.15, z + 0.24), (TOP_X - 0.2, TOP_Y - 0.15, z + 0.24), (x, TOP_Y, z + 0.3)], spacing=2.5))
        else:
            m.add(handrail([(x, -TOP_Y, z + 0.3), (-TOP_X + 0.2, -TOP_Y + 0.15, z + 0.24), (-TOP_X + 0.2, RAMP_Y[0], z + 0.24)], spacing=2.5))
            m.add(handrail([(-TOP_X + 0.2, RAMP_Y[1], z + 0.24), (-TOP_X + 0.2, TOP_Y - 0.15, z + 0.24), (x, TOP_Y, z + 0.3)], spacing=2.5))
    # Equipment: shelters, junction boxes, hose reels, pipe to the table.
    for x, y, sx, sy, sz in ((28.0, 34.0, 8.0, 4.0, 3.2), (40.0, 20.0, 4.0, 10.0, 3.6), (-40.0, 36.0, 10.0, 4.0, 3.4), (20.0, -36.0, 6.0, 3.0, 2.8)):
        m.add(box((x, y, z + 0.5 * sz), (sx, sy, sz), 'Cladding', 0.03), box((x, y, z + sz + 0.08), (sx + 0.5, sy + 0.5, 0.16), 'Concrete', 0.02))
        m.add(box((x, y - 0.5 * sy - 0.02, z + 1.05), (0.95, 0.06, 2.1), 'Dark', 0.01))
        m.add(box((x + 0.3 * sx, y, z + sz + 0.6), (1.3, 1.1, 0.9), 'White', 0.04))
    for x, y in ((14.5, 14.0), (14.5, -14.0), (-14.5, 18.0), (-14.5, -18.0), (34.0, -10.0), (-34.0, 10.0)):
        m.add(box((x, y, z + 0.75), (0.9, 0.45, 1.5), 'White', 0.03), box((x, y, z + 0.06), (1.2, 0.8, 0.12), 'Concrete', 0.02))
    for y in (-6.0, -7.2, 6.0):
        m.add(pipe_run([(46.0, y * 3.0, z + 0.5), (24.0, y * 3.0, z + 0.5), (24.0, y, z + 0.5), (12.6, y, z + 0.5)], 0.22, 'White', 5.0))
        for x in (44.0, 36.0, 28.0, 18.0):
            m.add(box((x, y * 3.0 if x > 24.0 else y, z + 0.14), (0.35, 0.9, 0.28), 'Concrete', 0.02))
    # The stairs up the mound's north-east side.
    y = TOP_Y
    m.add(stairs((30.0, y + SLOPE * z + 0.2, 0.1), (30.0, y, z), 2.0, (1, 0, 0)))
    return m


# --- The service tower ------------------------------------------------------------------

STOREY = 8.0


def tower_storey():
    """One storey (two floors) of the service tower. Its front faces east, towards the vessel."""
    m = Model()
    h, s = STOREY, TOWER_HALF - 0.25
    for x in (-s, s):
        for y in (-s, s):
            m.add(beam((x, y, 0.0), (x, y, h), 0.5, 0.5, 'Steel', kind='I'))
            m.add(box((x, y, 0.15), (0.7, 0.7, 0.05), 'Steel', 0.0))
    for y in (-1.6, 1.6):
        m.add(beam((-s, y, 0.0), (-s, y, h), 0.3, 0.3, 'Steel', kind='I'))
    for level in (0.0, 4.0):
        for a, b in (((-s, -s), (s, -s)), ((s, -s), (s, s)), ((s, s), (-s, s)), ((-s, s), (-s, -s))):
            m.add(beam((*a, level), (*b, level), 0.28, 0.45, 'Steel', kind='I'))
        for x in (-2.4, 0.0, 2.4):
            m.add(beam((x, -s, level - 0.05), (x, s, level - 0.05), 0.16, 0.26, 'Steel', kind='I'))
        # Floor: all but the stairwell (north) and the lift (south-west).
        for x0, x1, y0, y1 in ((-s, s, -1.0, 1.6), (-1.2, s, -s, -1.0), (2.7, s, 1.6, s), (-s, -2.7, 1.6, s)):
            m.add(slab(x0, x1, y0, y1, level + 0.23, level + 0.28, 'Grating', 2.5))
        f = level + 0.28
        m.add(handrail([(s + 0.1, -s, f), (s + 0.1, s, f)]), handrail([(-s, s + 0.1, f), (s, s + 0.1, f)]), handrail([(-s - 0.1, -s, f), (-s - 0.1, s, f)]))
        m.add(handrail([(-1.2, -s - 0.1, f), (s, -s - 0.1, f)]), handrail([(-2.7, 1.6, f), (2.7, 1.6, f)]))
    # Crossed braces on three sides, K braces on the front so that the arms have room.
    for side in (-1.0, 1.0):
        for z in (0.0, 4.0):
            m.add(beam((-s, side * s, z + 0.2), (s, side * s, z + 3.8), 0.2, 0.2, 'Steel'), beam((s, side * s, z + 0.2), (-s, side * s, z + 3.8), 0.2, 0.2, 'Steel'))
    for y0, y1 in ((-s, -1.6), (1.6, s)):
        m.add(beam((-s, y0, 0.2), (-s, y1, 7.8), 0.18, 0.18, 'Steel'), beam((-s, y1, 0.2), (-s, y0, 7.8), 0.18, 0.18, 'Steel'))
    for side in (-1.0, 1.0):
        m.add(beam((s, side * s, 0.2), (s, side * 2.9, 3.8), 0.2, 0.2, 'Steel'), beam((s, side * s, 7.8), (s, side * 2.9, 4.2), 0.2, 0.2, 'Steel'))
    # Stairs: two flights side by side.
    m.add(stairs((-2.6, 2.4, 0.28), (2.6, 2.4, 4.28), 1.0, (0, 1, 0)), stairs((2.6, 3.8, 4.28), (-2.6, 3.8, 8.28), 1.0, (0, 1, 0)))
    # The lift.
    m.add(slab(-4.4, -1.3, -4.4, -1.2, 0.0, h, 'Corrugated', 2.0, bottom=False))
    for level in (0.28, 4.28):
        m.add(box((-1.28, -2.8, level + 1.1), (0.06, 1.3, 2.2), 'Dark', 0.01))
    for x in (-4.45, -1.25):
        for y in (-4.45, -1.15):
            m.add(beam((x, y, 0.0), (x, y, h), 0.14, 0.14, 'Steel', caps=False))
    # Pipes and cable trays up the south side.
    for x, r, slot in ((0.0, 0.2, 'White'), (0.6, 0.2, 'White'), (1.15, 0.14, 'Metal'), (1.5, 0.1, 'Red'), (1.85, 0.14, 'White')):
        m.add(cylinder((x, -s - 0.55, 0.0), (x, -s - 0.55, h), r, slot, 14))
        for z in (2.0, 6.0):
            m.add(cylinder((x, -s - 0.55, z - 0.06), (x, -s - 0.55, z + 0.06), r * 1.3, 'Metal', 14))
    for z in (2.0, 6.0):
        m.add(beam((-0.4, -s - 0.3, z), (4.4, -s - 0.3, z), 0.12, 0.14, 'Steel'))
        m.add(beam((-0.3, -s, z), (-0.3, -s - 0.4, z), 0.1, 0.1, 'Steel'), beam((4.3, -s, z), (4.3, -s - 0.4, z), 0.1, 0.1, 'Steel'))
    m.add(beam((3.3, -s - 0.5, 0.0), (3.3, -s - 0.5, h), 0.6, 0.16, 'Metal', up=(0, 1, 0), kind='C'))
    for k in range(5):
        m.add(cylinder((3.1 + 0.1 * k, -s - 0.5, 0.0), (3.1 + 0.1 * k, -s - 0.5, h), 0.035, 'Rubber', 6))
    # Lamps under the floors.
    for x, y in ((s - 0.4, s - 0.6), (s - 0.4, -s + 0.6), (-s + 0.5, 0.0)):
        for z in (3.6, 7.6):
            m.add(box((x, y, z), (0.16, 0.9, 0.1), 'White', 0.01), box((x, y, z - 0.055), (0.12, 0.8, 0.01), 'Lamp', 0.0))
    return m


def tower_base():
    """The tower's foot on the hardstand (the first storey stands on it)."""
    m = Model()
    s = TOWER_HALF
    m.add(box((0.0, 0.0, 0.15), (2.0 * s + 2.0, 2.0 * s + 2.0, 0.5), 'Concrete', 0.05))
    for x in (-s + 0.25, s - 0.25):
        for y in (-s + 0.25, s - 0.25):
            m.add(box((x, y, 0.5), (1.1, 1.1, 0.2), 'Steel', 0.02), bolt_ring((x, y, 0.6), (0, 0, 1), 0.46, 8, 0.04))
    m.add(box((-s - 3.2, 0.0, 1.8), (4.4, 7.0, 3.6), 'Cladding', 0.04), box((-s - 3.2, 0.0, 3.7), (4.9, 7.5, 0.2), 'Concrete', 0.02))
    m.add(box((-s - 5.42, -1.5, 1.1), (0.06, 1.0, 2.2), 'Dark', 0.01), box((-s - 5.42, 1.8, 1.4), (0.06, 2.2, 2.6), 'Metal', 0.01))
    return m


def tower_top():
    """Roof, lift motor house, hammerhead crane and the lightning rod."""
    m = Model()
    s = TOWER_HALF - 0.25
    m.add(slab(-s - 0.1, s + 0.1, -s - 0.1, s + 0.1, 0.0, 0.28, 'DeckPlate', 2.5))
    m.add(handrail([(-s, -s, 0.28), (s, -s, 0.28), (s, s, 0.28), (-s, s, 0.28), (-s, -s, 0.28)]))
    m.add(box((-2.8, -2.8, 1.7), (3.6, 3.6, 2.9), 'Corrugated', 0.03), box((-2.8, -2.8, 3.2), (3.9, 3.9, 0.16), 'Steel', 0.02))
    m.add(box((-2.0, 3.0, 1.5), (4.4, 2.6, 2.5), 'Corrugated', 0.03), box((-2.0, 3.0, 2.8), (4.7, 2.9, 0.14), 'Steel', 0.02))
    # The crane: a slewing mast and a lattice jib over the vessel.
    m.add(Model().add(lattice(0.9, 0.9, 0.28, 7.0, 3, leg=0.22, brace=0.1)).moved(None, (2.2, 0.0, 0.0)))
    m.add(cylinder((2.2, 0.0, 7.0), (2.2, 0.0, 7.6), 1.2, 'Dark', 28, 0.03))
    w, low, high = 0.8, 7.7, 9.2
    x0, x1 = -9.0, 24.0
    for y in (-w, w):
        m.add(beam((x0, y, low), (x1, y, low), 0.18, 0.22, 'Yellow'))
    m.add(beam((x0, 0.0, high), (x1 - 2.0, 0.0, high), 0.18, 0.2, 'Yellow'))
    count = 18
    for i in range(count):
        a, b = x0 + (x1 - x0) * i / count, x0 + (x1 - x0) * (i + 1) / count
        middle = min(0.5 * (a + b), x1 - 2.0)
        for y in (-w, w):
            m.add(beam((a, y, low), (middle, 0.0, high), 0.08, 0.08, 'Yellow', caps=False), beam((middle, 0.0, high), (b, y, low), 0.08, 0.08, 'Yellow', caps=False))
        m.add(beam((a, -w, low), (a, w, low), 0.07, 0.07, 'Yellow', caps=False))
    m.add(box((x0 + 1.4, 0.0, low - 0.7), (2.4, 1.8, 1.5), 'Concrete', 0.04), box((3.9, 1.35, 7.2), (1.4, 1.2, 1.7), 'White', 0.04), box((4.45, 1.35, 7.35), (0.36, 1.06, 0.9), 'Glass', 0.01))
    m.add(box((15.0, 0.0, low - 0.25), (1.5, 1.5, 0.4), 'Dark', 0.03), cylinder((15.0, 0.2, low - 4.0), (15.0, 0.2, low - 0.3), 0.02, 'Dark', 6), cylinder((15.0, -0.2, low - 4.0), (15.0, -0.2, low - 0.3), 0.02, 'Dark', 6))
    m.add(box((15.0, 0.0, low - 4.3), (0.35, 0.5, 0.7), 'Yellow', 0.04))
    # The rod.
    m.add(Model().add(lattice(0.8, 0.3, 0.28, 14.0, 7, leg=0.12, brace=0.06, legs=3)).moved(None, (-3.4, 3.4, 0.0)))
    m.add(cylinder((-3.4, 3.4, 14.0), (-3.4, 3.4, 22.0), 0.12, 'White', 10, 0.0, 0.05))
    m.add(ellipsoid((-3.4, 3.4, 14.2), (0.22, 0.22, 0.3), 'Beacon', 12, 8), ellipsoid((x1 - 0.2, 0.0, low + 0.35), (0.16, 0.16, 0.22), 'Beacon', 10, 6))
    return m


ARM = 10.5  # an arm's fixed part


def _truss(length, half_width, height, slot='Steel', bays=6, chord=0.16, brace=0.08, floor=None):
    out = []
    for y in (-half_width, half_width):
        for z in (0.0, height):
            out.append(beam((0.0, y, z), (length, y, z), chord, chord, slot))
        for i in range(bays + 1):
            x = length * i / bays
            out.append(beam((x, y, 0.0), (x, y, height), brace, brace, slot, caps=False))
            if i < bays:
                x1 = length * (i + 1) / bays
                a, b = (0.0, height) if i % 2 else (height, 0.0)
                out.append(beam((x, y, a), (x1, y, b), brace, brace, slot, caps=False))
    for i in range(bays + 1):
        x = length * i / bays
        for z in (0.0, height):
            out.append(beam((x, -half_width, z), (x, half_width, z), brace, brace, slot, caps=False))
        if i < bays:
            out.append(beam((x, -half_width, height), (length * (i + 1) / bays, half_width, height), brace, brace, slot, caps=False))
    if floor:
        out += slab(0.0, length, -half_width, half_width, 0.09, 0.13, floor, 1.5)
    return out


def crew_arm():
    """The covered walkway to the capsule: origin at its hinge on the tower's front, x towards the
    vessel, its floor at z = 0."""
    m = Model()
    w, h, length = 1.25, 2.5, ARM
    m.add(Model().add(_truss(length, w + 0.1, h + 0.35, 'Steel', 7, 0.2, 0.1)).moved(None, (0.0, 0.0, -0.3)))
    m.add(slab(0.0, length, -w, w, -0.06, 0.0, 'Grating', 1.5))
    for y, side in ((-w, -1.0), (w, 1.0)):
        m.add(slab(0.3, length, y - 0.03, y + 0.03, 0.0, 0.95, 'White', 1.5), slab(0.3, length, y - 0.03, y + 0.03, 1.75, h, 'White', 1.5), slab(0.3, length, y - 0.015, y + 0.015, 0.95, 1.75, 'Glass', 1.5))
        for i in range(8):
            m.add(beam((0.3 + (length - 0.3) * i / 7, y, 0.0), (0.3 + (length - 0.3) * i / 7, y, h), 0.09, 0.09, 'White'))
    m.add(slab(0.0, length, -w - 0.15, w + 0.15, h, h + 0.08, 'White', 1.5))
    for i in range(5):
        m.add(box((1.2 + 2.0 * i, 0.0, h - 0.04), (0.9, 0.14, 0.05), 'Lamp', 0.0))
    m.add(cylinder((0.0, 0.0, -0.6), (0.0, 0.0, h + 0.5), 0.22, 'Metal', 20, 0.02))
    for z in (-0.35, h + 0.2):
        m.add(box((-0.1, 0.0, z), (0.8, 1.0, 0.3), 'Steel', 0.03))
    return m


def crew_arm_end():
    """The room at its end, sliding out to the capsule's side (x = 0: its far end, at the vessel)."""
    m = Model()
    w, h, length = 1.55, 2.75, 4.2
    m.add(slab(-length, -0.45, -w, w, -0.2, -0.05, 'Steel', 1.4))
    for y in (-w, w):
        m.add(slab(-length, -0.45, y - 0.05, y + 0.05, -0.05, h, 'White', 1.4))
    m.add(slab(-length, -0.45, -w - 0.05, w + 0.05, h, h + 0.12, 'White', 1.4))
    for x in (-length, -0.45):
        for y in (-w, w):
            m.add(beam((x, y, -0.2), (x, y, h + 0.1), 0.16, 0.16, 'Steel'))
        m.add(beam((x, -w, h + 0.06), (x, w, h + 0.06), 0.16, 0.2, 'Steel'))
    # The soft seal.
    for i, x in enumerate((-0.38, -0.22, -0.06)):
        k = 0.96 - 0.03 * i
        for a, b in (((-w, 0.0), (w, 0.0)), ((w, 0.0), (w, h)), ((w, h), (-w, h)), ((-w, h), (-w, 0.0))):
            m.add(beam((x, a[0] * k, a[1] * k + 0.05), (x, b[0] * k, b[1] * k + 0.05), 0.2, 0.22, 'Rubber'))
    m.add(box((-2.3, w + 0.06, 1.35), (1.3, 0.04, 0.9), 'Glass', 0.01), box((-2.3, -w - 0.06, 1.35), (1.3, 0.04, 0.9), 'Glass', 0.01))
    m.add(box((-2.3, 0.0, h + 0.5), (1.7, 1.2, 0.75), 'White', 0.05), box((-2.0, 0.0, h - 0.03), (1.6, 0.2, 0.05), 'Lamp', 0.0))
    return m


def umbilical_arm():
    """Carries propellant and power to a tank: origin at its hinge, x towards the vessel."""
    m = Model()
    m.add(_truss(ARM, 0.55, 1.2, 'Steel', 8, 0.14, 0.07, 'Grating'))
    m.add(cylinder((0.0, 0.0, -0.3), (0.0, 0.0, 1.5), 0.18, 'Metal', 18, 0.02), box((-0.1, 0.0, -0.15), (0.7, 0.8, 0.25), 'Steel', 0.02), box((-0.1, 0.0, 1.35), (0.7, 0.8, 0.25), 'Steel', 0.02))
    for y, z, r, slot in ((-0.28, 0.42, 0.13, 'White'), (0.1, 0.4, 0.1, 'White'), (0.36, 0.36, 0.07, 'Red'), (0.36, 0.56, 0.05, 'Metal')):
        m.add(cylinder((-0.2, y, z), (ARM, y, z), r, slot, 12))
    return m


def umbilical_end():
    """The sliding boom with the hoses and the plate that meets the vessel (at x = 0)."""
    m = Model()
    m.add(Model().add(_truss(4.6, 0.4, 0.85, 'Metal', 5, 0.1, 0.05)).moved(None, (-5.2, 0.0, 0.18)))
    m.add(box((-0.12, 0.0, 0.5), (0.2, 0.95, 1.1), 'Metal', 0.03), box((-0.45, 0.0, 0.5), (0.5, 0.7, 0.8), 'White', 0.04))
    for y, z, r in ((-0.25, 0.75, 0.11), (0.1, 0.8, 0.09), (0.3, 0.35, 0.06), (-0.1, 0.3, 0.07)):
        m.add(pipe([(-3.4, y * 0.8, 0.35), (-2.6, y, -0.15 - r), (-1.4, y, -0.2 - r), (-0.7, y, z), (-0.2, y, z)], r, 'Blanket', 0.5, 12))
    return m


# --- Round the pad ----------------------------------------------------------------------


def lightning_mast():
    """A 120 m lattice mast with a fibreglass top."""
    m = Model()
    m.add(box((0.0, 0.0, 0.2), (13.0, 13.0, 1.0), 'Concrete', 0.08))
    levels = [(0.7, 5.0), (24.0, 3.9), (46.0, 3.0), (66.0, 2.3), (84.0, 1.75), (100.0, 1.35)]
    for (z0, w0), (z1, w1) in zip(levels, levels[1:]):
        m.add(lattice(w0, w1, z0, z1, 3, leg=0.07 * w0 + 0.12, brace=0.16))
        m.add(handrail([(x * w1, y * w1, z1) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))], spacing=3.0), slab(-w1, w1, -w1, w1, z1 - 0.1, z1, 'Grating', 4.0))
    m.add(lathe([(0.0, 100.0), (0.75, 100.0), (0.7, 108.0), (0.42, 121.0), (0.0, 121.2)], 'White', 20), ladder(0.0, -0.2, 0.7, 100.0, 0.0, -1.0))
    m.add(cylinder((0.0, 0.0, 121.0), (0.0, 0.0, 124.0), 0.06, 'Metal', 8))
    for z, w in ((46.0, 3.0), (100.0, 1.35)):
        for x, y in ((-1, -1), (1, 1)):
            m.add(ellipsoid((x * w, y * w, z + 1.35), (0.22, 0.22, 0.3), 'Beacon', 10, 6))
    return m


def wires():
    """The wires between the masts' tops and down to the ground (positions: see cape.json)."""
    m = Model()
    masts = [(-62.0, 90.0), (100.0, 0.0), (-62.0, -92.0)]
    for i in range(3):
        a, b = np.array([*masts[i], 121.0]), np.array([*masts[(i + 1) % 3], 121.0])
        path = [a + (b - a) * t + np.array([0.0, 0.0, -14.0 * 4.0 * t * (1.0 - t)]) for t in np.linspace(0.0, 1.0, 13)]
        m.add(sweep(path, 0.04, 'Dark', 4, caps=False))
        out = np.array([*masts[i], 0.0])
        out = out / np.linalg.norm(out)
        anchor = np.array([*masts[i], 0.0]) + out * 95.0
        for turn in (-0.35, 0.35):
            p = np.array([*masts[i], 0.0]) + rot_z(turn) @ out * 95.0
            path = [a + (p - a) * t + np.array([0.0, 0.0, -5.0 * 4.0 * t * (1.0 - t)]) for t in np.linspace(0.0, 1.0, 9)]
            m.add(sweep(path, 0.04, 'Dark', 4, caps=False), box((p[0], p[1], 0.5), (2.2, 2.2, 1.6), 'Concrete', 0.08))
    return m


def water_tower():
    """The deluge water tank, 60 m up."""
    m = Model()
    m.add(box((0.0, 0.0, 0.2), (17.0, 17.0, 1.0), 'Concrete', 0.08))
    count = 8
    bottom, low = 0.7, 46.0
    for i in range(count):
        a = TAU * i / count
        foot, head = polar(7.6, a, bottom), polar(5.6, a, low + 2.0)
        m.add(cylinder(foot, head, 0.42, 'White', 18))
        for k in range(4):
            t0, t1 = k / 4.0, (k + 1) / 4.0
            b = TAU * (i + 1) / count
            f2, h2 = polar(7.6, b, bottom), polar(5.6, b, low + 2.0)
            p0, p1, q0, q1 = foot + (head - foot) * t0, foot + (head - foot) * t1, f2 + (h2 - f2) * t0, f2 + (h2 - f2) * t1
            m.add(cylinder(p0, q1, 0.06, 'White', 6), cylinder(q0, p1, 0.06, 'White', 6))
            if k < 3:
                m.add(cylinder(p1, q1, 0.13, 'White', 8))
    tank = [(1.3, low - 3.6), (1.8, low - 3.0), (4.2, low - 1.6), (6.0, low + 0.6), (6.6, low + 3.0), (6.6, low + 11.0), (6.2, low + 12.6), (4.4, low + 14.0), (1.8, low + 14.8), (0.0, low + 15.0)]
    smooth = []
    for a, b in zip(tank, tank[1:]):
        smooth += [a]
    smooth.append(tank[-1])
    m.add(lathe(smooth, 'White', 48))
    m.add(cylinder((0.0, 0.0, bottom), (0.0, 0.0, low - 3.0), 1.3, 'White', 28))
    for z in (low + 2.6,):
        m.add(lathe([(6.6, z), (7.9, z), (7.9, z + 0.12), (6.6, z + 0.12)], 'Grating', 48))
        m.add([ring(7.8, 0.03, z + h, 'White', 48, 5) for h in (0.6, 1.15)])
        m.add([beam(polar(7.8, TAU * i / 24, z), polar(7.8, TAU * i / 24, z + 1.15), 0.05, 0.05, 'White', caps=False) for i in range(24)])
    for z in (low + 5.6, low + 8.4):
        m.add(ring(6.62, 0.035, z, 'White', 48, 5))
    m.add(ladder(1.45, 0.0, bottom, low - 3.0, 1.0, 0.0, 'White'), ladder(6.75, 0.0, low + 2.6, low + 12.4, 1.0, 0.0, 'White'))
    m.add(ellipsoid((0.0, 0.0, low + 15.3), (0.25, 0.25, 0.35), 'Beacon', 10, 6))
    m.add(pipe_run([(0.0, 1.0, 2.2), (0.0, 9.5, 2.2), (0.0, 9.5, 0.2)], 0.7, 'White', 4.0))
    return m


def sphere_tank():
    """A vacuum-jacketed sphere for liquid oxygen or hydrogen, 20 m across."""
    m = Model()
    r, z = 10.0, 13.0
    m.add(ellipsoid((0.0, 0.0, z), (r, r, r), 'White', 64, 32))
    m.add(lathe([(11.8, -0.6), (12.2, -0.6), (12.2, 0.4), (11.8, 0.5), (0.0, 0.5)], 'Concrete', 48))
    count = 10
    for i in range(count):
        a, b = TAU * i / count, TAU * (i + 1) / count
        foot, head, q0, q1 = polar(9.9, a, 0.5), polar(9.9, a, z + 1.2), polar(9.9, b, 0.5), polar(9.9, b, z + 1.2)
        m.add(cylinder(foot, head, 0.36, 'White', 16), cylinder(foot + (0, 0, 0.0), foot + (0, 0, 0.25), 0.62, 'Concrete', 16))
        m.add(cylinder(foot + (head - foot) * 0.08, q0 + (q1 - q0) * 0.72, 0.05, 'White', 6), cylinder(q0 + (q1 - q0) * 0.08, foot + (head - foot) * 0.72, 0.05, 'White', 6))
    # A spiral stair as a band with rails, a platform on top, vents.
    path = []
    for i in range(41):
        t = i / 40.0
        height = z - 5.5 + (r + 5.2) * t
        rim = math.sqrt(max(r * r - (height - z) ** 2, 0.4)) + 0.55
        path.append(polar(rim, -1.0 + 3.4 * t, height))
    for a, b in zip(path, path[1:]):
        m.add(beam(a, b, 0.9, 0.08, 'Grating', caps=False))
        out = np.array([a[0], a[1], 0.0]) / max(np.hypot(a[0], a[1]), 0.3) * 0.45
        out2 = np.array([b[0], b[1], 0.0]) / max(np.hypot(b[0], b[1]), 0.3) * 0.45
        m.add(beam(a + out + (0, 0, 1.05), b + out2 + (0, 0, 1.05), 0.05, 0.05, 'White', caps=False), beam(a + out, a + out + (0, 0, 1.05), 0.04, 0.04, 'White', caps=False))
    m.add(lathe([(0.0, z + r + 0.15), (2.2, z + r - 0.05), (2.2, z + r + 0.05), (0.0, z + r + 0.28)], 'Grating', 24))
    m.add([ring(2.15, 0.03, z + r + h, 'White', 24, 5) for h in (0.55, 1.1)], [beam(polar(2.15, TAU * i / 10, z + r), polar(2.15, TAU * i / 10, z + r + 1.1), 0.05, 0.05, 'White', caps=False) for i in range(10)])
    m.add(cylinder((0.4, 0.3, z + r), (0.4, 0.3, z + r + 3.2), 0.18, 'Metal', 14), cylinder((-0.6, -0.2, z + r), (-0.6, -0.2, z + r + 2.0), 0.12, 'Metal', 12))
    m.add(cylinder((0.0, 0.0, z - r - 1.6), (0.0, 0.0, z - r + 0.2), 0.6, 'White', 20), pipe_run([(0.0, 0.0, z - r - 1.3), (0.0, 14.5, z - r - 1.3), (0.0, 14.5, 0.0)], 0.32, 'White', 4.0))
    m.add(box((5.0, 11.4, 2.0), (3.6, 1.6, 3.0), 'White', 0.05))
    return m


def fuel_tank():
    """A horizontal kerosene tank on saddles, 22 m long."""
    m = Model()
    r, half, z = 1.9, 9.0, 3.2
    profile = [(0.0, -half - 1.0), (0.9, -half - 0.85), (1.6, -half - 0.45), (r, -half), (r, half), (1.6, half + 0.45), (0.9, half + 0.85), (0.0, half + 1.0)]
    m.add(Model().add(lathe(profile, 'White', 36)).moved(np.column_stack([(0, 0, -1), (0, 1, 0), (1, 0, 0)]), (0.0, 0.0, z)))
    for x in (-6.0, 0.0, 6.0):
        m.add(box((x, 0.0, 0.9), (0.7, 3.4, 1.9), 'Concrete', 0.04))
        m.add(ring(r + 0.015, 0.05, 0.0, 'Steel', 36, 6).moved(np.column_stack([(0, 0, -1), (0, 1, 0), (1, 0, 0)]), (x, 0.0, z)))
    m.add(box((0.0, 0.0, -0.1), (2.0 * half + 4.0, 6.5, 0.6), 'Concrete', 0.05))
    m.add(cylinder((0.0, 0.0, z + r - 0.1), (0.0, 0.0, z + r + 0.5), 0.45, 'White', 20, 0.02), cylinder((3.0, 0.0, z + r - 0.1), (3.0, 0.0, z + r + 1.4), 0.1, 'Metal', 12))
    m.add(slab(-3.0, 3.0, 0.9, 1.7, z + r + 0.02, z + r + 0.07, 'Grating', 2.0), handrail([(-3.0, 1.7, z + r + 0.07), (3.0, 1.7, z + r + 0.07)], 'White'), ladder(-3.2, 2.0, 0.2, z + r + 1.0, 0.0, 1.0, 'White'))
    m.add(pipe_run([(half - 1.0, 0.0, z - r), (half - 1.0, 0.0, 0.9), (half - 1.0, -5.0, 0.9)], 0.2, 'White', 3.0))
    return m


def pipe_rack():
    """12 m of pipes on low frames (along x)."""
    m = Model()
    for x in (0.0, 6.0):
        for y in (-1.6, 1.6):
            m.add(beam((x, y, -0.3), (x, y, 3.0), 0.24, 0.24, 'Steel', kind='I'), box((x, y, 0.1), (0.7, 0.7, 0.5), 'Concrete', 0.03))
        m.add(beam((x, -1.8, 1.5), (x, 1.8, 1.5), 0.2, 0.26, 'Steel', kind='I'), beam((x, -1.8, 2.9), (x, 1.8, 2.9), 0.2, 0.26, 'Steel', kind='I'))
        m.add(beam((x, -1.6, 0.3), (x, 1.6, 1.4), 0.1, 0.1, 'Steel'))
    for y, z, r, slot in ((-1.1, 1.95, 0.32, 'White'), (-0.2, 1.9, 0.26, 'White'), (0.5, 1.8, 0.16, 'Metal'), (1.0, 1.78, 0.14, 'Red'), (-1.0, 3.2, 0.18, 'White'), (-0.5, 3.18, 0.14, 'Metal'), (1.1, 1.72, 0.0, '')):
        if r:
            m.add(cylinder((0.0, y, z), (12.0, y, z), r, slot, 14), cylinder((3.0 - 0.05, y, z), (3.05, y, z), 1.3 * r, 'Metal', 14))
    m.add(beam((0.0, 0.9, 3.15), (12.0, 0.9, 3.15), 0.7, 0.14, 'Metal', kind='C'))
    return m


def fence():
    """6 m of security fence (along x)."""
    m = Model()
    for x in (0.0, 3.0):
        m.add(cylinder((x, 0.0, -0.3), (x, 0.0, 2.6), 0.04, 'Metal', 8), beam((x, 0.0, 2.55), (x, -0.4, 3.0), 0.05, 0.05, 'Metal'))
    m.add(cylinder((0.0, 0.0, 2.5), (6.0, 0.0, 2.5), 0.025, 'Metal', 6), cylinder((0.0, 0.0, 0.1), (6.0, 0.0, 0.1), 0.02, 'Metal', 6))
    for k in (0.3, 0.65, 1.0):
        m.add(cylinder((0.0, -0.4 * k, 2.55 + 0.45 * k), (6.0, -0.4 * k, 2.55 + 0.45 * k), 0.008, 'Metal', 4))
    v = [(0.0, 0.0, 0.05), (6.0, 0.0, 0.05), (6.0, 0.0, 2.5), (0.0, 0.0, 2.5)]
    m.add(Piece(v, [(0, 1, 2, 3)], [[(0, 0), (6, 0), (6, 2.45), (0, 2.45)]], 'ChainLink', False).looking((0, -1, 0)))
    return m


def floodlights():
    """A 32 m floodlight mast; its lamps look along +x."""
    m = Model()
    m.add(box((0.0, 0.0, 0.1), (3.2, 3.2, 0.9), 'Concrete', 0.05), lattice(1.1, 0.5, 0.5, 30.0, 8, leg=0.14, brace=0.07))
    m.add(slab(-0.9, 1.0, -2.8, 2.8, 30.0, 30.08, 'Grating', 2.0), handrail([(-0.9, -2.8, 30.08), (-0.9, 2.8, 30.08)]), ladder(-0.7, 0.0, 0.5, 30.0, -1.0, 0.0))
    for row in range(3):
        m.add(beam((1.0, -2.8, 30.6 + 0.8 * row), (1.0, 2.8, 30.6 + 0.8 * row), 0.08, 0.08, 'Steel'))
        for i in range(6):
            m.add(lamp_head((1.15, -2.4 + 0.96 * i, 30.6 + 0.8 * row), (1.0, 0.0, -0.32), 0.62, 0.5))
    for y in (-2.8, 2.8):
        m.add(beam((1.0, y, 30.0), (1.0, y, 32.6), 0.1, 0.1, 'Steel'))
    m.add(ellipsoid((0.0, 0.0, 32.9), (0.18, 0.18, 0.26), 'Beacon', 10, 6), beam((0.0, 0.0, 30.0), (0.0, 0.0, 32.7), 0.08, 0.08, 'Steel'))
    return m


def street_lamp():
    m = Model()
    m.add(cylinder((0.0, 0.0, -0.2), (0.0, 0.0, 9.0), 0.11, 'Metal', 10, 0.0, 0.07), pipe([(0.0, 0.0, 8.8), (0.0, 0.0, 9.4), (1.8, 0.0, 9.7)], 0.045, 'Metal', 0.5, 8))
    m.add(box((2.0, 0.0, 9.68), (0.8, 0.28, 0.1), 'Metal', 0.02), box((2.05, 0.0, 9.625), (0.6, 0.22, 0.01), 'Lamp', 0.0), box((0.0, 0.0, 0.1), (0.5, 0.5, 0.4), 'Concrete', 0.03))
    return m


# --- The space center -------------------------------------------------------------------


def _bands(x0, x1, y0, y1, z0, z1, slot, pitch=0.0):
    """Four walls (no roof or floor)."""
    cell = max(6.0, 0.06 * max(x1 - x0, y1 - y0, z1 - z0))
    return [quad((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), slot, (0, -1, 0), cell), quad((x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1), slot, (0, 1, 0), cell),
            quad((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1), slot, (-1, 0, 0), cell), quad((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1), slot, (1, 0, 0), cell)]


def _windows(x0, x1, y, z0, z1, side, columns, rows, slot='Glass', along='x'):
    """A field of windows on a wall facing `side`."""
    out = []
    for i in range(columns):
        for j in range(rows):
            a = x0 + (x1 - x0) * (i + 0.5) / columns
            z = z0 + (z1 - z0) * (j + 0.5) / rows
            size = (0.82 * (x1 - x0) / columns, 0.12, 0.72 * (z1 - z0) / rows)
            centre = (a, y + side * 0.03, z)
            if along == 'y':
                size, centre = (size[1], size[0], size[2]), (y + side * 0.03, a, z)
            out.append(box(centre, size, slot, 0.0))
    return out


def vab():
    """The assembly building: a 130 m high bay, 110 x 130 m, with a low bay to the south. Its doors
    face east, towards the pad."""
    m = Model()
    x, y, h = 55.0, 65.0, 130.0
    m.add(_bands(-x, x, -y, y, -1.0, h, 'Cladding'))
    m.add(quad((-x, -y, h), (x, -y, h), (x, y, h), (-x, y, h), 'Concrete', (0, 0, 1), 9.0))
    # Corner towers and ribs, a darker base, the parapet.
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            m.add(box((sx * x, sy * y, 0.5 * h + 0.6), (9.0, 9.0, h + 2.5), 'White', 0.15))
        for k in (-40.0, -20.0, 0.0, 20.0, 40.0):
            if sx < 0.0:
                m.add(box((sx * (x + 0.4), k, 0.5 * h), (1.0, 2.2, h), 'White', 0.06))
            m.add(box((k, sx * (y + 0.4), 0.5 * h), (2.2, 1.0, h), 'White', 0.06))
    m.add(box((0.0, 0.0, h + 0.9), (2.0 * x + 1.5, 2.0 * y + 1.5, 0.5), 'White', 0.05))
    m.add(_bands(-x - 0.3, x + 0.3, -y - 0.3, y + 0.3, -1.0, 5.0, 'Concrete'))
    # Two tall doors: an inverted T, its leaves in steps, as tall as any rocket here.
    for cy in (-31.0, 31.0):
        m.add(box((x + 0.35, cy, 52.0), (0.9, 25.0, 104.0), 'Dark', 0.05))
        for j in range(7):
            m.add(box((x + 0.95 + 0.12 * (j % 2), cy, 15.0 * j + 7.4), (0.5, 22.5, 14.6), 'DoorPanel', 0.06))
            for k in (-9.0, -4.5, 0.0, 4.5, 9.0):
                m.add(box((x + 1.28 + 0.12 * (j % 2), cy + k, 15.0 * j + 7.4), (0.2, 0.35, 14.2), 'DoorPanel', 0.0))
        for s in (-1.0, 1.0):
            m.add(box((x + 0.8, cy + s * 13.2, 52.5), (1.8, 1.4, 106.0), 'White', 0.08), box((x + 0.8, cy + s * 18.5, 12.0), (0.9, 9.4, 24.0), 'DoorPanel', 0.06))
        m.add(box((x + 0.8, cy, 106.0), (1.8, 27.8, 2.2), 'White', 0.08))
    # A tall glass stair well between the doors.
    m.add(box((x + 0.6, 0.0, 60.0), (1.4, 9.0, 112.0), 'White', 0.08), _windows(-3.8, 3.8, x + 1.35, 6.0, 114.0, 1.0, 3, 28, 'Windows', 'y'))
    # The low bay.
    m.add(_bands(-40.0, 40.0, -y - 75.0, -y, -1.0, 46.0, 'Cladding'), quad((-40.0, -y - 75.0, 46.0), (40.0, -y - 75.0, 46.0), (40.0, -y, 46.0), (-40.0, -y, 46.0), 'Concrete', (0, 0, 1), 9.0))
    m.add(box((0.0, -y - 37.0, 46.5), (81.0, 76.5, 0.5), 'White', 0.05), _bands(-40.3, 40.3, -y - 75.3, -y, -1.0, 4.0, 'Concrete'))
    m.add(_windows(-y - 70.0, -y - 6.0, 40.05, 8.0, 40.0, 1.0, 14, 6, 'Windows', 'y'), _windows(-y - 70.0, -y - 6.0, -40.05, 8.0, 40.0, -1.0, 14, 6, 'Windows', 'y'))
    m.add(box((0.0, -y - 75.2, 14.0), (26.0, 0.8, 28.0), 'DoorPanel', 0.06))
    # Roof: plant, vents, rails, beacons.
    random = np.random.default_rng(4)
    for i in range(26):
        a, b = random.uniform(-44.0, 44.0), random.uniform(-54.0, 54.0)
        size = (random.uniform(3.0, 9.0), random.uniform(3.0, 9.0), random.uniform(1.6, 4.0))
        m.add(box((a, b, h + 0.5 * size[2]), size, 'White' if i % 3 else 'Metal', 0.05))
    for i in range(10):
        a, b = random.uniform(-34.0, 34.0), -y - random.uniform(8.0, 66.0)
        m.add(box((a, b, 47.4), (random.uniform(3.0, 7.0), random.uniform(3.0, 7.0), 2.4), 'White', 0.05))
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            m.add(cylinder((sx * x, sy * y, h + 1.8), (sx * x, sy * y, h + 9.0), 0.12, 'Metal', 8), ellipsoid((sx * x, sy * y, h + 9.2), (0.45, 0.45, 0.6), 'Beacon', 10, 6))
    return m


def launch_control():
    """The control centre: an office block and a firing room with slanted windows facing the pad (east)."""
    m = Model()
    m.add(_bands(-18.0, 10.0, -42.0, 42.0, -1.0, 15.0, 'White'), quad((-18.0, -42.0, 15.0), (10.0, -42.0, 15.0), (10.0, 42.0, 15.0), (-18.0, 42.0, 15.0), 'Concrete', (0, 0, 1), 6.0))
    m.add(box((-4.0, 0.0, 15.3), (29.0, 85.0, 0.7), 'White', 0.05), box((-4.0, 0.0, 0.3), (29.0, 85.0, 1.4), 'Concrete', 0.05))
    for z in (4.6, 8.6, 12.4):
        m.add(_windows(-40.0, 40.0, -18.0, z - 1.4, z + 1.4, -1.0, 24, 1, 'Windows', 'y'))
    m.add(_windows(-40.0, 40.0, 10.0, 3.0, 6.0, 1.0, 24, 1, 'Windows', 'y'))
    # The firing rooms: an overhanging upper floor, windows leaning out, with fins.
    for k in (-27.0, 0.0, 27.0):
        a, b = k - 12.0, k + 12.0
        m.add(box((7.0, k, 17.4), (16.0, 25.0, 5.4), 'White', 0.08), box((7.5, k, 20.4), (19.0, 26.0, 0.7), 'Concrete', 0.05))
        m.add(quad((15.0, a, 9.0), (15.0, b, 9.0), (18.5, b, 20.0), (18.5, a, 20.0), 'Windows', (1, 0, -0.3), 4.0), quad((10.0, a, 9.0), (15.0, a, 9.0), (18.5, a, 20.0), (10.0, a, 20.0), 'White', (0, -1, 0), 4.0))
        m.add(quad((10.0, b, 9.0), (15.0, b, 9.0), (18.5, b, 20.0), (10.0, b, 20.0), 'White', (0, 1, 0), 4.0), quad((10.0, a, 9.0), (15.0, a, 9.0), (15.0, b, 9.0), (10.0, b, 9.0), 'White', (0, 0, -1), 4.0))
        for i in range(9):
            y = a + 24.0 * i / 8
            m.add(beam((15.1, y, 9.0), (18.6, y, 20.0), 0.2, 0.7, 'White', up=(1, 0, 0)))
    m.add(box((-10.0, -20.0, 17.5), (8.0, 10.0, 4.0), 'White', 0.06), box((-10.0, 18.0, 17.0), (6.0, 14.0, 3.0), 'Metal', 0.06))
    for y, r in ((-8.0, 2.4), (4.0, 1.7), (12.0, 1.7)):
        dish = [(r * k / 6.0, 0.5 * r * (k / 6.0) ** 2) for k in range(7)]
        m.add(Model().add(lathe(dish, 'White', 24).looking((0, 0, 1)), lathe([(a, b - 0.05) for a, b in dish], 'White', 24).looking((0, 0, -1)), cylinder((0, 0, 0), (0, 0, 0.75 * r), 0.06, 'Metal', 6)).moved(
            np.column_stack([(0.0, 1.0, 0.0), (-0.64, 0.0, 0.77), (0.77, 0.0, 0.64)]), (-13.0, y, 16.5 + 0.9 * r)))
        m.add(cylinder((-13.0, y, 15.6), (-13.0, y, 16.5 + 0.9 * r), 0.22, 'Metal', 10))
    m.add(box((-19.5, 0.0, 4.2), (4.0, 12.0, 0.5), 'Concrete', 0.05), cylinder((-21.0, -5.0, -0.2), (-21.0, -5.0, 4.0), 0.2, 'White', 12), cylinder((-21.0, 5.0, -0.2), (-21.0, 5.0, 4.0), 0.2, 'White', 12), box((-18.1, 0.0, 1.7), (0.3, 8.0, 3.2), 'Windows', 0.0))
    return m


def engine_lab():
    """Workshops: three bays with saw-tooth roofs, an office wing to the east."""
    m = Model()
    for k in (-1, 0, 1):
        y0, y1 = 22.0 * k - 11.0, 22.0 * k + 11.0
        m.add(_bands(-32.0, 24.0, y0, y1, -1.0, 12.0, 'Corrugated'))
        m.add(quad((-32.0, y0, 12.0), (24.0, y0, 12.0), (24.0, y0 + 6.0, 17.5), (-32.0, y0 + 6.0, 17.5), 'Windows', (0, -1, 0.8), 6.0), quad((-32.0, y0 + 6.0, 17.5), (24.0, y0 + 6.0, 17.5), (24.0, y1, 12.0), (-32.0, y1, 12.0), 'Corrugated', (0, 0.4, 1), 6.0))
        for x in np.arange(-32.0, 24.1, 4.0):
            m.add(beam((x, y0 - 0.05, 12.05), (x, y0 + 6.0, 17.55), 0.16, 0.22, 'White'))
        for t in (0.02, 0.34, 0.67, 0.99):
            m.add(beam((-32.0, y0 + 6.0 * t, 12.05 + 5.5 * t), (24.0, y0 + 6.0 * t, 12.05 + 5.5 * t), 0.12, 0.18, 'White'))
        for x, s in ((-32.0, -1.0), (24.0, 1.0)):
            m.add(Piece([(x, y0, 12.0), (x, y0 + 6.0, 17.5), (x, y1, 12.0)], [(0, 1, 2)], None, 'Corrugated', False).looking((s, 0, 0)))
        m.add(box((-32.2, 22.0 * k, 4.6), (0.6, 10.0, 9.2), 'DoorPanel', 0.05), box((-32.3, 22.0 * k, 9.6), (0.9, 11.4, 0.8), 'White', 0.04))
    m.add(box((32.0, 0.0, 5.0), (16.0, 66.0, 12.0), 'White', 0.08), box((32.0, 0.0, 11.3), (17.0, 67.0, 0.7), 'Concrete', 0.05))
    for z in (3.0, 7.4):
        m.add(_windows(-31.0, 31.0, 40.0, z - 1.2, z + 1.2, 1.0, 20, 1, 'Windows', 'y'))
    m.add(box((-4.0, 0.0, 0.2), (58.0, 67.0, 1.6), 'Concrete', 0.05))
    for x, y in ((-20.0, 5.0), (-6.0, 27.0), (10.0, -17.0)):
        m.add(cylinder((x, y, 12.0), (x, y, 21.0), 0.7, 'Metal', 18))
    return m


STAND_MOUNT = 25.2     # the underside of the stand's thrust block
STAND_OPENING = 4.2    # half the hole in its deck


def _deck(z0, z1):
    """Round three sides of the engine: open to the north, where the flame leaves and the cameras look in."""
    h = STAND_OPENING
    return [slab(-13.5, -h, -10.0, 10.0, z0, z1, 'Concrete', 3.0), slab(h, 13.5, -10.0, 10.0, z0, z1, 'Concrete', 3.0),
            slab(-h, h, -10.0, -h, z0, z1, 'Concrete', 3.0)]


def test_stand():
    """A 34 m concrete and steel stand for firing engines downwards into a flame bucket facing north."""
    m = Model()
    for x in (-10.0, 10.0):
        m.add(slab(x - 2.5, x + 2.5, -9.0, 9.0, -1.0, 20.0, 'Concrete', 3.0))
    m.add(slab(-7.5, 7.5, -9.0, -5.0, -1.0, 20.0, 'Concrete', 3.0), *_deck(20.0, 22.0))
    # The bucket.
    points = [(-5.0, 15.0), (-4.2, 10.0), (-2.0, 5.5), (2.0, 2.4), (7.0, 0.8), (16.0, 0.3), (30.0, 0.15)]
    for (a, b), (c, d) in zip(points, points[1:]):
        m.add(quad((-7.5, a, b), (7.5, a, b), (7.5, c, d), (-7.5, c, d), 'Refractory', (0, 0.6, 1), 2.5))
    m.add(quad((-9.0, 9.0, 0.12), (9.0, 9.0, 0.12), (12.0, 70.0, 0.12), (-12.0, 70.0, 0.12), 'Firebrick', (0, 0, 1), 5.0))
    for x in (-10.0, 10.0):
        for y in (-8.5, 8.5):
            m.add(beam((x, y, 22.0), (x, y, 40.0), 0.7, 0.7, 'Steel', kind='I'))
    for z in (28.0, 34.0, 40.0):
        for a, b in (((-10.0, -8.5), (10.0, -8.5)), ((10.0, -8.5), (10.0, 8.5)), ((10.0, 8.5), (-10.0, 8.5)), ((-10.0, 8.5), (-10.0, -8.5))):
            m.add(beam((*a, z), (*b, z), 0.4, 0.6, 'Steel', kind='I'), beam((*a, z - 6.0 + 0.3), (*b, z - 0.3), 0.25, 0.25, 'Steel'))
        m.add(slab(-10.0, -3.5, -8.5, 8.5, z + 0.3, z + 0.36, 'Grating', 4.0), slab(3.5, 10.0, -8.5, 8.5, z + 0.3, z + 0.36, 'Grating', 4.0), handrail([(-10.2, -8.6, z + 0.36), (10.2, -8.6, z + 0.36), (10.2, 8.6, z + 0.36), (-10.2, 8.6, z + 0.36), (-10.2, -8.6, z + 0.36)], spacing=2.5))
    m.add(cylinder((-6.5, 0.0, 24.0), (-6.5, 0.0, 38.0), 1.9, 'White', 28, 0.1), cylinder((6.5, 0.0, 24.0), (6.5, 0.0, 38.0), 1.9, 'White', 28, 0.1))
    for y in (-1.6, 1.6):
        m.add(beam((-10.0, y, 27.5), (10.0, y, 27.5), 0.9, 1.6, 'Steel', kind='I'))
    m.add(box((0.0, 0.0, 26.9), (3.6, 4.2, 0.5), 'Steel', 0.05), box((0.0, 0.0, STAND_MOUNT + 0.65), (2.2, 2.2, 1.0), 'Yellow', 0.05))
    m.add(stairs((14.6, -8.0, 0.2), (14.6, 8.0, 11.0), 1.4, (1, 0, 0)), stairs((16.4, 8.0, 11.0), (16.4, -8.0, 22.0), 1.4, (1, 0, 0)), slab(13.5, 17.2, 8.0, 9.6, 10.9, 11.0, 'Grating', 2.0))
    m.add(lattice(1.0, 0.4, 40.0, 52.0, 5, leg=0.14, brace=0.07, legs=3), ellipsoid((0.0, 0.0, 52.4), (0.2, 0.2, 0.3), 'Beacon', 10, 6))
    return m


def test_cell():
    """What is seen close up where the engine hangs: feed lines, valves, water rings, instruments. Only there in the
    test stand's own mode (the same origin as the stand)."""
    m = Model()
    h, deck = STAND_OPENING, 22.0
    # Round the opening: an edge plate with stripes, a rail, the water ring with its nozzles.
    end = 10.0
    m.add(box((0.0, -h - 0.1, deck + 0.02), (2.0 * h + 0.4, 0.24, 0.05), 'Yellow', 0.004), box((0.0, -h + 0.06, 21.0), (2.0 * h, 0.12, 1.96), 'Steel', 0.01))
    m.add(handrail([(-h - 0.5, end - 0.3, deck), (-h - 0.5, -h - 0.5, deck), (h + 0.5, -h - 0.5, deck), (h + 0.5, end - 0.3, deck)], 'Yellow', spacing=1.45))
    for k in range(12):
        m.add(box((-h + 0.35 + 0.7 * k, -h - 0.1, deck + 0.022), (0.35, 0.241, 0.05), 'Dark', 0.0))
    for s in (-1.0, 1.0):
        m.add(box(((h + 0.1) * s, 0.5 * (end - h), deck + 0.02), (0.24, end + h, 0.05), 'Yellow', 0.004), box(((h - 0.06) * s, 0.5 * (end - h), 21.0), (0.12, end + h, 1.96), 'Steel', 0.01))
        for k in range(20):
            m.add(box(((h + 0.1) * s, -h + 0.35 + 0.7 * k, deck + 0.022), (0.241, 0.35, 0.05), 'Dark', 0.0))
        for k in range(8):
            m.add(box(((h - 0.2) * s, -h + 0.9 + 1.8 * k, 21.0), (0.18, 0.1, 1.7), 'Steel', 0.004))
    m.add(ring(h - 0.35, 0.13, 20.35, 'White', 44, 12, 0.5 * TAU, 0.5 * TAU), ring(h - 0.35, 0.08, 20.75, 'White', 44, 10, 0.5 * TAU, 0.5 * TAU))
    for k in range(19):
        a = TAU * (0.5 + 0.5 * k / 18)
        p, q = np.array(polar(h - 0.4, a, 20.33)), np.array(polar(h - 0.72, a, 20.1))
        m.add(cylinder(p, q, 0.035, 'Metal', 10, 0.0, 0.05))
    m.add(pipe_run([(h - 0.35, 0.0, 20.35), (h + 2.2, 0.0, 19.5), (h + 2.2, 0.0, 2.0)], 0.16, 'White', 3.0))
    # The thrust block's load cells and its plate.
    for k in range(3):
        a = TAU * (k + 0.25) / 3
        c = polar(0.8, a, 0.0)
        m.add(cylinder((c[0], c[1], STAND_MOUNT + 1.1), (c[0], c[1], STAND_MOUNT + 1.46), 0.17, 'Metal', 28, 0.015), cylinder((c[0], c[1], STAND_MOUNT + 1.2), (c[0], c[1], STAND_MOUNT + 1.36), 0.2, 'LabBlue', 28, 0.01))
        m.add(harness([(c[0], c[1] + 0.2, STAND_MOUNT + 1.28), (c[0] * 1.6, c[1] * 1.6 + 0.2, STAND_MOUNT + 1.2), (2.6, 0.4 + 0.1 * k, 26.4), (6.0, 2.6 + 0.1 * k, 26.4)], 0.012))
    m.add(bolt_ring((0.0, 0.0, STAND_MOUNT + 0.15), (0.0, 0.0, -1.0), 0.62, 16, 0.03))
    for x in (-1.0, 1.0):
        for y in (-1.6, 1.6):
            for k in range(5):
                m.add(box((x * (1.8 + 1.7 * k), y, 27.5), (0.05, 0.84, 1.42), 'Steel', 0.004))
    # Feed lines from the run tanks: oxidiser on the left under frosted lagging, fuel on the right.
    for s, slot, r in ((-1.0, 'Blanket', 0.24), (1.0, 'White', 0.19)):
        x = 6.5 * s
        m.add(pipe([(x, 0.0, 24.0), (x, 0.0, 23.1), (3.6 * s, 0.0, 23.1), (3.6 * s, 0.0, 25.9), (1.5 * s, 0.0, 25.9)], r, slot, 0.5, 20))
        m.add(flange((x, 0.0, 23.85), (0.0, 0.0, 1.0), 1.6 * r, 0.07, 'Metal', 14), flange((4.4 * s, 0.0, 23.1), (1.0, 0.0, 0.0), 1.6 * r, 0.07, 'Metal', 14), flange((3.6 * s, 0.0, 24.1), (0.0, 0.0, 1.0), 1.6 * r, 0.07, 'Metal', 14), flange((1.9 * s, 0.0, 25.9), (1.0, 0.0, 0.0), 1.6 * r, 0.07, 'Metal', 14))
        # The main valve with its actuator, a bellows, a flow meter.
        m.add(cylinder((5.45 * s - 0.28, 0.0, 23.1), (5.45 * s + 0.28, 0.0, 23.1), 1.45 * r, 'Metal', 28, 0.03), cylinder((5.45 * s, 0.0, 23.1), (5.45 * s, 0.0, 23.85), 0.09, 'Metal', 16, 0.01), cylinder((5.45 * s, -0.42, 23.95), (5.45 * s, 0.42, 23.95), 0.14, 'LabBlue' if s > 0.0 else 'Red', 24, 0.02))
        for k in range(9):
            m.add(ring(1.08 * r, 0.032, 24.5 + 0.07 * k, 'Metal', 32, 8).moved(None, (3.6 * s, 0.0, 0.0)))
        m.add(cylinder((3.0 * s, 0.0, 25.9), (2.5 * s, 0.0, 25.9), 1.3 * r, 'Metal', 24, 0.02), box((2.75 * s, 0.0, 25.9 + 1.6 * r), (0.22, 0.16, 0.16), 'White', 0.01))
        m.add(beam((4.9 * s, 0.0, 22.0), (4.9 * s, 0.0, 22.85), 0.12, 0.12, 'Steel'), box((4.9 * s, 0.0, 22.02), (0.34, 0.34, 0.04), 'Steel', 0.004))
        m.add(pipe([(x + 0.5, 0.9, 24.4), (x + 0.5, 0.9, 22.6), (x + 0.5, 7.6, 22.6)], 0.06, 'Metal', 0.2, 12), pipe([(x + 0.8, 0.9, 24.4), (x + 0.8, 0.9, 22.4), (x + 0.8, 7.6, 22.4)], 0.04, 'Metal', 0.2, 10))
        # Ladder up to the tank's platform.
        for a in (-0.22, 0.22):
            m.add(beam((x + a, 2.15, deck), (x + a, 2.15, 35.4), 0.05, 0.05, 'Yellow', caps=False))
        for k in range(44):
            m.add(cylinder((x - 0.22, 2.15, deck + 0.3 * (k + 1)), (x + 0.22, 2.15, deck + 0.3 * (k + 1)), 0.014, 'Yellow', 6))
        for z in (24.6, 37.4):
            m.add(ring(1.93, 0.05, z, 'Steel', 48, 8).moved(None, (x, 0.0, 0.0)))
    # Gas bottles, instrument boxes and cameras on posts; floodlights.
    for k in range(8):
        m.add(cylinder((-11.6 + 0.42 * k, 8.2, deck + 0.1), (-11.6 + 0.42 * k, 8.2, deck + 2.1), 0.17, ('White', 'LabBlue')[k % 2], 22, 0.06))
    m.add(box((-10.1, 8.45, deck + 1.2), (3.6, 0.05, 0.08), 'Steel', 0.005), box((-10.1, 8.45, deck + 0.5), (3.6, 0.05, 0.08), 'Steel', 0.005))
    for k in range(4):
        m.add(box((8.3 + 0.95 * k, 8.4, deck + 1.0), (0.85, 0.5, 1.9), 'White', 0.02), box((8.3 + 0.95 * k, 8.14, deck + 1.0), (0.75, 0.02, 1.75), 'White', 0.005), box((8.6 + 0.95 * k, 8.12, deck + 1.1), (0.03, 0.04, 0.2), 'Dark', 0.004))
    for x, y in ((5.6, -5.6), (-5.6, 5.6), (5.6, 5.6)):
        m.add(cylinder((x, y, deck), (x, y, deck + 1.5), 0.05, 'Steel', 14), box((x, y, deck + 0.01), (0.3, 0.3, 0.03), 'Steel', 0.004))
        d = np.array([-x, -y, 0.0]) / math.hypot(x, y)
        side = np.array([-d[1], d[0], 0.0])
        turn = np.column_stack([d, side, (0.0, 0.0, 1.0)])
        m.add(box((x, y, deck + 1.62), (0.42, 0.22, 0.24), 'White', 0.02, turn), cylinder(np.array([x, y, deck + 1.62]) + 0.2 * d, np.array([x, y, deck + 1.62]) + 0.3 * d, 0.075, 'Dark', 18, 0.01))
    for x, y in ((-9.6, -8.1), (9.6, -8.1), (-9.6, 8.1), (9.6, 8.1)):
        m.add(lamp_head((x, y, 33.0), (-x, -y, -11.0), 0.8, 0.5), lamp_head((x, y, 27.2), (-x, -y, -5.0), 0.8, 0.5))
    # Trays of cables along the girders.
    for y in (-2.2, 2.3):
        m.add(box((0.0, y, 26.55), (19.0, 0.4, 0.03), 'Grating', 0.0))
        for k in range(5):
            m.add(cylinder((-9.5, y - 0.14 + 0.07 * k, 26.6), (9.5, y - 0.14 + 0.07 * k, 26.6), 0.026, ('Rubber', 'Dark', 'Red', 'Rubber', 'LabBlue')[k], 8))
    return m


def test_adapter():
    """A metre of the frame between the thrust block and a shorter engine; the game stretches it."""
    m = Model()
    for a in (-0.34, 0.34):
        for b in (-0.34, 0.34):
            m.add(beam((a, b, 0.0), (a, b, 1.0), 0.12, 0.12, 'Yellow', caps=False))
    for s in (-0.34, 0.34):
        m.add(beam((-0.34, s, 0.06), (0.34, s, 0.94), 0.07, 0.07, 'Yellow', caps=False), beam((s, 0.34, 0.06), (s, -0.34, 0.94), 0.07, 0.07, 'Yellow', caps=False))
    m.add(box((0.0, 0.0, 0.02), (0.9, 0.9, 0.04), 'Metal', 0.004), box((0.0, 0.0, 0.98), (1.0, 1.0, 0.04), 'Metal', 0.004))
    return m


SHELL = (3.75, 14.6, 26.2)     # the altitude cell: its radius, its lower end and its top


def test_shell():
    """An eighth of the altitude cell, round the engine (the game hides the ones towards the camera)."""
    m = Model()
    r, low, high = SHELL
    arc, start = TAU / 8.0, -TAU / 16.0
    wall = [(r - 0.35, low), (r - 0.35, 16.6), (r, 17.6), (r, 25.0), (r - 0.5, 25.8), (2.3, high)]
    m.add(lathe(wall, 'Steel', 16, start, arc).looking((1, 0, 0)), lathe([(a - 0.06, z) for a, z in wall], 'Metal', 16, start, arc).looking((-1, 0, 0)))
    for z in (17.8, 19.4, 22.6, 24.6):
        m.add(rim_arc(r + 0.01, r + 0.16, z, z + 0.06, start, arc))
    for s in (-1.0, 1.0):
        a = s * (0.5 * arc - 0.012)
        for z0, z1 in ((17.7, 24.9),):
            p, q = np.array(polar(r + 0.07, a, z0)), np.array(polar(r + 0.07, a, z1))
            m.add(beam(p, q, 0.05, 0.16, 'White', up=polar(1.0, a, 0.0)))
            for k in range(18):
                c = np.array(polar(r + 0.09, a, z0 + 0.2 + 0.4 * k))
                d = np.array([-math.sin(a), math.cos(a), 0.0]) * -s
                m.add(hex_bolt(c + 0.02 * d, d, 0.025, 0.025))
    # A round window, and the cooling water's pipes on the diffuser.
    c = np.array([r, 0.0, 23.6])
    m.add(cylinder(c - (0.1, 0.0, 0.0), c + (0.1, 0.0, 0.0), 0.42, 'White', 40, 0.02), cylinder(c + (0.1, 0.0, 0.0), c + (0.108, 0.0, 0.0), 0.3, 'Glass', 36), bolt_ring(c + (0.1, 0.0, 0.0), (1.0, 0.0, 0.0), 0.36, 14, 0.02))
    for z in (14.8, 15.4, 16.0, 16.6):
        m.add(ring(r - 0.28, 0.07, z, 'White', 16, 8, start, arc))
    return m


def rim_arc(inner, outer, z0, z1, start, arc, slot='White'):
    return lathe([(inner, z0), (outer, z0), (outer, z1), (inner, z1)], slot, 16, start, arc).looking((1, 0, 0))


# --- The high bay (the hangar's room) ---------------------------------------------------

BAY = 30.0        # half its width, both ways
BAY_HIGH = 120.0
BAY_DOOR = (13.0, 104.0)   # half the door's width and its height


def _bay_steel(openings):
    """A wall's steel: columns, girders and girts, seen from -y. openings(z): half the width left free at that height."""
    out = []

    def rail(z, width, height, y):
        free = openings(z)
        for a, b in (((-BAY, -free), (free, BAY)) if free > 0.0 else ((-BAY, BAY),)):
            if b - a > 0.5:
                out.append(beam((a, y, z), (b, y, z), width, height, 'Steel', kind='I' if height > 0.5 else 'C', caps=False))

    for x in np.arange(-BAY, BAY + 0.1, 10.0):
        low = 0.0
        while low < BAY_HIGH and openings(low + 0.1) > max(abs(x) - 0.4, 0.0):
            low += 2.0
        out.append(beam((x, 0.0, low), (x, 0.0, BAY_HIGH), 0.8, 0.9, 'Steel', up=(0, 1, 0), kind='I', caps=False))
    for j in range(1, 10):
        rail(12.0 * j, 0.5, 1.0, 0.1)
    for j in range(1, 40):
        if j % 4:
            rail(3.0 * j, 0.22, 0.3, 0.62)
    # Crossed braces in the outer bays.
    for s in (-1.0, 1.0):
        for j in range(10):
            z0, z1 = 12.0 * j + 0.6, 12.0 * j + 11.4
            if max(openings(z0), openings(z1)) < 19.0:
                out.append(beam((s * 20.0, 0.3, z0), (s * 30.0, 0.3, z1), 0.3, 0.3, 'Steel', caps=False))
                out.append(beam((s * 30.0, 0.3, z0), (s * 20.0, 0.3, z1), 0.3, 0.3, 'Steel', caps=False))
    return out


def _catwalk(z, x0=-BAY, x1=BAY, deep=2.0):
    """A gallery along the wall with lamps under its edge."""
    out = [slab(x0, x1, -deep, -0.3, z - 0.06, z, 'Grating', 6.0), beam((x0, -deep, z - 0.15), (x1, -deep, z - 0.15), 0.12, 0.3, 'Steel', kind='C', caps=False)]
    out += handrail([(x0, -deep, z), (x1, -deep, z)], 'Yellow', spacing=3.0)
    for x in np.arange(x0 + 5.0, x1 - 2.0, 10.0):
        out.append(beam((x, -deep, z - 0.2), (x, 0.0, z - 1.9), 0.12, 0.12, 'Steel', caps=False))
        out.append(box((x + 2.5, -deep + 0.15, z - 0.42), (2.4, 0.34, 0.12), 'Dark', 0.01))
        out.append(box((x + 2.5, -deep + 0.15, z - 0.485), (2.3, 0.28, 0.01), 'Lamp', 0.0))
    return out


def bay_wall():
    """A side of the high bay, seen from -y: cladding behind steel, galleries, pipes, and the work
    platforms drawn back against it."""
    m = Model()
    m.add(quad((-BAY, 0.8, 5.0), (BAY, 0.8, 5.0), (BAY, 0.8, BAY_HIGH), (-BAY, 0.8, BAY_HIGH), 'Corrugated', (0, -1, 0), 4.0))
    m.add(quad((-BAY, 0.5, 0.0), (BAY, 0.5, 0.0), (BAY, 0.5, 5.0), (-BAY, 0.5, 5.0), 'Concrete', (0, -1, 0), 3.0), box((0.0, 0.5, 5.0), (2.0 * BAY, 0.5, 0.3), 'Concrete', 0.02))
    m.add(_bay_steel(lambda z: 0.0))
    for z in (12.0, 36.0, 60.0, 84.0, 108.0):
        m.add(_catwalk(z))
    for x, r, slot in ((-26.5, 0.35, 'White'), (-25.4, 0.22, 'Red'), (-24.6, 0.22, 'White'), (24.2, 0.6, 'Metal'), (26.0, 0.3, 'White')):
        m.add(pipe_run([(x, -0.75 - r, 0.0), (x, -0.75 - r, BAY_HIGH)], r, slot, 8.0))
    # Work platforms, folded back: decks in two halves with a notch for the rocket between them.
    for z in (24.0, 48.0, 72.0, 96.0):
        for s in (-1.0, 1.0):
            m.add(slab(min(s * 5.0, s * 15.0), max(s * 5.0, s * 15.0), -6.2, -0.5, z - 0.5, z, 'DeckPlate', 3.0))
            m.add(beam((s * 5.0, -6.2, z - 0.25), (s * 15.0, -6.2, z - 0.25), 0.2, 0.7, 'Yellow', kind='C', caps=False), handrail([(s * 5.0, -6.2, z), (s * 15.0, -6.2, z), (s * 15.0, -0.6, z)], 'Yellow', spacing=2.5))
            for x in (6.0, 14.0):
                m.add(beam((s * x, -6.0, z - 0.6), (s * x, -0.2, z - 5.5), 0.28, 0.28, 'Steel', kind='I', caps=False))
        m.add(slab(-5.0, 5.0, -3.2, -0.5, z - 0.5, z, 'DeckPlate', 3.0), beam((-5.0, -3.2, z - 0.25), (5.0, -3.2, z - 0.25), 0.2, 0.7, 'Yellow', kind='C', caps=False), handrail([(-5.0, -3.2, z), (5.0, -3.2, z)], 'Yellow', spacing=2.5))
    # At the floor: cabinets, gas bottles, machines.
    random = np.random.default_rng(11)
    for x in np.arange(-22.0, 22.1, 4.0):
        kind = random.integers(0, 3)
        if kind == 0:
            for k in range(4):
                m.add(box((x + 0.85 * k - 1.3, -0.9, 1.05), (0.8, 0.7, 2.1), 'White' if random.random() < 0.6 else 'DoorPanel', 0.02))
        elif kind == 1:
            for k in range(6):
                m.add(cylinder((x + 0.32 * k - 0.8, -0.8, 0.05), (x + 0.32 * k - 0.8, -0.8, 1.6), 0.12, 'Red' if k % 2 else 'White', 12, 0.05))
        else:
            m.add(box((x, -1.2, 0.9), (2.6, 1.3, 1.7), 'Yellow', 0.04), box((x, -1.2, 1.9), (1.2, 0.8, 0.5), 'Dark', 0.03))
    return m


def bay_door_wall():
    """The wall with the tall door, open to the daylight below its raised leaves."""
    m = Model()
    half, high = BAY_DOOR
    wing, wing_high, open_to = 22.0, 24.0, 60.0

    def free(z):
        return wing if z < wing_high else half if z < high else 0.0

    for s in (-1.0, 1.0):
        m.add(quad((s * half, 0.8, wing_high), (s * BAY, 0.8, wing_high), (s * BAY, 0.8, BAY_HIGH), (s * half, 0.8, BAY_HIGH), 'Corrugated', (0, -1, 0), 4.0))
        m.add(quad((s * wing, 0.8, 0.0), (s * BAY, 0.8, 0.0), (s * BAY, 0.8, wing_high), (s * wing, 0.8, wing_high), 'Corrugated', (0, -1, 0), 4.0))
        # The door's frame.
        m.add(box((s * (half + 0.5), 0.3, 0.5 * (wing_high + 1.0 + high)), (1.0, 2.0, high - wing_high - 1.0), 'White', 0.04), box((s * (wing + 0.5), 0.3, 0.5 * wing_high), (1.0, 2.0, wing_high), 'White', 0.04))
        m.add(box((s * 0.5 * (half + wing + 1.0), 0.3, wing_high + 0.5), (wing - half + 1.0, 2.0, 1.0), 'White', 0.04))
        for z in (36.0, 60.0, 84.0):
            m.add(_catwalk(z, min(s * BAY, s * (half + 1.2)), max(s * BAY, s * (half + 1.2))))
        m.add(pipe_run([(s * 27.0, -1.1, 0.0), (s * 27.0, -1.1, BAY_HIGH)], 0.3, 'White', 8.0))
    m.add(quad((-half, 0.8, high), (half, 0.8, high), (half, 0.8, BAY_HIGH), (-half, 0.8, BAY_HIGH), 'Corrugated', (0, -1, 0), 4.0), box((0.0, 0.3, high + 0.5), (2.0 * half + 2.0, 2.0, 1.0), 'White', 0.04))
    m.add(_bay_steel(free), _catwalk(108.0))
    # The leaves, hoisted up one behind the other.
    z = open_to
    j = 0
    while z < high:
        top = min(z + 13.0, high)
        y = 0.5 + 0.35 * (j % 2)
        m.add(quad((-half, y, z), (half, y, z), (half, y, top), (-half, y, top), 'DoorPanel', (0, -1, 0), 3.0))
        for x in np.arange(-half + 2.0, half, 3.1):
            m.add(beam((x, y - 0.12, z), (x, y - 0.12, top), 0.2, 0.24, 'DoorPanel', up=(0, 1, 0), caps=False))
        m.add(beam((-half, y - 0.15, z + 0.2), (half, y - 0.15, z + 0.2), 0.3, 0.4, 'Yellow' if j == 0 else 'DoorPanel', caps=False))
        z += 13.0
        j += 1
    return m


def bay_floor():
    """Painted concrete with the places marked, rails for the launch table and covered trenches."""
    m = Model()
    m.add(sheet(lambda s, t: (s, t, 0.0), (-BAY, BAY), (-BAY, BAY), 'BayFloor', 3.55).looking((0, 0, 1)))
    for r0, r1 in ((9.0, 9.18), (12.0, 12.12)):
        m.add(lathe([(r0, 0.012), (r1, 0.012)], 'Yellow', 96).looking((0, 0, 1)))
    for k in range(48):
        a = TAU * k / 48
        m.add(box((10.5 * math.cos(a), 10.5 * math.sin(a), 0.008), (2.4, 0.5, 0.008), 'Yellow', 0.0, rot_z(a + 0.6)))
    for x in (-6.0, 6.0):
        m.add(box((x, 0.0, 0.01), (0.5, 2.0 * BAY, 0.012), 'Metal', 0.0), box((x - 0.42, 0.0, 0.008), (0.16, 2.0 * BAY, 0.01), 'Dark', 0.0))
    for y in (-22.0, 22.0):
        m.add(box((0.0, y, 0.01), (2.0 * BAY, 1.2, 0.014), 'DeckPlate', 0.0))
    for s in (-1.0, 1.0):
        m.add(box((s * 24.0, 0.0, 0.008), (0.14, 2.0 * BAY, 0.008), 'White', 0.0))
    for k in range(4):
        a = TAU * (k + 0.5) / 4
        m.add(box((7.2 * math.cos(a), 7.2 * math.sin(a), 0.02), (1.4, 1.4, 0.04), 'Metal', 0.01, rot_z(a)))
    return m


RUNWAY = 100.0, 22.5  # m: one section's length, half the paving's width (Planets/Runway.h)


def stroke(points, width, slot='White', z=0.006):
    """A painted line of that width along points (x, y), its corners mitred."""
    p = [np.asarray(q, dtype=float) for q in points]
    closed = len(p) > 2 and np.allclose(p[0], p[-1])
    n = len(p)
    sides = []
    for i in range(n):
        before = p[i] - p[i - 1] if i else (p[0] - p[-2] if closed else p[1] - p[0])
        after = p[i + 1] - p[i] if i < n - 1 else (p[1] - p[0] if closed else p[-1] - p[-2])
        a, b = before / np.linalg.norm(before), after / np.linalg.norm(after)
        across = np.array((-a[1] - b[1], a[0] + b[0]))
        across /= np.linalg.norm(across)
        across *= 0.5 * width / max(float(np.dot(across, (-b[1], b[0]))), 0.4)
        sides.append((p[i] + across, p[i] - across))
    m = []
    for (a, b), (c, d) in zip(sides[:-1], sides[1:]):
        m.append(quad((*b, z), (*d, z), (*c, z), (*a, z), slot, (0, 0, 1), 200.0))
    return m


DIGITS = {  # 6 wide and 18 tall, the middle of the strokes: right, up
    '0': [[(0.75, 3.5), (0.75, 14.5), (2.0, 17.25), (4.0, 17.25), (5.25, 14.5), (5.25, 3.5), (4.0, 0.75), (2.0, 0.75), (0.75, 3.5)]],
    '9': [[(4.5, 8.3), (4.0, 7.75), (2.0, 7.75), (0.75, 9.8), (0.75, 15.0), (2.0, 17.25), (4.0, 17.25), (5.25, 15.0), (5.25, 3.5), (4.0, 0.75), (2.0, 0.75), (0.75, 3.2)]],
    '2': [[(0.75, 14.0), (0.75, 15.2), (2.0, 17.25), (4.0, 17.25), (5.25, 15.0), (5.25, 12.0), (0.95, 3.2), (0.95, 0.75), (6.0, 0.75)]],
    '7': [[(0.0, 17.25), (5.1, 17.25), (5.1, 15.2), (2.2, 0.0)]],
}


def runway(marks='', digits=''):
    """100 m of runway: x along it, the way one lands on this end; z = 0 is the paving's top."""
    m = Model()
    length, half = RUNWAY
    x0, x1 = -0.5 * length, 0.5 * length
    m.add(sheet(lambda s, t: (s, t, 0.0), (x0, x1), (-half, half), 'Asphalt', 12.5).looking((0, 0, 1)))
    for s in (-1.0, 1.0):
        m.add(quad((x0, s * half, 0.0), (x1, s * half, 0.0), (x1, s * (half + 3.5), -0.45), (x0, s * (half + 3.5), -0.45), 'Gravel', (0, 0, 1), 12.5))
        m.add(*stroke([(x0, s * (half - 1.2)), (x1, s * (half - 1.2))], 0.9))
        for x in (-25.0, 25.0):
            at = (x, s * (half + 0.8))
            m.add(cylinder((*at, -0.12), (*at, 0.26), 0.05, 'Yellow', 6), cylinder((*at, 0.26), (*at, 0.31), 0.13, 'Dark', 8), ellipsoid((*at, 0.36), (0.11, 0.11, 0.1), 'Lamp', 8, 4))
    dashes = ((-40.0, -10.0), (10.0, 40.0))
    if digits:
        dashes = ((18.0, 42.0),)
        m.add(quad((x0, -half, 0.0), (x0, half, 0.0), (x0 - 4.0, half, -0.45), (x0 - 4.0, -half, -0.45), 'Gravel', (0, 0, 1), 12.5))
        for k in range(6):
            for s in (-1.0, 1.0):
                m.add(*stroke([(-44.0, s * (2.4 + 3.2 * k)), (-14.0, s * (2.4 + 3.2 * k))], 1.75))
        for k, digit in enumerate(digits):
            left = -7.5 + 9.0 * k
            for line in DIGITS[digit]:
                m.add(*stroke([(-8.0 + v, -(left + u)) for u, v in line], 1.5))
        for k in range(16):
            y = -20.0 + 40.0 * k / 15
            m.add(cylinder((x0 - 1.2, y, -0.15), (x0 - 1.2, y, 0.06), 0.1, 'Dark', 10), ellipsoid((x0 - 1.2, y, 0.08), (0.09, 0.09, 0.07), 'Lamp', 8, 4))
    for a, b in dashes:
        m.add(*stroke([(a, 0.0), (b, 0.0)], 0.9))
    if marks == 'touch':
        for s in (-1.0, 1.0):
            for k in range(3):
                m.add(*stroke([(-11.25, s * (9.9 + 3.3 * k)), (11.25, s * (9.9 + 3.3 * k))], 1.8))
    if marks == 'aim':
        for s in (-1.0, 1.0):
            m.add(*stroke([(-22.5, s * 13.5), (22.5, s * 13.5)], 8.0))
    if marks or digits:  # tyre marks, where planes touch down
        rng = np.random.default_rng(len(marks) + 10 * len(digits))
        for k in range(26 if marks else 7):
            x, y = rng.uniform(-48.0, 20.0), rng.normal(0.0, 3.0) + rng.choice((-1.0, 1.0)) * 1.2
            m.add(*stroke([(x, y), (x + rng.uniform(8.0, 28.0), y + rng.normal(0.0, 0.12))], rng.uniform(0.14, 0.3), 'Rubber', 0.009 + 0.0004 * k))
    return m


def bay_ground():
    """What is seen through the bay's door: grass to the horizon, the paving outside, and the crawlerway
    on its way to the pad (site -y). Small faces near the middle: one huge one would show through the
    floor, its depth being that imprecise."""
    m = Model()
    radii = [BAY - 1.0] + list(np.geomspace(45.0, 20000.0, 26))
    n = 72
    v = [(r * math.cos(TAU * i / n), r * math.sin(TAU * i / n), -0.4 - r * r / 1.2742e7) for r in radii for i in range(n)]
    f = [(j * n + i, j * n + (i + 1) % n, (j + 1) * n + (i + 1) % n, (j + 1) * n + i) for j in range(len(radii) - 1) for i in range(n)]
    m.add(Piece(v, f, [[(v[k][0], v[k][1]) for k in q] for q in f], 'Grass').looking((0, 0, 1)))
    drop = lambda s, t, z: (s, t, z - (s * s + t * t) / 1.2742e7)
    m.add(sheet(lambda s, t: drop(s, t, -0.05), (-80.0, 80.0), (-150.0, -BAY), 'Hardstand', 10.0).looking((0, 0, 1)))
    for x0, x1 in ((-80.0, -BAY), (BAY, 80.0)):
        m.add(sheet(lambda s, t: drop(s, t, -0.05), (x0, x1), (-BAY, 110.0), 'Asphalt', 10.0).looking((0, 0, 1)))
    for x0, x1 in ((-20.0, -7.5), (7.5, 20.0)):
        m.add(sheet(lambda s, t: drop(s, t, -0.12), (x0, x1), (-2560.0, -150.0), 'Gravel', 12.0).looking((0, 0, 1)))
    m.add(sheet(lambda s, t: drop(s, t, -0.3), (-7.5, 7.5), (-2560.0, -150.0), 'Grass', 12.0).looking((0, 0, 1)))
    m.add(sheet(lambda s, t: drop(s, t, -0.1), (32.0, 39.0), (-2560.0, -150.0), 'Asphalt', 7.0).looking((0, 0, 1)))
    return m


def bay_roof():
    """Trusses, lamps, and the bridge crane."""
    m = Model()
    z = BAY_HIGH
    m.add(quad((-BAY, -BAY, z), (BAY, -BAY, z), (BAY, BAY, z), (-BAY, BAY, z), 'Corrugated', (0, 0, -1), 5.0))
    for y in np.arange(-25.0, 25.1, 10.0):
        m.add(beam((-BAY, y, z - 0.5), (BAY, y, z - 0.5), 0.4, 0.5, 'Steel', kind='I', caps=False), beam((-BAY, y, z - 4.5), (BAY, y, z - 4.5), 0.4, 0.5, 'Steel', kind='I', caps=False))
        for k in range(12):
            a, b = -BAY + 5.0 * k, -BAY + 5.0 * (k + 1)
            m.add(beam((a, y, z - 4.5 if k % 2 else z - 0.5), (b, y, z - 0.5 if k % 2 else z - 4.5), 0.25, 0.25, 'Steel', caps=False))
        for x in np.arange(-24.0, 24.1, 12.0):
            m.add(cylinder((x, y, z - 5.1), (x, y, z - 4.6), 0.55, 'Dark', 18, 0.04, 0.3), cylinder((x, y, z - 5.13), (x, y, z - 5.1), 0.5, 'Lamp', 18))
    for x in (-20.0, 0.0, 20.0):
        m.add(beam((x, -BAY, z - 2.5), (x, BAY, z - 2.5), 0.3, 0.5, 'Steel', kind='I', caps=False))
    # The crane: two girders on rails, a trolley and its hook, drawn to one side.
    for s in (-1.0, 1.0):
        m.add(beam((s * 28.6, -BAY, z - 9.6), (s * 28.6, BAY, z - 9.6), 0.5, 1.0, 'Steel', kind='I', caps=False))
        m.add(beam((-28.6, 17.0 + s * 1.7, z - 8.2), (28.6, 17.0 + s * 1.7, z - 8.2), 0.9, 1.9, 'Yellow'))
        m.add(box((s * 28.2, 17.0, z - 8.8), (1.4, 6.0, 0.8), 'Yellow', 0.05))
    m.add(handrail([(-28.0, 19.4, z - 7.2), (28.0, 19.4, z - 7.2)], 'Yellow', spacing=3.0), box((-9.0, 17.0, z - 6.6), (4.2, 4.6, 1.3), 'Yellow', 0.06), box((-9.0, 17.0, z - 5.6), (2.2, 3.0, 1.0), 'Dark', 0.05))
    for a, b in ((-0.5, -0.4), (-0.5, 0.4), (0.5, -0.4), (0.5, 0.4)):
        m.add(cylinder((-9.0 + a, 17.0 + b, z - 22.0), (-9.0 + a, 17.0 + b, z - 7.2), 0.03, 'Dark', 6))
    m.add(box((-9.0, 17.0, z - 22.6), (1.6, 1.1, 1.4), 'Yellow', 0.08), ring(0.55, 0.12, 0.0, 'Metal', 24, 8).moved(np.array([[1.0, 0, 0], [0, 0, -1.0], [0, 1.0, 0]]), (-9.0, 17.0, z - 24.0)))
    return m


# --- The Engine Lab's hall ---------------------------------------------------------------

LAB_X, LAB_Y, LAB_HIGH = 18.0, 13.0, 15.0   # half its length and width, and its height
LAB_RAIL = 12.0        # the crane's rails
LAB_PLINTH = (3.2, 0.3)


def _lab_wall(half, openings=()):
    """A wall of white insulated panels between columns, seen from -y. openings: (x0, x1, z0, z1) left free."""
    m = Model()
    m.add(quad((-half, 0.12, 0.0), (half, 0.12, 0.0), (half, 0.12, LAB_HIGH), (-half, 0.12, LAB_HIGH), 'Dark', (0, -1, 0), 2.0))
    count = int(round(2.0 * half / 3.0))
    width = 2.0 * half / count
    rows = [(0.25, 1.25), (1.25, 4.0), (4.0, 6.75), (6.75, 9.5), (9.5, 12.25), (12.25, LAB_HIGH)]
    for i in range(count):
        x0, x1 = -half + width * i, -half + width * (i + 1)
        for j, (z0, z1) in enumerate(rows):
            if any(x0 < b - 0.1 and x1 > a + 0.1 and z0 < d - 0.1 and z1 > c + 0.1 for a, b, c, d in openings):
                continue
            m.add(box((0.5 * (x0 + x1), 0.05, 0.5 * (z0 + z1)), (width - 0.016, 0.1, z1 - z0 - 0.016), 'LabBlue' if j == 0 else 'LabPanel', 0.008, None, 1))
    m.add(box((0.0, 0.03, 0.12), (2.0 * half, 0.1, 0.24), 'Dark', 0.01))
    for x in np.arange(-half, half + 0.1, 6.0):
        if any(a < x < b and c < 1.0 for a, b, c, d in openings):
            continue
        m.add(beam((x, -0.22, 0.0), (x, -0.22, LAB_HIGH), 0.34, 0.42, 'Steel', up=(0, 1, 0), kind='I', caps=False), box((x, -0.22, 0.02), (0.6, 0.6, 0.04), 'Steel', 0.005))
        m.add(box((x, -0.22, 1.05), (0.36, 0.46, 0.7), 'Yellow', 0.01))
    return m


def _bench(x, y=-0.75, wide=2.4, seed=0):
    """A workbench against the wall, with a board of tools over it and things on it."""
    random = np.random.default_rng(seed)
    out = [box((x, y, 0.9), (wide, 0.8, 0.05), 'LabPanel', 0.01), box((x, y, 0.86), (wide - 0.06, 0.74, 0.05), 'Steel', 0.005)]
    for s in (-1.0, 1.0):
        for d in (-0.34, 0.34):
            out.append(beam((x + s * (0.5 * wide - 0.06), y + d, 0.0), (x + s * (0.5 * wide - 0.06), y + d, 0.86), 0.06, 0.06, 'Steel', caps=False))
    out.append(box((x, y + 0.02, 0.25), (wide - 0.14, 0.66, 0.03), 'Steel', 0.005))
    out.append(box((x - 0.28 * wide, y - 0.04, 0.63), (0.5, 0.68, 0.42), 'Red', 0.01))
    for k in range(3):
        out.append(box((x - 0.28 * wide, y - 0.39, 0.5 + 0.14 * k), (0.44, 0.015, 0.012), 'Metal', 0.0))
    out.append(box((x, y + 0.42, 1.62), (wide, 0.04, 0.9), 'LabBlue', 0.01))
    for k in range(int(wide / 0.17)):
        at = x - 0.5 * wide + 0.12 + 0.17 * k
        long = random.uniform(0.12, 0.34)
        top = 1.95 - random.uniform(0.0, 0.06)
        out.append(box((at, y + 0.385, top - 0.5 * long), (0.025, 0.02, long), 'Metal', 0.004, None, 1))
        out.append(box((at, y + 0.38, top - long - 0.03), (random.uniform(0.04, 0.08), 0.025, 0.06), 'Metal' if random.random() < 0.6 else 'Red', 0.006, None, 1))
    out.append(box((x, y + 0.2, 2.2), (wide, 0.16, 0.05), 'White', 0.01))
    out.append(box((x, y + 0.2, 2.172), (wide - 0.08, 0.1, 0.006), 'Lamp', 0.0))
    kind = seed % 4
    if kind == 0:     # a turbopump, opened
        out += [turned([(0.0, 0.0), (0.16, 0.0), (0.19, 0.04), (0.19, 0.12), (0.12, 0.16), (0.09, 0.3), (0.13, 0.33), (0.13, 0.42), (0.05, 0.46), (0.0, 0.46)], (x + 0.2, y, 1.14), (1.0, 0.1, 0.0), 'Metal', 32)]
        out.append(ring(0.2, 0.045, 0.0, 'Metal', 32, 10).moved(np.array([[0.0, 0, 1.0], [0, 1.0, 0], [-1.0, 0, 0]]), (x + 0.28, y, 1.14)))
        out += [box((x + 0.42, y, 0.955), (0.5, 0.3, 0.06), 'Dark', 0.01), box((x + 0.28, y, 1.0), (0.08, 0.24, 0.1), 'Steel', 0.01), box((x + 0.58, y, 1.0), (0.08, 0.2, 0.1), 'Steel', 0.01)]
    elif kind == 1:   # screens
        for s in (-0.32, 0.32):
            out += [box((x + s, y + 0.12, 1.28), (0.6, 0.03, 0.36), 'Dark', 0.008), box((x + s, y + 0.102, 1.28), (0.57, 0.004, 0.33), 'Screen', 0.0), box((x + s, y + 0.14, 1.02), (0.05, 0.03, 0.2), 'Dark', 0.004), box((x + s, y + 0.12, 0.935), (0.24, 0.18, 0.015), 'Dark', 0.004)]
        out.append(box((x, y - 0.18, 0.935), (0.46, 0.15, 0.02), 'Dark', 0.004))
    elif kind == 2:   # an injector's face and a valve
        out += [turned([(0.0, 0.0), (0.2, 0.0), (0.22, 0.02), (0.22, 0.06), (0.17, 0.08), (0.17, 0.13), (0.0, 0.15)], (x + 0.15, y, 0.925), (0.0, 0.0, 1.0), 'Copper', 40)]
        out += [cylinder((x + 0.62, y, 0.925), (x + 0.62, y, 1.15), 0.07, 'Metal', 20, 0.01), cylinder((x + 0.5, y, 1.02), (x + 0.74, y, 1.02), 0.045, 'Metal', 16, 0.006), box((x + 0.62, y, 1.2), (0.12, 0.12, 0.12), 'LabBlue', 0.01)]
    else:             # boxes
        for k in range(4):
            out.append(box((x - 0.1 + 0.3 * k, y + 0.1, 1.01), (0.26, 0.36, 0.16), 'LabBlue' if k % 2 else 'Yellow', 0.012))
    return out


def _chest(x, y=-0.55):
    """A tall tool chest on wheels."""
    out = [box((x, y, 0.72), (1.0, 0.6, 1.2), 'Red', 0.02), box((x, y, 1.34), (1.04, 0.64, 0.04), 'Dark', 0.01)]
    for k in range(6):
        out += [box((x, y - 0.303, 0.24 + 0.19 * k), (0.94, 0.012, 0.17), 'Red', 0.006, None, 1), box((x, y - 0.315, 0.29 + 0.19 * k), (0.84, 0.02, 0.018), 'Metal', 0.003, None, 1)]
    for a in (-0.4, 0.4):
        for b in (-0.22, 0.22):
            out.append(cylinder((x + a - 0.025, y + b, 0.06), (x + a + 0.025, y + b, 0.06), 0.06, 'Rubber', 14, 0.01))
    return out


def _rack(x, y=-0.62, seed=1):
    """Shelves of parts: pipes, domes, boxes."""
    random = np.random.default_rng(seed)
    out = []
    for a in (-1.35, 1.35):
        for b in (-0.4, 0.4):
            out.append(beam((x + a, y + b, 0.0), (x + a, y + b, 3.6), 0.07, 0.07, 'LabBlue'))
    for z in (0.25, 1.15, 2.05, 2.95):
        out += [box((x, y, z), (2.7, 0.84, 0.04), 'Steel', 0.004), beam((x - 1.35, y - 0.41, z - 0.05), (x + 1.35, y - 0.41, z - 0.05), 0.03, 0.1, 'Yellow', caps=False)]
        at = x - 1.2
        while at < x + 1.0:
            kind = random.integers(0, 4)
            if kind == 0:
                w = random.uniform(0.3, 0.6)
                h = random.uniform(0.2, 0.5)
                out.append(box((at + 0.5 * w, y, z + 0.025 + 0.5 * h), (w, 0.6, h), 'LabBlue' if random.random() < 0.4 else 'White', 0.015))
                at += w + 0.06
            elif kind == 1:
                r = random.uniform(0.12, 0.22)
                out.append(turned([(0.0, 0.0), (r, 0.0), (r, 0.03), (0.92 * r, 0.05), (0.8 * r, 0.4 * r + 0.05), (0.4 * r, 0.75 * r + 0.05), (0.0, 0.85 * r + 0.05)], (at + r, y, z + 0.02), (0.0, 0.0, 1.0), 'Metal', 28))
                at += 2.0 * r + 0.06
            elif kind == 2:
                r = random.uniform(0.03, 0.06)
                for k in range(4):
                    out.append(cylinder((at + r + (2.0 * r + 0.015) * k, y - 0.38, z + 0.02 + r), (at + r + (2.0 * r + 0.015) * k, y + 0.38, z + 0.02 + r), r, 'Metal', 14))
                at += 8.0 * r + 0.12
            else:
                r = random.uniform(0.1, 0.17)
                out.append(ring(r, 0.035, z + 0.06, 'Metal', 28, 8).moved(None, (at + r + 0.035, y - 0.05, 0.0)))
                at += 2.0 * r + 0.14
    return out


def _bottles(x, y=-0.5, count=5):
    out = []
    for k in range(count):
        out += [cylinder((x + 0.28 * k, y, 0.02), (x + 0.28 * k, y, 1.45), 0.115, ('White', 'LabBlue', 'Red')[k % 3], 20, 0.04), cylinder((x + 0.28 * k, y, 1.45), (x + 0.28 * k, y, 1.62), 0.04, 'Metal', 12, 0.01)]
    out.append(box((x + 0.14 * (count - 1), y - 0.14, 1.0), (0.28 * count, 0.02, 0.05), 'Steel', 0.004))
    return out


def _cabinets(x, count, y=-0.5):
    out = []
    for k in range(count):
        out += [box((x + 0.82 * k, y, 1.06), (0.8, 0.6, 2.1), 'White', 0.015), box((x + 0.82 * k, y - 0.303, 1.06), (0.72, 0.01, 1.98), 'White', 0.004), box((x + 0.82 * k + 0.29, y - 0.315, 1.1), (0.025, 0.03, 0.2), 'Dark', 0.004)]
        if k % 2 == 0:
            out.append(box((x + 0.82 * k, y - 0.31, 1.62), (0.4, 0.008, 0.26), 'Screen', 0.0))
        for j in range(3):
            out.append(box((x + 0.82 * k - 0.2 + 0.12 * j, y - 0.312, 1.4), (0.03, 0.02, 0.03), ('Beacon', 'Yellow', 'White')[j], 0.0))
    return out


def lab_back_wall():
    """The long wall behind the engine: a glazed control room on a gallery, benches and racks under it."""
    m = _lab_wall(LAB_X, ((-6.0, 6.0, 5.0, 8.3),))
    # The control room: a window over the hall.
    m.add(box((0.0, -0.75, 4.35), (13.0, 1.9, 0.24), 'White', 0.02), box((0.0, -0.75, 8.3), (13.0, 1.9, 0.24), 'White', 0.02))
    m.add(box((0.0, 0.05, 8.95), (11.98, 0.1, 1.08), 'LabPanel', 0.008), box((0.0, 0.05, 4.2), (11.98, 0.1, 0.4), 'LabPanel', 0.008))
    for x in (-6.4, 6.4):
        m.add(box((x, -0.75, 6.33), (0.2, 1.9, 3.74), 'White', 0.02))
    m.add(quad((-6.3, -1.45, 5.2), (6.3, -1.45, 5.2), (6.3, -1.62, 8.18), (-6.3, -1.62, 8.18), 'Windows', (0, -1, 0), 1.5), box((0.0, -1.45, 4.83), (12.6, 0.12, 0.74), 'LabBlue', 0.01))
    for x in np.arange(-6.3, 6.31, 1.8):
        m.add(beam((x, -1.5, 5.2), (x, -1.67, 8.18), 0.06, 0.08, 'White', up=(1, 0, 0), caps=False))
    m.add(beam((-6.3, -1.5, 5.2), (6.3, -1.5, 5.2), 0.08, 0.06, 'White', caps=False))
    for x in (-5.2, 0.0, 5.2):
        m.add(beam((x, -1.5, 4.2), (x, -0.1, 2.9), 0.16, 0.16, 'Steel'))
    # Galleries on both sides of it, and the stairs down.
    for s in (-1.0, 1.0):
        m.add(slab(min(6.5 * s, LAB_X * s), max(6.5 * s, LAB_X * s), -1.6, -0.1, 4.32, 4.4, 'Grating', 3.0), beam((6.5 * s, -1.6, 4.3), (LAB_X * s, -1.6, 4.3), 0.1, 0.24, 'Steel', kind='C', caps=False), handrail([(6.5 * s, -1.55, 4.4), (LAB_X * s, -1.55, 4.4)], 'Yellow', spacing=1.9))
        for x in (9.0, 12.0, 15.0):
            m.add(beam((x * s, -1.5, 4.2), (x * s, -0.1, 3.0), 0.1, 0.1, 'Steel'))
    for k, x in enumerate((-16.2, -13.3)):
        m.add(_rack(x, seed=20 + k))
    for k, x in enumerate((-10.2, -7.4, -4.6)):
        m.add(_bench(x, seed=k))
    m.add(_chest(-2.5), _chest(-1.3), _cabinets(0.4, 6), _bench(7.0, seed=5), _bench(10.0, seed=3), _bottles(12.2), _rack(15.6, seed=31))
    # Ducts and pipes high up.
    m.add(pipe_run([(-LAB_X, -0.62, 10.6), (LAB_X, -0.62, 10.6)], 0.32, 'Metal', 3.0), pipe_run([(-LAB_X, -0.5, 9.75), (LAB_X, -0.5, 9.75)], 0.09, 'LabBlue', 3.0), pipe_run([(-LAB_X, -0.5, 9.45), (LAB_X, -0.5, 9.45)], 0.06, 'Red', 3.0))
    return m


def lab_front_wall():
    """The long wall opposite: tall windows, benches."""
    windows = [(-12.0, -6.0), (-6.0, 0.0), (0.0, 6.0), (6.0, 12.0)]
    m = _lab_wall(LAB_X, [(a, b, 4.0, 9.5) for a, b in windows])
    for a, b in windows:
        m.add(quad((a, 0.06, 4.0), (b, 0.06, 4.0), (b, 0.06, 9.5), (a, 0.06, 9.5), 'Daylight', (0, -1, 0), 2.0))
        for x in np.arange(a, b + 0.1, 1.5):
            m.add(beam((x, -0.02, 4.0), (x, -0.02, 9.5), 0.07, 0.12, 'White', up=(0, 1, 0), caps=False))
        for z in (4.0, 5.83, 7.67, 9.5):
            m.add(beam((a, -0.02, z), (b, -0.02, z), 0.12, 0.07, 'White', caps=False))
    for k, x in enumerate((-15.5, -12.6, -9.7, -6.6)):
        m.add(_bench(x, seed=40 + k))
    m.add(_chest(-4.5), _bench(-1.5, seed=45), _bench(1.4, seed=47), _rack(5.2, seed=51), _rack(8.2, seed=52), _cabinets(10.6, 4), _bottles(15.0, count=7))
    m.add(pipe_run([(-LAB_X, -0.5, 10.6), (LAB_X, -0.5, 10.6)], 0.14, 'White', 3.0), pipe_run([(-LAB_X, -0.5, 10.2), (LAB_X, -0.5, 10.2)], 0.09, 'LabBlue', 3.0))
    return m


def lab_side_wall():
    """A short wall with a rolling door tall enough for the biggest engines."""
    m = _lab_wall(LAB_Y, ((-4.0, 4.0, 0.0, 9.5),))
    z = 0.06
    while z < 9.4:
        m.add(box((0.0, 0.06, z + 0.145), (8.1, 0.08, 0.28), 'DoorPanel', 0.02, None, 1))
        z += 0.295
    for s in (-1.0, 1.0):
        m.add(box((4.25 * s, -0.1, 4.9), (0.5, 0.45, 9.8), 'Yellow', 0.02))
        for k in range(8):
            m.add(box((4.25 * s, -0.1, 0.3 + 0.62 * k), (0.51, 0.46, 0.3), 'Dark', 0.018))
        m.add(lamp_head((6.0 * s, -0.5, 10.3), (-0.3 * s, -1.0, -0.8), 0.7, 0.45))
    m.add(box((0.0, -0.2, 10.0), (9.6, 0.9, 0.85), 'Steel', 0.03), box((0.0, -0.15, 0.06), (8.1, 0.14, 0.12), 'Yellow', 0.01))
    m.add(box((-7.6, -0.02, 1.1), (1.1, 0.1, 2.2), 'LabBlue', 0.01), box((-7.6, -0.02, 2.28), (1.3, 0.14, 0.14), 'White', 0.01), box((-7.2, -0.1, 1.05), (0.12, 0.06, 0.03), 'Metal', 0.005), box((-7.6, -0.08, 2.6), (0.5, 0.08, 0.2), 'Screen', 0.01))
    m.add(cylinder((-8.7, -0.28, 0.5), (-8.7, -0.28, 1.0), 0.09, 'Red', 18, 0.03), cylinder((-8.7, -0.28, 1.0), (-8.7, -0.28, 1.1), 0.03, 'Dark', 10))
    m.add(_cabinets(6.6, 3), _bottles(9.4), _chest(-10.3))
    return m


def lab_floor():
    """Poured epoxy with marked lanes and a plinth under the crane for the engine."""
    m = Model()
    radius, high = LAB_PLINTH
    m.add(sheet(lambda s, t: (s, t, 0.0), (-LAB_X, LAB_X), (-LAB_Y, LAB_Y), 'Epoxy', 1.3).looking((0, 0, 1)))
    m.add(lathe([(radius + 0.02, 0.0), (radius + 0.02, 0.05), (radius, 0.07), (radius, high - 0.03), (radius - 0.03, high), (0.0, high)], 'LabPanel', 96))
    m.add(lathe([(radius + 0.004, 0.09), (radius + 0.012, 0.1), (radius + 0.012, 0.15), (radius + 0.004, 0.16)], 'Lamp', 96))
    m.add(lathe([(radius - 0.35, high + 0.003), (radius - 0.25, high + 0.003)], 'LabBlue', 96).looking((0, 0, 1)), lathe([(0.55, high + 0.003), (0.6, high + 0.003)], 'LabBlue', 64).looking((0, 0, 1)))
    for k in range(4):
        a = TAU * k / 4
        m.add(box((1.75 * math.cos(a), 1.75 * math.sin(a), high + 0.002), (2.1, 0.035, 0.004), 'LabBlue', 0.0, rot_z(a)))
    for r0, r1 in ((4.6, 4.72),):
        m.add(lathe([(r0, 0.006), (r1, 0.006)], 'Yellow', 96).looking((0, 0, 1)))
    for s in (-1.0, 1.0):
        m.add(box((0.0, 9.8 * s, 0.004), (2.0 * LAB_X, 0.12, 0.006), 'Yellow', 0.0))
        m.add(box((14.0 * s, 0.0, 0.004), (0.12, 19.6, 0.006), 'Yellow', 0.0))
        m.add(box((0.0, 7.4 * s, 0.006), (26.0, 0.3, 0.016), 'Grating', 0.0))
    return m


def lab_roof():
    """White steel under a white deck, rows of light panels, and the crane that holds the engine."""
    m = Model()
    z = LAB_HIGH
    m.add(quad((-LAB_X, -LAB_Y, z), (LAB_X, -LAB_Y, z), (LAB_X, LAB_Y, z), (-LAB_X, LAB_Y, z), 'Corrugated', (0, 0, -1), 3.0))
    for x in np.arange(-15.0, 15.1, 6.0):
        m.add(beam((x, -LAB_Y, z - 0.2), (x, LAB_Y, z - 0.2), 0.22, 0.3, 'White', kind='I', caps=False), beam((x, -LAB_Y, z - 1.1), (x, LAB_Y, z - 1.1), 0.18, 0.2, 'White', kind='I', caps=False))
        for k in range(13):
            a, b = -LAB_Y + 2.0 * k, -LAB_Y + 2.0 * (k + 1)
            m.add(beam((x, a, z - 1.1 if k % 2 else z - 0.2), (x, b, z - 0.2 if k % 2 else z - 1.1), 0.09, 0.09, 'White', caps=False))
    for y in (-9.6, -4.8, 0.0, 4.8, 9.6):
        for x in (-12.0, -6.0, 0.0, 6.0, 12.0):
            m.add(box((x, y, z - 1.28), (4.6, 0.85, 0.08), 'White', 0.02), box((x, y, z - 1.325), (4.46, 0.72, 0.012), 'Lamp', 0.0))
    rail = LAB_RAIL
    for s in (-1.0, 1.0):
        m.add(beam((-LAB_X, (LAB_Y - 0.9) * s, rail - 0.35), (LAB_X, (LAB_Y - 0.9) * s, rail - 0.35), 0.3, 0.7, 'Steel', kind='I', caps=False), box((0.0, (LAB_Y - 0.9) * s, rail + 0.03), (2.0 * LAB_X, 0.07, 0.07), 'Metal', 0.0))
        for x in np.arange(-LAB_X, LAB_X + 0.1, 6.0):
            m.add(beam((x, (LAB_Y - 0.1) * s, rail - 1.3), (x, (LAB_Y - 1.0) * s, rail - 0.75), 0.2, 0.24, 'Steel'))
        # The bridge's girders and its end carriages.
        m.add(beam((0.85 * s, -LAB_Y + 0.7, rail + 0.6), (0.85 * s, LAB_Y - 0.7, rail + 0.6), 0.42, 0.95, 'Yellow'), box((0.0, (LAB_Y - 0.9) * s, rail + 0.3), (3.4, 0.34, 0.45), 'Yellow', 0.03))
        for x in (-1.3, 1.3):
            m.add(cylinder((x, (LAB_Y - 0.9) * s - 0.1, rail + 0.14), (x, (LAB_Y - 0.9) * s + 0.1, rail + 0.14), 0.15, 'Metal', 20, 0.01))
    # The trolley over the middle.
    m.add(box((0.0, 0.0, rail + 1.2), (2.3, 1.9, 0.22), 'Yellow', 0.03), cylinder((-0.55, -0.35, rail + 1.55), (0.55, -0.35, rail + 1.55), 0.24, 'Dark', 24, 0.02), cylinder((0.6, -0.35, rail + 1.55), (1.05, -0.35, rail + 1.55), 0.19, 'LabBlue', 20, 0.03), box((-0.2, 0.55, rail + 1.5), (1.1, 0.5, 0.42), 'White', 0.02))
    m.add(handrail([(1.2, -LAB_Y + 1.2, rail + 1.05), (1.2, LAB_Y - 1.2, rail + 1.05)], 'Yellow', spacing=2.0))
    return m


def lab_hook():
    """The crane's hook and the lifting plate bolted to an engine's mount. Its origin is the mount's face."""
    m = Model()
    m.add(cylinder((0.0, 0.0, 0.0), (0.0, 0.0, 0.045), 0.17, 'Yellow', 40, 0.006), bolt_ring((0.0, 0.0, 0.045), (0.0, 0.0, 1.0), 0.135, 8, 0.016), box((0.0, 0.0, 0.14), (0.05, 0.2, 0.2), 'Yellow', 0.015))
    shackle = [(0.075 * math.cos(a), 0.0, 0.3 + 0.085 * math.sin(a)) for a in np.linspace(0.0, math.pi, 13)]
    m.add(sweep(np.array([(0.075, 0.0, 0.19)] + shackle + [(-0.075, 0.0, 0.19)]), 0.017, 'Metal', 12), cylinder((-0.1, 0.0, 0.19), (0.1, 0.0, 0.19), 0.018, 'Metal', 14, 0.003))
    hook = [(0.075 * math.cos(a), 0.075 * math.sin(a)) for a in np.linspace(-0.25 * math.pi - math.pi, 0.4 * math.pi, 19)]
    m.add(sweep(np.array([(0.0, 0.0, 0.66), (0.0, 0.0, 0.58), (0.0, -0.03, 0.53)] + [(0.0, y, 0.43 + z) for y, z in hook]), 0.03, 'Dark', 14))
    m.add(box((0.0, 0.0, 0.92), (0.2, 0.46, 0.5), 'Yellow', 0.05), cylinder((0.0, 0.0, 0.62), (0.0, 0.0, 0.7), 0.05, 'Metal', 20, 0.008))
    for s in (-1.0, 1.0):
        m.add(cylinder((-0.11 * s, 0.0, 0.95), (-0.13 * s, 0.0, 0.95), 0.1, 'Dark', 24, 0.005))
        for k in range(3):
            m.add(box((0.101 * s, -0.14 + 0.14 * k, 0.78), (0.004, 0.07, 0.1), 'Dark', 0.0, None))
    return m


def lab_cable():
    """A metre of the crane's four ropes; the game stretches it."""
    m = Model()
    for x in (-0.035, 0.035):
        for y in (-0.15, 0.15):
            m.add(cylinder((x, y, 0.0), (x, y, 1.0), 0.008, 'Dark', 8))
    return m


def lab_furniture():
    """What stands about in the hall: a work stair, a bell on its cart, a stand of instruments."""
    m = Model()
    # The work stair, by the plinth.
    x0, y0 = 5.6, 1.5
    for k in range(7):
        m.add(box((x0 + 0.28 * k, y0, 0.3 * (k + 1)), (0.3, 0.9, 0.04), 'Grating', 0.0))
    for s in (-0.47, 0.47):
        m.add(beam((x0 - 0.15, y0 + s, 0.1), (x0 + 1.9, y0 + s, 2.2), 0.05, 0.16, 'Yellow'), beam((x0 + 1.9, y0 + s, 0.1), (x0 + 1.9, y0 + s, 3.2), 0.06, 0.06, 'Yellow'), beam((x0 + 3.0, y0 + s, 0.1), (x0 + 3.0, y0 + s, 3.2), 0.06, 0.06, 'Yellow'), beam((x0 - 0.15, y0 + s, 0.1), (x0 + 3.0, y0 + s, 0.1), 0.06, 0.06, 'Yellow'))
        m.add(beam((x0 - 0.1, y0 + s, 1.1), (x0 + 1.9, y0 + s, 3.2), 0.045, 0.045, 'Yellow'), beam((x0 + 1.9, y0 + s, 3.2), (x0 + 3.0, y0 + s, 3.2), 0.045, 0.045, 'Yellow'), beam((x0 + 1.9, y0 + s, 2.7), (x0 + 3.0, y0 + s, 2.7), 0.04, 0.04, 'Yellow'), beam((x0 + 1.9, y0 + s, 0.2), (x0 + 3.0, y0 + s, 2.1), 0.04, 0.04, 'Yellow'))
        for k in (0, 1):
            m.add(cylinder((x0 + 0.2 + 2.6 * k, y0 + s - 0.04, 0.1), (x0 + 0.2 + 2.6 * k, y0 + s + 0.04, 0.1), 0.1, 'Rubber', 18, 0.015))
    m.add(box((x0 + 2.45, y0, 2.2), (1.15, 0.95, 0.05), 'DeckPlate', 0.01))
    # A bell on a cart.
    cx, cy = -9.0, 4.4
    m.add(box((cx, cy, 0.42), (2.1, 2.1, 0.12), 'LabBlue', 0.02))
    for a in (-0.85, 0.85):
        for b in (-0.85, 0.85):
            m.add(cylinder((cx + a - 0.04, cy + b, 0.13), (cx + a + 0.04, cy + b, 0.13), 0.13, 'Rubber', 18, 0.02), box((cx + a, cy + b, 0.31), (0.12, 0.12, 0.12), 'Steel', 0.01))
    bell = [(0.9 * math.sqrt(1.0 - 0.94 * t), 0.5 + 1.7 * t) for t in np.linspace(0.0, 1.0, 20)]
    pieces = [lathe(bell + [(0.3, 2.28), (0.36, 2.36), (0.36, 2.7), (0.3, 2.8)], 'Copper', 72), lathe([(r - 0.012, z) for r, z in bell], 'Copper', 72), cylinder((0.0, 0.0, 2.78), (0.0, 0.0, 2.84), 0.38, 'Metal', 48, 0.008)]
    pieces += [ring(0.9 * math.sqrt(1.0 - 0.94 * t) + 0.01, 0.02, 0.5 + 1.7 * t, 'Metal', 72, 8) for t in (0.0, 0.12, 0.26, 0.42, 0.6)]
    m.add(*(p.moved(None, (cx, cy, 0.0)) for p in pieces))
    # Instruments on wheels, with cables to the plinth.
    ix, iy = -4.9, -2.4
    turn = rot_z(0.55)
    for piece in (box((0.0, 0.0, 0.95), (0.7, 0.6, 1.5), 'White', 0.02), box((-0.0, -0.305, 1.35), (0.6, 0.012, 0.5), 'Dark', 0.004), box((0.0, -0.313, 1.35), (0.55, 0.004, 0.42), 'Screen', 0.0), box((0.0, -0.31, 0.9), (0.6, 0.02, 0.26), 'Dark', 0.004), box((0.0, -0.36, 1.03), (0.62, 0.16, 0.03), 'Dark', 0.006)):
        m.add(piece.moved(turn, (ix, iy, 0.0)))
    for a, b in ((-0.3, -0.25), (0.3, -0.25), (-0.3, 0.25), (0.3, 0.25)):
        at = turn @ np.array([a, b, 0.0])
        m.add(cylinder((ix + at[0] - 0.02, iy + at[1], 0.07), (ix + at[0] + 0.02, iy + at[1], 0.07), 0.07, 'Rubber', 14, 0.01), box((ix + at[0], iy + at[1], 0.16), (0.06, 0.06, 0.08), 'Steel', 0.004))
    for k in range(3):
        m.add(pipe([(ix + 0.1, iy + 0.3, 0.3), (ix + 0.2, iy + 0.5 + 0.1 * k, 0.03), (ix + 1.0, iy + 1.1 + 0.16 * k, 0.03), (-LAB_PLINTH[0] - 0.02, -0.5 + 0.1 * k, 0.03), (-LAB_PLINTH[0] + 0.1, -0.4 + 0.1 * k, LAB_PLINTH[1] + 0.02)], 0.014, 'Rubber', 0.15, 8))
    # Cones and a pallet of crates by the door.
    for x, y in ((4.9, -2.6), (3.4, -4.5), (-3.6, 4.6)):
        m.add(box((x, y, 0.02), (0.36, 0.36, 0.04), 'Rubber', 0.01), cylinder((x, y, 0.04), (x, y, 0.62), 0.13, 'Yellow', 20, 0.0, 0.025))
    for k, (x, y, z, w, d, h) in enumerate(((11.0, 5.4, 0.15, 1.6, 1.2, 1.1), (11.0, 5.4, 1.25, 1.3, 1.0, 0.7), (12.2, 3.7, 0.15, 1.2, 1.2, 0.9))):
        m.add(box((x, y, z + 0.5 * h), (w, d, h), 'White' if k else 'LabBlue', 0.02), box((x, y, 0.07), (w, d, 0.12), 'Bark', 0.01))
    return m


# --- What grows there -------------------------------------------------------------------


def _blade(base, along, across, length, width, slot, bend=0.0, widest=0.35):
    """One leaf: a kite, seen from both sides (its material is two-sided)."""
    base, along, across = (np.asarray(q, dtype=float) for q in (base, along, across))
    up = np.cross(across, along)
    middle = base + along * (widest * length)
    tip = base + along * length - np.array([0.0, 0.0, 1.0]) * (bend * length)
    v = [base, middle + across * (0.5 * width) - up * (0.06 * width), tip, middle - across * (0.5 * width) - up * (0.06 * width)]
    return Piece(v, [(0, 1, 2), (0, 2, 3)], [[(0, 0), (1, 0.4), (0, 1)], [(0, 0), (0, 1), (-1, 0.4)]], slot, False, facing=up if up[2] >= 0.0 else -up)


def _frame(direction):
    d = np.asarray(direction, dtype=float)
    d = d / np.linalg.norm(d)
    side = np.cross((0.0, 0.0, 1.0), d)
    side = side / np.linalg.norm(side) if np.linalg.norm(side) > 1e-3 else np.array([1.0, 0.0, 0.0])
    return d, side, np.cross(d, side)


def _fan(m, root, direction, stalk, size, blades, slot, droop, spread=2.5):
    """A palm leaf: a stalk, and blades spread out like a hand at its end."""
    d, side, up = _frame(direction)
    end = np.asarray(root) + d * stalk
    m.add(_blade(root, d, side, stalk * 1.02, 0.05, slot, 0.0, 0.5))
    for k in range(blades):
        a = spread * (k / (blades - 1.0) - 0.5)
        along = d * math.cos(a) + side * math.sin(a)
        across = side * math.cos(a) - d * math.sin(a)
        m.add(_blade(end, along, across, size * (1.0 - 0.18 * abs(a)), 0.2 * size, slot, droop * (0.7 + 0.3 * abs(a)), 0.45))


def palmetto():
    m = Model()
    random = np.random.default_rng(3)
    for k in range(11):
        a = TAU * k / 11.0 + random.uniform(-0.3, 0.3)
        lean = random.uniform(0.5, 1.5) if k < 8 else random.uniform(1.5, 3.0)
        _fan(m, (0.25 * math.cos(a), 0.25 * math.sin(a), 0.05), (math.cos(a), math.sin(a), lean), random.uniform(0.5, 0.95), random.uniform(0.5, 0.68), 8, 'LeafPalm', 0.16)
    return m


def cabbage_palm():
    m = Model()
    random = np.random.default_rng(5)
    m.add(cylinder((0.0, 0.0, -0.3), (0.1, 0.0, 4.0), 0.21, 'Bark', 9, 0.0, 0.17), cylinder((0.1, 0.0, 4.0), (0.25, 0.1, 8.2), 0.17, 'Bark', 9, 0.0, 0.19))
    for k in range(34):
        a = 2.39996 * k
        lean = 2.2 - 3.4 * k / 33.0
        _fan(m, (0.25 + 0.15 * math.cos(a), 0.1 + 0.15 * math.sin(a), 8.25 - 0.015 * k), (math.cos(a), math.sin(a), lean), random.uniform(0.9, 1.2), random.uniform(1.05, 1.3), 8, 'LeafPalm', 0.4)
    return m


def _foliage(m, centre, size, count, leaf, slot, random, low=-0.35, slim=0.8, core=True):
    """Leaves over an ellipsoid, round a dark core."""
    centre, size = np.asarray(centre, dtype=float), np.asarray(size, dtype=float)
    v = [(0.0, 0.0, -1.0)] + [(math.cos(TAU * i / 7) * math.cos(t), math.sin(TAU * i / 7) * math.cos(t), math.sin(t)) for t in (-0.6, 0.5) for i in range(7)] + [(0.0, 0.0, 1.0)]
    f = [q for i in range(7) for q in ((0, 1 + (i + 1) % 7, 1 + i), (1 + i, 1 + (i + 1) % 7, 8 + (i + 1) % 7, 8 + i), (8 + i, 8 + (i + 1) % 7, 15))]
    if core:
        m.add(Piece(centre + 0.62 * size * np.array(v), f, None, 'LeafCore'))
    k = 0
    while k < count:
        p = random.normal(size=3)
        p /= np.linalg.norm(p)
        if p[2] < low:
            continue
        k += 1
        out = p / size
        out /= np.linalg.norm(out)
        d, side, _ = _frame(out + 0.9 * random.normal(size=3) + (0.0, 0.0, 0.3))
        m.add(_blade(centre + p * size * random.uniform(0.55, 0.98), d, side, leaf * random.uniform(0.7, 1.3), slim * leaf * random.uniform(0.7, 1.2), slot, 0.1, 0.5))


def scrub_oak():
    m = Model()
    random = np.random.default_rng(7)
    for at, size, count in (((0.0, 0.0, 0.75), (1.5, 1.3, 1.15), 220), ((1.2, 0.5, 0.45), (1.0, 1.0, 0.9), 130), ((-0.9, 0.8, 0.5), (1.1, 0.9, 0.95), 130), ((-0.3, -1.1, 0.35), (0.9, 0.9, 0.8), 110)):
        _foliage(m, at, size, count, 0.36, 'LeafOak', random)
    return m


def slash_pine():
    m = Model()
    random = np.random.default_rng(9)
    m.add(cylinder((0.0, 0.0, -0.3), (0.15, 0.1, 9.0), 0.2, 'Bark', 9, 0.0, 0.13), cylinder((0.15, 0.1, 9.0), (0.1, 0.0, 14.6), 0.13, 'Bark', 8, 0.0, 0.04))
    for k in range(11):
        z = 8.0 + 0.62 * k
        a = 2.4 * k
        reach = 2.6 * (1.0 - 0.09 * k) * random.uniform(0.75, 1.1)
        tip = (0.12 + reach * math.cos(a), 0.05 + reach * math.sin(a), z + 0.9)
        m.add(cylinder((0.12, 0.05, z), tip, 0.06, 'Bark', 5, 0.0, 0.03))
        _foliage(m, tip, (1.15, 1.15, 0.62), 80, 0.8, 'LeafPine', random, -0.6, 0.28, False)
    _foliage(m, (0.1, 0.0, 14.7), (0.95, 0.95, 0.8), 80, 0.75, 'LeafPine', random, -0.6, 0.28, False)
    return m


SITE = {  # id: (function, options for kit.build, whether it casts the soot of launches)
    'PadMound': (pad_mound, dict(reach=8.0, rays=24)),
    'FlameDeflector': (flame_deflector, dict(reach=6.0, rays=24)),
    'LaunchTable': (launch_table, dict(reach=2.5, rays=24)),
    'HoldDown': (hold_down, dict(reach=0.8, rays=30)),
    'HoldDownBase': (hold_down_base, dict(reach=0.6, rays=30)),
    'PadFurniture': (pad_furniture, dict(reach=2.5, rays=16)),
    'TowerStorey': (tower_storey, dict(reach=3.0, rays=20)),
    'TowerBase': (tower_base, dict(reach=2.0, rays=24)),
    'TowerTop': (tower_top, dict(reach=2.5, rays=20)),
    'CrewArm': (crew_arm, dict(reach=1.5, rays=20)),
    'CrewArmEnd': (crew_arm_end, dict(reach=1.5, rays=20)),
    'UmbilicalArm': (umbilical_arm, dict(reach=1.0, rays=20)),
    'UmbilicalEnd': (umbilical_end, dict(reach=0.8, rays=20)),
    'LightningMast': (lightning_mast, dict(reach=2.0, rays=10)),
    'Wires': (wires, dict(reach=0.5, rays=4)),
    'WaterTower': (water_tower, dict(reach=5.0, rays=20)),
    'SphereTank': (sphere_tank, dict(reach=6.0, rays=20)),
    'FuelTank': (fuel_tank, dict(reach=3.0, rays=20)),
    'PipeRack': (pipe_rack, dict(reach=1.2, rays=20)),
    'Fence': (fence, dict(reach=0.5, rays=6)),
    'Floodlights': (floodlights, dict(reach=1.5, rays=12)),
    'StreetLamp': (street_lamp, dict(reach=0.6, rays=8)),
    'Vab': (vab, dict(reach=15.0, rays=24)),
    'LaunchControl': (launch_control, dict(reach=6.0, rays=24)),
    'EngineLab': (engine_lab, dict(reach=8.0, rays=24)),
    'TestStand': (test_stand, dict(reach=6.0, rays=20)),
    'TestCell': (test_cell, dict(reach=1.5, rays=24, views={'': ((1.0, -1.35, 0.35), (0.0, 0.0, 24.0), 9.0)})),
    'TestAdapter': (test_adapter, dict(reach=0.4, rays=24)),
    'TestShell': (test_shell, dict(reach=0.8, rays=24)),
    'Palmetto': (palmetto, dict(reach=0.6, rays=16)),
    'CabbagePalm': (cabbage_palm, dict(reach=1.0, rays=16)),
    'ScrubOak': (scrub_oak, dict(reach=0.9, rays=16)),
    'SlashPine': (slash_pine, dict(reach=1.2, rays=16)),
    'BayWall': (bay_wall, dict(reach=5.0, rays=20, views={'': ((0.3, -1.0, 0.1),)})),
    'BayDoorWall': (bay_door_wall, dict(reach=5.0, rays=20, views={'': ((0.3, -1.0, 0.1),)})),
    'BayFloor': (bay_floor, dict(reach=1.0, rays=10)),
    'BayGround': (bay_ground, dict(reach=0.1, rays=2)),
    'BayRoof': (bay_roof, dict(reach=4.0, rays=16, views={'': ((0.4, -1.0, -0.6),)})),
    'LabBackWall': (lab_back_wall, dict(reach=2.0, rays=24, views={'': ((0.3, -1.0, 0.1),), 'Near': ((0.3, -1.0, 0.25), (-5.0, 0.0, 2.0), 7.0)})),
    'LabFrontWall': (lab_front_wall, dict(reach=2.0, rays=24, views={'': ((0.3, -1.0, 0.1),)})),
    'LabSideWall': (lab_side_wall, dict(reach=2.0, rays=24, views={'': ((0.3, -1.0, 0.1),)})),
    'LabFloor': (lab_floor, dict(reach=1.0, rays=16)),
    'LabRoof': (lab_roof, dict(reach=2.0, rays=16, views={'': ((0.4, -1.0, -0.6),)})),
    'LabHook': (lab_hook, dict(reach=0.3, rays=30, inset=0.0)),
    'LabCable': (lab_cable, dict(reach=0.1, rays=4)),
    'Runway': (runway, dict(reach=0.0003, rays=4, inset=0.0, views={'': ((-1.0, -0.15, 0.5),)})),
    'RunwayTouch': (lambda: runway('touch'), dict(reach=0.0003, rays=4, inset=0.0, views={'': ((-1.0, -0.15, 0.5),)})),
    'RunwayAim': (lambda: runway('aim'), dict(reach=0.0003, rays=4, inset=0.0, views={'': ((-1.0, -0.15, 0.5),)})),
    'Runway09': (lambda: runway('', '09'), dict(reach=0.0003, rays=4, inset=0.0, views={'': ((-1.0, -0.15, 0.5),)})),
    'Runway27': (lambda: runway('', '27'), dict(reach=0.0003, rays=4, inset=0.0, views={'': ((-1.0, -0.15, 0.5),)})),
    'LabFurniture': (lab_furniture, dict(reach=0.8, rays=24, views={'': ((-0.6, -1.0, 0.4),)})),
}

LOOKS = {
    'Steel': ((0.42, 0.44, 0.45), 0.1, 0.55), 'Concrete': ((0.45, 0.44, 0.42), 0.0, 0.85), 'Hardstand': ((0.4, 0.39, 0.37), 0.0, 0.85),
    'Brick': ((0.36, 0.3, 0.26), 0.0, 0.85), 'Firebrick': ((0.42, 0.32, 0.25), 0.0, 0.9), 'Refractory': ((0.25, 0.23, 0.22), 0.0, 0.9),
    'Scorched': ((0.12, 0.1, 0.09), 0.3, 0.75), 'Slope': ((0.5, 0.49, 0.46), 0.0, 0.85), 'DeckPlate': ((0.3, 0.31, 0.32), 0.5, 0.5),
    'Grating': ((0.2, 0.21, 0.22), 0.7, 0.5), 'Corrugated': ((0.62, 0.64, 0.66), 0.2, 0.45), 'Cladding': ((0.74, 0.74, 0.72), 0.0, 0.5),
    'DoorPanel': ((0.55, 0.57, 0.6), 0.1, 0.5), 'Windows': ((0.03, 0.05, 0.07), 0.0, 0.08), 'Yellow': ((0.8, 0.5, 0.04), 0.0, 0.5),
    'LeafPalm': ((0.12, 0.17, 0.07), 0.0, 0.6), 'LeafOak': ((0.07, 0.11, 0.04), 0.0, 0.7), 'LeafCore': ((0.02, 0.025, 0.012), 0.0, 0.9), 'LeafPine': ((0.08, 0.12, 0.05), 0.0, 0.7), 'Bark': ((0.2, 0.17, 0.14), 0.0, 0.9),
    'Grass': ((0.09, 0.1, 0.045), 0.0, 0.9), 'Asphalt': ((0.07, 0.07, 0.072), 0.0, 0.85), 'Gravel': ((0.25, 0.23, 0.2), 0.0, 0.9),
    'Lamp': ((1.0, 0.95, 0.8), 0.0, 0.3), 'Beacon': ((0.9, 0.05, 0.02), 0.0, 0.3), 'ChainLink': ((0.5, 0.5, 0.5), 0.8, 0.4), 'BayFloor': ((0.36, 0.37, 0.38), 0.0, 0.3),
    'Epoxy': ((0.42, 0.44, 0.45), 0.0, 0.15), 'LabPanel': ((0.75, 0.76, 0.76), 0.0, 0.35), 'LabBlue': ((0.05, 0.13, 0.24), 0.0, 0.4), 'Screen': ((0.05, 0.3, 0.35), 0.0, 0.2), 'Daylight': ((0.7, 0.8, 0.9), 0.0, 0.2),
}  # for previews; the game has its own finishes
