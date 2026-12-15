# What the insides of capsules and cockpits are made of: walls with holes for windows and hatches,
# seats, stowage, and instrument panels (used by cabin.py and cockpit.py, built by build_parts.py).
#
# A panel is a list of Sections. Each knows its screens, switches, lamps and gauges with their
# names, and panel_face.py draws the lettering from the same list.

import math

import numpy as np

import kit
from kit import (TAU, Curve, Piece, cylinder, ellipsoid, hex_bolt, lathe, panel, pipe, polar, rim, ring, rot_z, rounded, sweep, turned)


class Shell:
    """A round capsule: its outside (from the bottom up), and the cabin's wall inside it."""

    def __init__(self, hull, wall, top, floor):
        self.hull, self.wall, self.top, self.floor = Curve(hull), wall, top, floor

    def opening(self, z, angle, width, height, radius, flare=0.03):
        return Opening(self.hull.frame(self.hull.s_at_z(z), angle), self.wall, width, height, radius, flare)

    def inside(self):
        """The cabin's wall as a curve that faces inwards, from the top down."""
        n = self.hull.normal(0.5 * self.hull.length) * -self.wall
        (r0, z0), (r1, z1) = self.hull.p[0] + n, self.hull.p[-1] + n
        slope = (r1 - r0) / (z1 - z0)
        return Curve([(r0 + slope * (z - z0), z) for z in (self.top, self.floor)])


class Opening:
    """A hole through hull and wall: a rectangle with round corners, square to the hull."""

    def __init__(self, frame, wall, width, height, radius, flare=0.03):
        self.m, self.o = frame  # on the hull; z outwards
        self.wall = wall        # from there to the cabin's wall (m)
        self.w, self.h, self.r, self.flare = width, height, radius, flare

    def distance(self, p):
        """How far outside its edge points are, seen along its axis (m)."""
        q = np.abs((np.atleast_2d(p) - self.o) @ self.m[:, :2]) - np.array([0.5 * self.w, 0.5 * self.h]) + self.r
        return np.linalg.norm(np.maximum(q, 0.0), axis=1) + np.minimum(q.max(axis=1), 0.0) - self.r

    def outline(self, grow=0.0, steps=14):
        return rounded(self.w + 2.0 * grow, self.h + 2.0 * grow, self.r + max(grow, -0.6 * self.r), steps)

    def bend(self, x):
        """How much further in the wall is this far to the side of the middle (m)."""
        radius = (math.hypot(self.o[0], self.o[1]) - self.wall) / math.hypot(self.m[0, 2], self.m[1, 2])
        return radius - np.sqrt(radius * radius - np.square(x))

    def inward(self, depth=0.0):
        """(matrix, position) on its axis: x across, z into the cabin."""
        return np.column_stack([-self.m[:, 0], self.m[:, 1], -self.m[:, 2]]), self.o - self.m[:, 2] * depth


class FlatOpening(Opening):
    """A hole of any convex shape in a flat wall."""

    def __init__(self, frame, wall, points, radius, flare=0.03):
        points = np.asarray(points, dtype=float)
        size = points.max(axis=0) - points.min(axis=0)
        super().__init__(frame, wall, size[0], size[1], radius, flare)
        self.points = points

    def outline(self, grow=0.0, steps=14):
        # inward() looks from the other side: x is turned round there.
        points = grown(self.points * np.array([-1.0, 1.0]), grow)
        return rounded_polygon(points, max(self.r + grow, 0.3 * self.r), steps)

    def bend(self, x):
        return np.zeros_like(x)


def anticlockwise(points):
    p = np.asarray(points, dtype=float)
    q = np.roll(p, -1, axis=0)
    return p if np.sum(p[:, 0] * q[:, 1] - q[:, 0] * p[:, 1]) > 0.0 else p[::-1]


def grown(points, by):
    """A convex outline with its sides moved outwards."""
    p = anticlockwise(points)
    d = np.roll(p, -1, axis=0) - p
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    n = np.column_stack([d[:, 1], -d[:, 0]])
    out = []
    for i in range(len(p)):
        k = i - 1
        out.append(np.linalg.solve(np.array([n[k], n[i]]), np.array([n[k] @ p[i] + by, n[i] @ p[i] + by])))
    return np.array(out)


def rounded_polygon(points, radius, steps=8):
    """A convex outline with round corners, anticlockwise."""
    p = anticlockwise(points)
    out = []
    for i in range(len(p)):
        a, b = p[i - 1] - p[i], p[(i + 1) % len(p)] - p[i]
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        a, b = a / la, b / lb
        half = 0.5 * math.acos(float(np.clip(a @ b, -1.0, 1.0)))
        r = min(radius, 0.48 * min(la, lb) * math.tan(half))
        centre = p[i] + (a + b) / np.linalg.norm(a + b) * r / math.sin(half)
        start = p[i] + a * r / math.tan(half) - centre
        turn = math.pi - 2.0 * half
        for k in range(steps + 1):
            c, s = math.cos(turn * k / steps), math.sin(turn * k / steps)
            out.append(tuple(centre + np.array([c * start[0] - s * start[1], s * start[0] + c * start[1]])))
    return out


def clipped(points, normal, limit):
    """The part of a convex outline where p . normal < limit."""
    p, out = [np.asarray(q, dtype=float) for q in points], []
    for a, b in zip(p, p[1:] + p[:1]):
        da, db = a @ np.asarray(normal) - limit, b @ np.asarray(normal) - limit
        if da <= 0.0:
            out.append(a)
        if da * db < 0.0:
            out.append(a + (b - a) * da / (da - db))
    return np.array(out)


def ray(points, angle, centre):
    """How far it is from the centre to the outline in a direction."""
    d, best = np.array([math.cos(angle), math.sin(angle)]), 0.0
    p = np.asarray(points, dtype=float) - centre
    for a, b in zip(p, np.roll(p, -1, axis=0)):
        e = b - a
        det = d[0] * -e[1] + d[1] * e[0]
        if abs(det) < 1e-12:
            continue
        t, s = (a[0] * -e[1] + a[1] * e[0]) / det, (d[0] * a[1] - d[1] * a[0]) / det
        if t > 0.0 and -1e-6 <= s <= 1.0 + 1e-6:
            best = max(best, t)
    return best


def matched(outer, hole):
    """Both outlines with points at the same angles, so that a rim fits between them."""
    centre = np.asarray(hole, dtype=float).mean(axis=0)
    angles = []
    for points in (outer, hole):
        q = np.asarray(points, dtype=float) - centre
        angles += list(np.arctan2(q[:, 1], q[:, 0]))
    angles = sorted(angles)
    angles = [a for a, b in zip(angles, angles[1:] + [angles[0] + TAU]) if b - a > 1e-5]
    return [[tuple(centre + ray(points, a, centre) * np.array([math.cos(a), math.sin(a)])) for a in angles] for points in (outer, hole)]


class Facet:
    """A flat piece of wall, seen from inside: x to the right, y up, z into the cabin."""

    def __init__(self, corners, within=(0.0, 0.0, 1.1), up=(0.0, 0.0, 1.0)):
        corners = np.asarray(corners, dtype=float)
        self.o = corners.mean(axis=0)
        n = sum(np.cross(a - self.o, b - self.o) for a, b in zip(corners, np.roll(corners, -1, axis=0)))
        n /= np.linalg.norm(n)
        if n @ (np.asarray(within) - self.o) < 0.0:
            n = -n
        y = np.asarray(up, dtype=float) - n * (n @ np.asarray(up, dtype=float))
        y /= np.linalg.norm(y)
        self.m = np.column_stack([np.cross(y, n), y, n])
        self.points = anticlockwise((corners - self.o) @ self.m[:, :2])

    def at(self, x, y, z=0.0):
        return self.o + self.m @ np.array([x, y, z])

    def frame(self, x, y, lift=0.0):
        return self.m, self.at(x, y, lift)

    def opening(self, points, wall, radius, flare=0.03):
        """A hole in it; the points are in its own x and y."""
        turn = np.column_stack([-self.m[:, 0], self.m[:, 1], -self.m[:, 2]])
        return FlatOpening((turn, self.o - self.m[:, 2] * wall), wall, np.asarray(points, dtype=float) * np.array([-1.0, 1.0]), radius, flare)

    def cover(self, m, holes=(), across=(), upwards=(), slot='CabinLiner', gap=0.006, margin=0.012):
        """Panels over it: cut along x at 'across' and along y at 'upwards', each with at most one hole."""
        hole_at = [(h, h.points.mean(axis=0) * np.array([-1.0, 1.0])) for h in holes]
        for slot_, lift, inset, cuts in (('CabinFrame', 0.0, -0.004, False), (slot, 0.014, gap, True)):
            xs = [-9.0] + (list(across) if cuts else [0.5 * (a[1][0] + b[1][0]) for a, b in zip(hole_at, hole_at[1:])]) + [9.0]
            ys = [-9.0] + (list(upwards) if cuts else []) + [9.0]
            for x0, x1 in zip(xs, xs[1:]):
                for y0, y1 in zip(ys, ys[1:]):
                    cell = self.points
                    for normal, limit in (((-1, 0), -x0), ((1, 0), x1), ((0, -1), -y0), ((0, 1), y1)):
                        cell = clipped(cell, normal, limit) if len(cell) else cell
                    if len(cell) < 3 or np.ptp(cell[:, 0]) < 0.03 or np.ptp(cell[:, 1]) < 0.03:
                        continue
                    cell = grown(cell, -inset)
                    inside = [h for h, c in hole_at if x0 < c[0] < x1 and y0 < c[1] < y1]
                    if inside:
                        outer, hole = matched(cell, inside[0].outline(inside[0].flare + margin))
                        piece = rim(outer, hole, lift - 0.012, lift, slot_, 0.004 if cuts else 0.001)
                    else:
                        piece = kit.extrude_outline([tuple(q) for q in cell], lift - 0.012, lift, slot_, 0.004 if cuts else 0.0)
                    m.add(piece.moved(self.m, self.o))


def divided(outline, parts=10):
    """The outline with its long sides in parts, so that it can be bent."""
    out = []
    for a, b in zip(outline, list(outline[1:]) + [outline[0]]):
        a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
        count = parts if np.linalg.norm(b - a) > 0.2 else 1
        out += [tuple(a + (b - a) * i / count) for i in range(count)]
    return out


def cut(piece, openings, margin):
    """The piece without its faces in the openings."""
    middles = np.array([piece.v[list(f)].mean(axis=0) for f in piece.f])
    keep = np.ones(len(piece.f), dtype=bool)
    for opening in openings:
        near = (middles - opening.o) @ opening.m[:, 2]
        keep &= (opening.distance(middles) > opening.flare + margin) | (near < -0.5) | (near > 0.3)
    uvs = None if piece.uv is None else [uv for uv, k in zip(piece.uv, keep) if k]
    out = Piece(piece.v, [f for f, k in zip(piece.f, keep) if k], uvs, piece.slot, piece.smooth, piece.inside, piece.facing, piece.axis)
    out.swings = piece.swings
    return out


def skin(curve, slot, segments, rows):
    """The wall behind the panels, fine enough to cut holes in."""
    p = lathe([tuple(curve.at(curve.length * i / rows)) for i in range(rows + 1)], slot, segments)
    p.inside = True
    return p


# --- Walls --------------------------------------------------------------------------------------------


def liner(m, curve, openings, rows=(0.50, 1.02), count=12, fine=(260, 60)):
    """Panels all round, in rows (distances down the wall), over a skin that shows in the gaps."""
    m.add(cut(skin(curve, 'CabinFrame', *fine), openings, 0.012))
    rows = [0.02, *rows, curve.length - 0.03]
    for k in range(len(rows) - 1):
        for i in range(count):
            a0 = TAU * (i - 0.5) / count
            r = curve.at(0.5 * (rows[k] + rows[k + 1]))[0]
            gap = 0.012 / r
            a1 = a0 + TAU / count
            near = any(o.distance(polar(*[curve.at(s)[0], a, curve.at(s)[1]])[None])[0] < 0.10
                       for o in openings for s in np.linspace(rows[k], rows[k + 1], 9) for a in np.linspace(a0, a1, 9)
                       if math.cos(a - math.atan2(o.o[1], o.o[0])) > 0.5)
            p = panel(curve, rows[k] + 0.012, rows[k + 1] - 0.012, a0 + gap, a1 - gap, 0.014, 'CabinLiner', 0.005, 0.022 if near else 0.12, 20 if near else None)
            m.add(cut(p, openings, 0.036) if near else p)
            if not near:  # fasteners
                for s in (rows[k] + 0.05, rows[k + 1] - 0.05):
                    for t in (0.14, 0.86):
                        f, o = curve.frame(s, a0 + t * TAU / count, 0.0138)
                        m.add(lathe([(0.009, 0.0), (0.0075, 0.0015), (0.0, 0.0015)], 'Metal', 8).moved(f, o))


def window(m, opening, slot='CabinFrame'):
    f, o = opening.inward()
    n, wall = len(opening.outline()), opening.wall
    rows = [(opening.outline(0.0), 0.0), (opening.outline(0.0), 0.035), (opening.outline(opening.flare), wall + 0.035)]  # the sleeve
    v = [(x, y, z) for outline, z in rows for x, y in outline]
    faces = [(r * n + i, r * n + (i + 1) % n, (r + 1) * n + (i + 1) % n, (r + 1) * n + i) for r in range(2) for i in range(n)]
    sleeve = Piece(v, faces, None, 'CabinDark')
    sleeve.inside = True
    m.add(sleeve.moved(f, o))
    # The frame and its bolts lie on the wall, which comes further in at the sides.
    frame = rim(divided(opening.outline(opening.flare + 0.055)), divided(opening.outline(opening.flare - 0.002)), wall - 0.005, wall + 0.042, slot, 0.008)
    frame.v[:, 2] += np.where(frame.v[:, 2] > wall, opening.bend(frame.v[:, 0]), 0.0)
    m.add(frame.moved(f, o))
    m.add(rim(opening.outline(0.012), opening.outline(-0.012), 0.03, 0.05, 'Rubber', 0.004).moved(f, o))
    m.add(kit.extrude_outline(opening.outline(0.002), 0.02, 0.026, 'CabinGlass').moved(f, o))
    for x, y in opening.outline(opening.flare + 0.028, 3):
        m.add(hex_bolt(o + f @ np.array([x, y, wall + 0.042 + float(opening.bend(x))]), f[:, 2], 0.0065, 0.004))


def hatch(m, opening):
    """The door from inside: a ribbed plate, its window, and the gearbox that draws the latches."""
    f, o = opening.inward()
    kx, ky, wall = opening.w / 0.70, opening.h / 0.88, opening.wall
    at = lambda x, y, z: o + f @ np.array([x, y, z])  # noqa: E731
    port = Opening((opening.m, opening.o + opening.m @ np.array([0.0, 0.18 * ky, 0.0])), wall, 0.2, 0.2, 0.0999, 0.0)
    edge = 0.5 * opening.w - 0.035
    # The plate's inner face as a grid, so that the port can be cut out of it.
    nx, ny = 36, 46
    xs, ys = np.linspace(-0.5 * opening.w, 0.5 * opening.w, nx + 1), np.linspace(-0.5 * opening.h, 0.5 * opening.h, ny + 1)
    grid = Piece([(x, y, 0.062) for y in ys for x in xs], [(j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i) for j in range(ny) for i in range(nx)],
                 None, 'CabinLiner').looking((0, 0, 1)).moved(f, o)
    middles = np.array([grid.v[list(q)].mean(axis=0) for q in grid.f])
    grid.f = [q for q, d, e in zip(grid.f, port.distance(middles), opening.distance(middles)) if d > 0.004 and e < -0.014]
    m.add(grid)
    # The frame covers the wall's cut edge, so it bends with the wall, which comes further in at the sides.
    frame = rim(divided(opening.outline(0.09)), divided(opening.outline(-0.004)), max(wall - 0.10, 0.0), wall + 0.05, 'CabinFrame', 0.008)
    frame.v[:, 2] += np.where(frame.v[:, 2] > wall - 0.03, opening.bend(frame.v[:, 0]), 0.0)
    m.add(frame.moved(f, o))
    m.add(rim(opening.outline(0.002), opening.outline(-0.026), 0.05, 0.085, 'Rubber', 0.008).moved(f, o))
    n = len(port.outline())
    v = [(x, y + 0.18 * ky, z) for z in (0.0, 0.064) for x, y in port.outline()]
    tube = Piece(v, [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)], None, 'CabinDark')
    tube.inside = True
    m.add(tube.moved(f, o))
    m.add(rim(port.outline(0.035), port.outline(-0.002), 0.06, 0.085, 'Metal', 0.006).moved(f, at(0, 0.18 * ky, 0)))
    m.add(kit.extrude_outline(port.outline(0.002), 0.02, 0.026, 'CabinGlass').moved(f, at(0, 0.18 * ky, 0)))
    for x in (-0.22 * kx, 0.22 * kx):
        m.add(kit.box((x, -0.02 * ky, 0.075), (0.028, 0.70 * ky, 0.03), 'CabinFrame', 0.006).moved(f, o))
    for y in (-0.33 * ky, -0.03 * ky):
        m.add(kit.box((0.0, y, 0.073), (0.42 * kx, 0.028, 0.026), 'CabinFrame', 0.006).moved(f, o))
    m.add(kit.box((0.0, -0.17 * ky, 0.095), (0.17, 0.15, 0.07), 'CabinDark', 0.012).moved(f, o))  # gearbox
    m.add(cylinder(at(0.0, -0.17 * ky, 0.12), at(0.0, -0.17 * ky, 0.155), 0.036, 'Metal', 24, 0.004))
    m.add(pipe([at(0.0, -0.17 * ky, 0.145), at(0.10, -0.12 * ky, 0.15), at(0.24, -0.04 * ky, 0.15)], 0.011, 'Metal', 0.03, 10))
    m.add(ellipsoid(at(0.245, -0.037 * ky, 0.15), (0.02, 0.02, 0.02), 'CabinRed', 14, 8))
    for y in (-0.30 * ky, -0.10 * ky, 0.10 * ky, 0.30 * ky):  # latches and their rods
        for s in (-1, 1):
            m.add(kit.box((s * edge, y, 0.085), (0.05, 0.06, 0.028), 'Metal', 0.005).moved(f, o))
    for s in (-1, 1):
        m.add(cylinder(at(s * edge, -0.36 * ky, 0.105), at(s * edge, 0.36 * ky, 0.105), 0.007, 'Metal', 10))
        m.add(cylinder(at(s * 0.085, -0.17 * ky, 0.10), at(s * edge, -0.17 * ky, 0.105), 0.007, 'Metal', 10))


def handrail(m, a, b, out, slot='CabinBlue', radius=0.0125):
    a, b, out = (np.asarray(q, dtype=float) for q in (a, b, out))
    out = out / np.linalg.norm(out)
    along = (b - a) / np.linalg.norm(b - a)
    m.add(pipe([a, a + out * 0.055, b + out * 0.055, b], radius, slot, 0.03, 12))
    for p in (a, b):
        m.add(turned([(0.026, 0.0), (0.026, 0.006), (0.018, 0.01), (0.0, 0.01)], p, out, 'Metal', 16))
        m.add([hex_bolt(p + along * s * 0.019 + out * 0.006, out, 0.004, 0.003) for s in (-1, 1)])


def deck(m, curve, count=4, size=0.36):
    """The floor and its plates."""
    low = curve.at(curve.length)
    m.add(lathe([(0.0, low[1]), (low[0] - 0.05, low[1]), (low[0] - 0.012, low[1] + 0.015), (low[0], low[1] + 0.05)], 'CabinDark', 96).looking((0, 0, 1)))
    for i in range(-count, count):  # floor plates
        for j in range(-count, count):
            x, y = size * (i + 0.5), size * (j + 0.5)
            if math.hypot(abs(x) + 0.5 * size, abs(y) + 0.5 * size) < low[0] - 0.05:
                m.add(kit.box((x, y, low[1] + 0.006), (size - 0.01, size - 0.01, 0.012), 'CabinFrame', 0.004))


def tunnel(m, curve, r=0.40, up=0.21, lamps=0.555, wide=0.16):
    """The bulkhead overhead, the way out through it with the docking hatch, and lamps round it."""
    high = curve.at(0.0)
    m.add(lathe([(high[0] + 0.01, high[1] - 0.02), (high[0] - 0.03, high[1]), (r, high[1])], 'CabinFrame', 96).looking((0, 0, -1)))
    m.add(lathe([(r, high[1]), (r - 0.025, high[1] + 0.02), (r - 0.025, high[1] + up + 0.05)], 'CabinLiner', 64).looking((-1e-6, 0, 0)))
    m.pieces[-1].facing, m.pieces[-1].inside = None, True
    m.add(ring(r, 0.016, high[1] - 0.004, 'CabinFrame', 64, 10))
    m.add(lathe(kit.chamfered([(0.0, high[1] + up), (r - 0.10, high[1] + up), (r - 0.055, high[1] + up + 0.02), (r - 0.028, high[1] + up + 0.05)], 0.01), 'CabinLiner', 64).looking((0, 0, -1)))  # the docking hatch
    m.add(cylinder((0, 0, high[1] + up), (0, 0, high[1] + up - 0.035), 0.05, 'Metal', 24, 0.005))
    m.add([pipe([(0, 0, high[1] + up - 0.025), (0.16 * math.cos(a), 0.16 * math.sin(a), high[1] + up - 0.025)], 0.009, 'Metal', 0.02, 10) for a in (0.4, 0.4 + TAU / 3, 0.4 + 2 * TAU / 3)])
    m.add(ring(0.16, 0.010, high[1] + up - 0.025, 'CabinRed', 40, 10))
    for i in range(8):  # ring frame between wall and bulkhead, with its lamps
        a = TAU * (i + 0.5) / 8
        m.add(kit.box(polar(lamps, a, high[1] - 0.022), (wide, 0.26, 0.032), 'CabinLiner', 0.008, rot_z(a)))
        m.add(kit.box(polar(lamps, a, high[1] - 0.040), (0.045, 0.20, 0.006), 'CabinLamp', 0.002, rot_z(a)))


def wall_lamp(m, frame, length=0.34):
    f, o = frame
    m.add(kit.extrude_outline(rounded(length, 0.075, 0.02, 5), 0.0, 0.026, 'CabinFrame', 0.006).moved(f, o))
    m.add(kit.extrude_outline(rounded(length - 0.03, 0.045, 0.015, 5), 0.02, 0.029, 'CabinLamp', 0.002).moved(f, o))


# --- Stowage ------------------------------------------------------------------------------------------


def lockers(m, curve, angles, r_front, z0, z1, count, labels=True):
    """Cupboards along the foot of the wall: doors with a latch, a lid that meets the wall."""
    a0, a1 = angles
    back = float(np.interp(z1, [curve.at(curve.length)[1], curve.at(0)[1]], [curve.at(curve.length)[0], curve.at(0)[0]])) - 0.005
    foot = curve.at(curve.length)[0] - 0.005
    n = max(int((a1 - a0) * r_front / 0.05), 6)
    body = lathe([(r_front, z0), (r_front, z1 - 0.02), (r_front + 0.02, z1), (back, z1)], 'CabinFrame', n, a0, a1 - a0)
    middle = 0.5 * (a0 + a1)
    m.add(body.looking((-math.cos(middle), -math.sin(middle), 0.3)))
    for a in (a0, a1):
        c, s = math.cos(a), math.sin(a)
        outline = [(r_front, z0), (r_front, z1 - 0.02), (r_front + 0.02, z1), (back, z1), (foot, z0)]
        side = np.array([s, -c, 0.0]) * (1 if a == a0 else -1)
        m.add(Piece([(r * c, r * s, z) for r, z in outline], [tuple(range(5))], None, 'CabinFrame', False).looking(side))
    front = Curve([(r_front, z1 - 0.015), (r_front, z0 + 0.01)])
    for i in range(count):
        b0, b1 = a0 + (a1 - a0) * i / count + 0.008, a0 + (a1 - a0) * (i + 1) / count - 0.008
        m.add(panel(front, 0.01, front.length - 0.01, b0, b1, 0.012, 'CabinLiner', 0.004, 0.06))
        f, o = front.frame(0.07, 0.5 * (b0 + b1), 0.012)
        m.add(kit.box((0, 0, 0.005), (0.09, 0.032, 0.012), 'CabinDark', 0.004).moved(f, o))
        m.add(kit.box((0, 0.004, 0.013), (0.05, 0.012, 0.008), 'Metal', 0.002).moved(f, o))
        if labels:
            f, o = front.frame(0.14, 0.5 * (b0 + b1) + 0.05, 0.0125)
            m.add(kit.box((0, 0, 0.0), (0.06, 0.022, 0.002), ('CabinBlue', 'CabinRed', 'CabinYellow')[i % 3], 0.0005).moved(f, o))


def breaker_board(m, frame, columns=11, rows=5):
    """A board of circuit breakers on the side wall, within reach of a seat."""
    f, o = frame
    w, h = 0.052 * columns + 0.05, 0.062 * rows + 0.05
    m.add(kit.extrude_outline(rounded(w + 0.03, h + 0.03, 0.02, 4), -0.02, 0.028, 'CabinDark', 0.006).moved(f, o))
    m.add(kit.extrude_outline(rounded(w, h, 0.012, 4), 0.02, 0.034, 'CabinPanel', 0.002).moved(f, o))
    for j in range(rows):
        y = 0.062 * (j - 0.5 * (rows - 1))
        m.add(kit.box((0, y - 0.026, 0.0345), (w - 0.03, 0.002, 0.001), 'White', 0.0003).moved(f, o))
        for i in range(columns):
            x = 0.052 * (i - 0.5 * (columns - 1))
            out = 0.020 if (i * 7 + j * 5) % 17 == 0 else 0.012
            m.add(turned([(0.011, 0.0), (0.011, 0.003), (0.0075, 0.004), (0.0075, out), (0.006, out + 0.002), (0.0, out + 0.002)], o + f @ np.array([x, y, 0.034]), f[:, 2], 'CabinDark', 10))
            m.add(turned([(0.0078, out - 0.003), (0.0078, out - 0.001)], o + f @ np.array([x, y, 0.034]), f[:, 2], 'White', 10))
    for x in (-1, 1):
        for y in (-1, 1):
            m.add(hex_bolt(o + f @ np.array([x * (0.5 * w - 0.012), y * (0.5 * h - 0.012), 0.034]), f[:, 2], 0.005, 0.003))


# --- Seats --------------------------------------------------------------------------------------------


def cushion(a, b, width, thick, slot, up=(0.0, 0.0, 1.0), round_=0.022):
    """A pad between two points on its centre line (its underside)."""
    a, b, up = (np.asarray(q, dtype=float) for q in (a, b, up))
    x = (b - a) / np.linalg.norm(b - a)
    z = up - x * np.dot(up, x)
    z /= np.linalg.norm(z)
    return kit.box((0, 0, 0.5 * thick), (np.linalg.norm(b - a), width, thick), slot, round_).moved(np.column_stack([x, np.cross(z, x), z]), 0.5 * (a + b))


def strap(points, width, side, slot='CabinStrap', thick=0.003):
    """A flat belt along a line; side: across it."""
    path = kit.fillet(points, 0.05, 4)
    side = np.asarray(side, dtype=float)
    v, f = [], []
    for i, p in enumerate(path):
        t = path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]
        t = t / np.linalg.norm(t)
        s = side - t * np.dot(side, t)
        s /= np.linalg.norm(s)
        n = np.cross(t, s)
        v += [p - s * 0.5 * width - n * thick, p + s * 0.5 * width - n * thick, p + s * 0.5 * width + n * thick, p - s * 0.5 * width + n * thick]
    for i in range(len(path) - 1):
        f += [(4 * i + k, 4 * i + (k + 1) % 4, 4 * i + 4 + (k + 1) % 4, 4 * i + 4 + k) for k in range(4)]
    f += [(0, 1, 2, 3), tuple(4 * (len(path) - 1) + k for k in range(4))]
    return Piece(v, f, None, slot, False)


LONG_LEGS = ((0.13, -0.67), (0.33, -0.185), (0.40, -0.165), (0.80, -0.345))
SHORT_LEGS = ((0.10, -0.67), (0.24, -0.20), (0.30, -0.17), (0.54, -0.40))  # shins down: for small cabins
COUCH_EYE = np.array([-0.62, 0.0, -0.40])  # from the couch's place


def couch(m, place, left_hand=None, right_hand=None, legs=LONG_LEGS):
    """One seat to lie on: the head towards -x, the knees up, looking along +z. Its place is 0.80 above
    the floor; seen from there the head is at x -0.74 and the hips at 0.10."""
    top = -0.575  # the back pad's surface
    place = np.asarray(place, dtype=float)
    at = lambda x, dy, z: place + np.array([x, dy, z])  # noqa: E731
    # The shell under the pads.
    shell = [at(-0.56, 0, top - 0.095), *(at(x, 0, z) for x, z in legs)]
    (hip, _), knee, shin, foot = legs
    m.add(cushion(shell[0], shell[1], 0.50, 0.03, 'CabinDark', round_=0.01))
    m.add(cushion(shell[1], shell[2], 0.46, 0.03, 'CabinDark', (-1, 0, 1), 0.01))
    m.add(cushion(shell[3], shell[4], 0.42, 0.03, 'CabinDark', (0.5, 0, 1), 0.01))
    for s in (-1, 1):
        m.add(pipe([at(-0.60, s * 0.255, top - 0.08), at(hip + 0.005, s * 0.255, top - 0.08), at(knee[0] + 0.005, s * 0.235, knee[1] + 0.02), at(shin[0] + 0.01, s * 0.215, shin[1] + 0.02), at(foot[0] + 0.02, s * 0.205, foot[1] + 0.01)], 0.013, 'Metal', 0.06, 12))
    # Back, in five pads with side bolsters.
    for i in range(5):
        x0 = -0.52 + 0.125 * i
        m.add(cushion(at(x0, 0, top - 0.065), at(x0 + 0.118, 0, top - 0.065), 0.34, 0.065, 'CabinSeat'))
        for s in (-1, 1):
            m.add(cushion(at(x0, s * 0.205, top - 0.06), at(x0 + 0.118, s * 0.205, top - 0.06), 0.075, 0.085, 'CabinSeat2', (0, -0.35 * s, 1), 0.018))
    # Head rest.
    m.add(cushion(at(-0.78, 0, top - 0.07), at(-0.555, 0, top - 0.07), 0.36, 0.03, 'CabinDark', round_=0.01))
    m.add(cushion(at(-0.765, 0, top - 0.04), at(-0.57, 0, top - 0.04), 0.22, 0.05, 'CabinSeat'))
    for s in (-1, 1):
        m.add(cushion(at(-0.765, s * 0.145, top - 0.04), at(-0.57, s * 0.145, top - 0.04), 0.06, 0.12, 'CabinSeat2', (0, -0.25 * s, 1), 0.018))
    # Seat and legs.
    for t0, t1 in ((0.04, 0.48), (0.52, 0.97)):
        a, b = shell[1] + np.array([-0.02, 0, 0.03]), shell[2] + np.array([-0.02, 0, 0.03])
        m.add(cushion(a + (b - a) * t0, a + (b - a) * t1, 0.40, 0.055, 'CabinSeat', (-1, 0, 1)))
    a, b = shell[3] + np.array([0.01, 0, 0.03]), shell[4] + np.array([0.0, 0, 0.03])
    for s in (-1, 1):
        for t0, t1 in ((0.05, 0.47), (0.51, 0.93)):
            o = np.array([0, s * 0.10, 0])
            m.add(cushion(a + (b - a) * t0 + o, a + (b - a) * t1 + o, 0.16, 0.045, 'CabinSeat', (0.5, 0, 1)))
    m.add(cushion(at(foot[0], 0, foot[1] - 0.015), at(foot[0] + 0.06, 0, foot[1] + 0.145), 0.40, 0.02, 'CabinDark', (-1, 0, 0.4), 0.006))  # foot plate
    for s in (-1, 1):
        m.add(strap([at(foot[0] + dx, s * 0.10 + dy, foot[1] + dz) for dx, dy, dz in ((0.015, -0.06, 0.075), (-0.045, -0.05, 0.11), (-0.045, 0.05, 0.11), (0.015, 0.06, 0.075))], 0.035, (0.4, 0, 1)))
    # Belts, lying on the empty seat, and their buckle.
    buckle = at(-0.02, 0.0, top + 0.012)
    for s in (-1, 1):
        m.add(strap([at(-0.55, s * 0.075, top - 0.02), at(-0.50, s * 0.085, top + 0.008), at(-0.25, s * 0.075, top + 0.008), buckle + np.array([-0.03, s * 0.015, 0.0])], 0.042, (0, 1, 0)))
        m.add(kit.box(at(-0.30, s * 0.077, top + 0.014), (0.045, 0.054, 0.008), 'Metal', 0.002))
        m.add(strap([at(0.02, s * 0.245, top - 0.03), at(0.02, s * 0.20, top + 0.03), at(0.01, s * 0.10, top + 0.012), buckle + np.array([0.0, s * 0.03, 0.0])], 0.042, (1, 0, 0)))
    m.add(strap([at(0.17, 0.0, top + 0.07), at(0.09, 0.0, top + 0.02), buckle + np.array([0.03, 0.0, 0.0])], 0.036, (0, 1, 0)))
    m.add(cylinder(buckle - np.array([0, 0, 0.006]), buckle + np.array([0, 0, 0.016]), 0.032, 'Metal', 24, 0.003))
    m.add(cylinder(buckle + np.array([0, 0, 0.016]), buckle + np.array([0, 0, 0.021]), 0.020, 'CabinRed', 20, 0.002))
    # Arm rests with the hand controllers.
    for s, kind in ((1, left_hand), (-1, right_hand)):
        m.add(cushion(at(-0.28, s * 0.300, -0.455), at(0.055, s * 0.300, -0.455), 0.070, 0.028, 'CabinSeat2', round_=0.012))
        m.add(cushion(at(-0.30, s * 0.300, -0.472), at(0.15, s * 0.300, -0.472), 0.050, 0.018, 'CabinDark', round_=0.005))
        for x in (-0.24, 0.02):
            m.add(cylinder(at(x, s * 0.300, -0.47), at(x, s * 0.262, top - 0.08), 0.011, 'Metal', 12))
        if not kind:
            continue
        base = at(0.115, s * 0.300, -0.455)
        hand_controller(m, base, kind)
    # Struts that give way in a hard landing.
    for x, dx in ((-0.46, -0.10), (0.06, 0.12)):
        for s in (-1, 1):
            foot = at(x + dx, s * 0.235, -0.79)
            m.add(cylinder(at(x, s * 0.20, top - 0.10), foot, 0.016, 'Metal', 14))
            m.add(turned([(0.034, 0.0), (0.034, 0.006), (0.0, 0.006)], foot, (0, 0, 1), 'Metal', 16))


def hand_controller(m, base, kind):
    """Stands on its base along +z. 'turn': a pistol grip that turns the craft; 'push': a T handle that shifts it."""
    m.add(kit.box(base + np.array([0, 0, 0.018]), (0.085, 0.075, 0.045), 'CabinDark', 0.010))
    m.add(turned([(0.026, 0.0), (0.022, 0.010), (0.013, 0.018), (0.013, 0.026)], base + np.array([0, 0, 0.040]), (0, 0, 1), 'Rubber', 18))
    if kind == 'turn':  # a pistol grip with a trigger and a thumb switch
        m.add(sweep([base + np.array(p) for p in ((0, 0, 0.055), (0, 0, 0.085), (-0.006, 0, 0.125), (-0.012, 0, 0.160), (-0.016, 0, 0.178))], [0.013, 0.019, 0.021, 0.020, 0.013], 'CabinDark', 14))
        m.add(cylinder(base + np.array([-0.016, 0, 0.176]), base + np.array([-0.019, 0, 0.187]), 0.007, 'CabinRed', 12, 0.001))
        m.add(kit.box(base + np.array([0.020, 0, 0.140]), (0.012, 0.013, 0.028), 'Metal', 0.003))
    else:  # a T handle that is pushed and pulled
        m.add(cylinder(base + np.array([0, 0, 0.055]), base + np.array([0, 0, 0.110]), 0.009, 'Metal', 14))
        m.add(cylinder(base + np.array([0, -0.042, 0.118]), base + np.array([0, 0.042, 0.118]), 0.015, 'CabinDark', 16, 0.005))


# --- Instrument panels --------------------------------------------------------------------------------


class Section:
    """One flat piece of a panel: x to the right, y up, z to the crew. Kinds of items: toggle, guarded,
    knob, key, button, lamp (state: its slot) and gauge (state: where its needle points, rad)."""

    def __init__(self, frame, width, height, depth=0.126):
        self.m, self.o = frame
        self.w, self.h, self.depth = width, height, depth
        self.screens, self.items, self.boxes = [], [], []
        self.corner = (0.0, 0.0)  # its place in the picture of the lettering (m), see arrange
        self.flat = False  # lies beside the seat: the names stand on the near side, where the switches don't hide them
        self.steep = False  # seen from high above: the lamps' names stand over them, for the same reason

    def at(self, x, y, z=0.0):
        return self.o + self.m @ np.array([x, y, z])

    def screen(self, slot, x, y, width, height=None):
        self.screens.append((slot, x, y, width, 0.75 * width if height is None else height))
        return self

    def add(self, kind, x, y, label='', state=None):
        self.items.append((kind, x, y, label, state))
        return self

    def row(self, kind, labels, x, y, step, down=False):
        """Items side by side (or one below the other), centred on x (starting at y)."""
        labels = labels.split(',')
        for i, label in enumerate(labels):
            if label:
                self.add(kind, *((x, y - step * i) if down else (x + step * (i - 0.5 * (len(labels) - 1)), y)), label)
        return self

    def box(self, x0, y0, x1, y1):
        """A line round a group."""
        self.boxes.append((x0, y0, x1, y1))
        return self


def arrange(sections, widest=1.66):
    """Puts the sections side by side in one picture; returns its size (m)."""
    x = y = high = wide = 0.0
    for s in sections:
        if x > 0.0 and x + s.w > widest + 1e-6:
            x, y, high = 0.0, y + high, 0.0
        s.corner = (x, y)
        x, high = x + s.w, max(high, s.h)
        wide = max(wide, x)
    return wide, y + high


def wings(centre, widths, height, tilt, wing, forward=(0.0, 0.0, 1.0), above=(-1.0, 0.0, 0.0), depth=0.126):
    """Three sections, the outer two turned to the crew. tilt: how far the top leans away (rad)."""
    up = np.asarray(above, dtype=float) * math.cos(tilt) + np.asarray(forward, dtype=float) * math.sin(tilt)
    right = np.cross(forward, above)
    centre, sections = np.asarray(centre, dtype=float), []
    for side, width in zip((-1, 0, 1), widths):
        out = np.cross(right, up)
        x = right * math.cos(wing * side) + out * math.sin(wing * abs(side)) * side
        hinge = centre + right * side * 0.5 * widths[1]
        sections.append(Section((np.column_stack([x, up, np.cross(x, up)]), hinge + x * side * (0.5 * width + 0.004) if side else centre), width, height, depth))
    return sections


def standard_switches(section, left, names, knobs, guarded=None, keys='MAP,NAV,SYS,ENG,COM,LOG'):
    """The rows round a screen of 0.30 m (left: the middle of the group): keys above it, eight switches
    below, then six more with two knobs."""
    names, knobs = names.split(','), knobs.split(',')
    section.box(left - 0.176, -0.150, left + 0.176, -0.097).box(left - 0.176, -0.212, left + 0.176, -0.1545).box(left - 0.142, 0.169, left + 0.142, 0.206)
    section.row('toggle', ','.join(names[:8]), left, -0.128, 0.042)
    rest = iter(names[8:])
    for i in range(6):
        x = left + 0.056 * (i - 2.5)
        if i in (1, 4):
            section.add('knob', x, -0.185, knobs[i // 3])
        elif guarded and i in (0, 5):
            section.add('guarded', x, -0.185, guarded.split(',')[i // 5])
        else:
            section.add('toggle', x, -0.185, next(rest))
    section.row('key', keys, left, 0.181, 0.044)


def build_panel(m, sections):
    """The boxes, faces, screens and everything that stands on them."""
    wide, high = arrange(sections)
    for s in sections:
        f, at = s.m, s.at
        place = lambda p, f=s.m, o=s.o: p.moved(f, o)  # noqa: E731
        uv = lambda x, y, s=s: ((s.corner[0] + 0.5 * s.w + x) / wide, 1.0 - (s.corner[1] + 0.5 * s.h - y) / high)  # noqa: E731
        m.add(place(kit.box((0, 0, -0.007 - 0.5 * s.depth), (s.w, s.h, s.depth), 'CabinDark', 0.012)))
        # The face: one quad with the lettering.
        w, h = 0.5 * s.w - 0.006, 0.5 * s.h - 0.006
        corners = [(-w, -h), (w, -h), (w, h), (-w, h)]
        m.add(place(Piece([(x, y, 0.0) for x, y in corners], [(0, 1, 2, 3)], [[uv(x, y) for x, y in corners]], 'PanelFace', False).looking((0, 0, 1))))
        bigger = [(-w - 0.006, -h - 0.006), (w + 0.006, -h - 0.006), (w + 0.006, h + 0.006), (-w - 0.006, h + 0.006)]
        m.add(place(rim(bigger, corners, -0.01, 0.006, 'CabinDark', 0.002)))
        for x in (-1, 1):
            for y in (-1, 1):
                m.add(hex_bolt(at(x * (w - 0.010), y * (h - 0.010), 0.0), f[:, 2], 0.005, 0.003))
        for slot, cx, cy, width, height in s.screens:  # deep in their bezels
            sx, sy = 0.5 * width, 0.5 * height
            m.add(place(rim(rounded(width + 0.044, height + 0.040, 0.014, 4), rounded(width, height, 0.004, 4), 0.0, 0.016, 'CabinDark', 0.004)).moved(None, f @ np.array([cx, cy, 0.0])))
            quad = [(cx - sx, cy - sy), (cx + sx, cy - sy), (cx + sx, cy + sy), (cx - sx, cy + sy)]
            m.add(place(Piece([(x, y, 0.004) for x, y in quad], [(0, 1, 2, 3)], [[(0, 0), (1, 0), (1, 1), (0, 1)]], slot, False).looking((0, 0, 1))))
        for kind, x, y, _, state in s.items:
            if kind in ('toggle', 'guarded'):
                tip = 0.011 if (int(x * 1000) + int(y * 1000)) % 3 else -0.011
                m.add(cylinder(at(x, y, 0.0), at(x, y, 0.005), 0.0085, 'Metal', 12))
                m.add(cylinder(at(x, y, 0.004), at(x, y + tip, 0.026), 0.0030, 'Metal', 10, 0.0, 0.0046))
                if kind == 'guarded':
                    m.add(place(kit.box((x, y, 0.018), (0.028, 0.032, 0.034), 'CabinRed', 0.004)))
                else:
                    for e in (-1, 1):  # bars that keep a glove off the next switch
                        m.add(pipe([at(x + e * 0.019, y - 0.016, 0.0), at(x + e * 0.019, y - 0.016, 0.020), at(x + e * 0.019, y + 0.016, 0.020), at(x + e * 0.019, y + 0.016, 0.0)], 0.0017, 'Metal', 0.007, 6))
            elif kind == 'knob':
                m.add(turned(kit.chamfered([(0.0165, 0.0), (0.0165, 0.004), (0.0125, 0.006), (0.0115, 0.020), (0.0, 0.020)], 0.0012), at(x, y, 0.0), f[:, 2], 'CabinDark', 20))
                m.add(place(kit.box((x, y + 0.005, 0.0203), (0.0022, 0.012, 0.0012), 'White', 0.0003)))
            elif kind == 'key':
                m.add(place(kit.box((x, y, 0.004), (0.032, 0.014, 0.010), 'CabinKey', 0.002)))
            elif kind == 'button':
                m.add(place(kit.box((x, y, 0.004), (0.015, 0.015, 0.010), 'CabinKey', 0.002)))
            elif kind == 'lamp':
                m.add(place(kit.box((x, y, 0.003), (0.056, 0.022, 0.009), state or 'LampOff', 0.0015)))
            elif kind == 'gauge':
                m.add(turned([(0.041, 0.0), (0.041, 0.008), (0.037, 0.010), (0.035, 0.004)], at(x, y, 0.0), f[:, 2], 'CabinDark', 32))
                a = 1.8 if state is None else state
                m.add(sweep([at(x, y, 0.004), at(x + 0.027 * math.cos(a), y + 0.027 * math.sin(a), 0.004)], [0.0022, 0.0008], 'CabinYellow', 6))
                m.add(cylinder(at(x, y, 0.002), at(x, y, 0.0065), 0.005, 'CabinDark', 12))


def glare_shield(m, sections):
    """A lip along the top edge, with lamps under it that light the panel."""
    for s in sections:
        m.add(kit.box((0, 0.5 * s.h + 0.004, 0.030), (s.w, 0.010, 0.085), 'CabinDark', 0.003).moved(s.m, s.o))
        m.add(kit.box((0, 0.5 * s.h - 0.004, 0.066), (s.w - 0.06, 0.006, 0.008), 'LampPanel', 0.001).moved(s.m, s.o))


def abort_handle(m, section, x, y):
    f, p = section.m, section.at(x, y)
    m.add(turned([(0.026, 0.0), (0.026, 0.010), (0.013, 0.016), (0.013, 0.040)], p, f[:, 2], 'CabinYellow', 20))
    grip = p + f[:, 2] * 0.050
    m.add(cylinder(grip - f[:, 1] * 0.034, grip + f[:, 1] * 0.034, 0.013, 'CabinRed', 16, 0.004))


# --- Loose things -------------------------------------------------------------------------------------


def checklist(m, frame, slot='White'):
    """A book of cards on rings, held by a clip."""
    f, o = frame
    for i in range(5):
        m.add(kit.box((0.0015 * (i % 2), -0.001 * i, 0.004 + 0.0022 * i), (0.105, 0.150, 0.0014), slot, 0.0004).moved(f, o))
    for y, wide, high, ink in [(0.040, 0.088, 0.013, 'CabinBlue')] + [(0.021 - 0.011 * i, (0.078, 0.066, 0.080, 0.052, 0.072, 0.080, 0.044)[i], 0.0034, 'CabinDark') for i in range(7)]:
        m.add(kit.box((-0.044 + 0.5 * wide, y - 0.004, 0.0137), (wide, high, 0.0006), ink, 0.0).moved(f, o))  # the top card's lines
    for x in (-0.03, 0.03):
        m.add(ring(0.010, 0.0012, 0.0, 'Metal', 16, 6).moved(f @ kit.rotation((0, 0, 1), (1, 0, 0)), o + f @ np.array([x, 0.076, 0.008])))
    m.add(kit.box((0, 0.062, 0.019), (0.05, 0.016, 0.006), 'Metal', 0.002).moved(f, o))


def soft_bag(m, centre, size, turn=0.0, slot='CabinFabric', square=0.45):
    """A full stowage bag: a box with soft corners, and two straps round its longest side. turn: an angle, or its axes."""
    half, f = 0.5 * np.asarray(size, dtype=float), rot_z(turn) if np.isscalar(turn) else np.asarray(turn)
    body = ellipsoid((0, 0, 0), (1, 1, 1), slot, 36, 20)
    soft = lambda q: np.sign(q) * np.abs(q) ** square  # noqa: E731
    flat = np.hypot(body.v[:, 0], body.v[:, 1])
    ring_ = np.divide(body.v[:, :2], flat[:, None], out=np.zeros((len(flat), 2)), where=flat[:, None] > 1e-6)
    shape = np.column_stack([soft(ring_) * soft(flat)[:, None], soft(body.v[:, 2])])
    crease = 1.0 - 0.022 * np.sin(9.0 * shape[:, 0] + 4.0 * shape[:, 2]) * np.cos(7.0 * shape[:, 1] - 3.0 * shape[:, 2])
    body.v = shape * half * crease[:, None]
    m.add(body.moved(f, centre))
    k = int(np.argmax(half[:2]))  # the straps stand across this axis
    other = 1 - k
    thick, wide = 0.0035, 0.014
    for at in (-0.45, 0.45):
        shrink = (1.0 - abs(at) ** (2.0 / square)) ** (0.5 * square)
        v, n = [], 40
        for grow in (0.0, thick):
            for x in (-wide, wide):
                for i in range(n):
                    a = TAU * i / n
                    p = np.zeros(3)
                    p[k], p[other], p[2] = at * half[k] + x, (half[other] * shrink * 1.02 + grow) * soft(math.cos(a)), (half[2] * 1.02 + grow) * soft(math.sin(a))
                    v.append(p)
        faces = []
        for i in range(n):
            q = (i + 1) % n
            faces += [(2 * n + i, 2 * n + q, 3 * n + q, 3 * n + i), (i, q, 2 * n + q, 2 * n + i), (n + i, n + q, 3 * n + q, 3 * n + i)]
        m.add(Piece(v, faces, None, 'CabinSeat2', True, axis=tuple(np.eye(3)[k])).moved(f, centre))


def extinguisher(m, base, along):
    m.add(turned(kit.chamfered([(0.0, 0.0), (0.048, 0.0), (0.048, 0.25), (0.020, 0.285), (0.020, 0.31), (0.0, 0.31)], 0.012), base, along, 'CabinRed', 28))


def torch(m, base, along):
    m.add(turned([(0.0, 0.0), (0.016, 0.0), (0.016, 0.14), (0.026, 0.17), (0.026, 0.20), (0.0, 0.195)], base, along, 'CabinYellow', 20))


def air_hoses(m, frame, ends, lean):
    """A blue and a red hose from a box on the wall to a seat."""
    f, o = frame
    m.add(kit.box((0, 0, 0.03), (0.16, 0.12, 0.05), 'CabinDark', 0.01).moved(f, o))
    for k, dx in enumerate((-0.04, 0.04)):
        a, end = o + f @ np.array([dx, 0, 0.05]), np.asarray(ends[k], dtype=float)
        path = kit.fillet([a, a + f[:, 2] * 0.09, end + np.asarray(lean), end], 0.08, 8)
        m.add(sweep(path, 0.017, ('CabinBlue', 'CabinRed')[k], 14))
        m.add(turned([(0.024, 0.0), (0.024, 0.022), (0.018, 0.028)], a, f[:, 2], 'Metal', 18))
