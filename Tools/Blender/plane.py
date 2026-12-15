# The first plane parts, and the FC-1 prototype put together from them (built by build_parts.py).
#
# Modelled like the cockpit: x forward, y left, z up, with the pilot's eye at 0, 0, 0. to_part turns
# that into part space, where a plane's nose is +z and its belly +x (docs/PLANES.md).
#
# Everything on the left side has a twin on the right (mirrored), and everything with wings on it is
# a Surface: a root, a tip and a section, cut into the fixed part and the parts that move.

import math

import numpy as np

import kit
from cockpit import AXIS, fighter_cockpit, fighter_hull, grid, smooth, stations, to_part
from kit import TAU, Model, Piece, cylinder, ellipsoid, fillet, hex_bolt, ring, sweep, turned

AFT = np.array([-1.0, 0.0, 0.0])
GROUND = -2.55  # where the wheels stand, below the eye


def mirrored(m):
    """The same for the other side."""
    out = Model()
    for p in m.pieces:
        q = p.moved(np.diag([1.0, -1.0, 1.0]))
        q.f = [tuple(reversed(f)) for f in q.f]
        if q.uv is not None:
            q.uv = [list(reversed(c)) for c in q.uv]
        out.add(q)
    return out


def both(m, part):
    m.add(part, mirrored(part))


def tube(rows, slot, caps=(False, False), smooth_=True):
    """A skin over closed rings of points, with or without lids."""
    n = len(rows[0])
    f = [(j * n + i, j * n + (i + 1) % n, (j + 1) * n + (i + 1) % n, (j + 1) * n + i) for j in range(len(rows) - 1) for i in range(n)]
    if caps[0]:
        f.append(tuple(range(n)))
    if caps[1]:
        f.append(tuple(range((len(rows) - 1) * n, len(rows) * n)))
    return Piece([p for row in rows for p in row], f, None, slot, smooth_, axis=(1.0, 0.0, 0.0))


# --- Wings and tails ----------------------------------------------------------------------------------


def section(q):
    """Half the thickness of the section at this part of its chord, 1 at its thickest."""
    return (0.2969 * np.sqrt(q) - 0.1260 * q - 0.3516 * q ** 2 + 0.2843 * q ** 3 - 0.1036 * q ** 4) / 0.10003


class Surface:
    """Anything that makes lift. root, tip: where its leading edge starts and ends (m); then the chords
    (m), and how thick it is there (part of the chord)."""

    def __init__(self, root, tip, root_chord, tip_chord, thick=(0.05, 0.04)):
        self.root, self.tip = np.asarray(root, dtype=float), np.asarray(tip, dtype=float)
        self.chords, self.thick = (root_chord, tip_chord), thick
        along = (self.tip - self.root) * (0.0, 1.0, 1.0)
        self.span = float(np.linalg.norm(along))
        self.along = along / self.span
        self.normal = np.cross((1.0, 0.0, 0.0), self.along)

    def chord(self, u):
        return self.chords[0] + (self.chords[1] - self.chords[0]) * u

    def at(self, u, q, side=0.0):
        """u from root to tip, q from the leading to the trailing edge, side: 1 its upper skin, -1 its lower."""
        c = self.chord(u)
        half = 0.5 * (self.thick[0] + (self.thick[1] - self.thick[0]) * u) * c * float(section(q))
        return self.root + (self.tip - self.root) * u + AFT * q * c + self.normal * side * half

    def area(self):
        return 0.5 * sum(self.chords) * self.span

    def panel(self, u0, u1, q0, q1, slot='Skin', turn=0.0, hinge=None, across=14, spans=6):
        """One piece of it. turn: its trailing edge goes down by this (rad), round a hinge at q = hinge."""
        qs = [q0 + (q1 - q0) * 0.5 * (1.0 - math.cos(math.pi * i / across)) for i in range(across + 1)]
        us = np.linspace(u0, u1, spans + 1)
        w = across + 1
        v = [self.at(u, q, side) for side in (1.0, -1.0) for u in us for q in qs]
        f, low = [], w * (spans + 1)
        for j in range(spans):
            for i in range(across):
                a = j * w + i
                f += [(a, a + 1, a + w + 1, a + w), (low + a, low + a + w, low + a + w + 1, low + a + 1)]
            for i in (0, across):
                a = j * w + i
                f.append((a, a + w, low + a + w, low + a))
        for j in (0, spans):
            f += [(j * w + i, j * w + i + 1, low + j * w + i + 1, low + j * w + i) for i in range(across)]
        v = np.array(v)
        if turn:
            hinge = q0 if hinge is None else hinge
            a, b = self.at(u0, hinge), self.at(u1, hinge)
            axis = (b - a) / np.linalg.norm(b - a)
            # Down for the trailing edge, whichever way the span runs.
            r = v - a
            v = a + r * math.cos(turn) + np.cross(axis, r) * math.sin(turn) + np.outer(r @ axis, axis) * (1.0 - math.cos(turn))
        return Piece(v, f, None, slot)

    def seam(self, points, side, slot='SkinSeam'):
        """A joint between two skins, through (u, q) points."""
        path = [self.at(*(np.asarray(a) + (np.asarray(b) - np.asarray(a)) * t), side) for a, b in zip(points, points[1:]) for t in np.linspace(0.0, 1.0, 9)]
        return sweep([p for i, p in enumerate(path) if i == 0 or np.linalg.norm(p - path[i - 1]) > 1e-4], 0.0020, slot, 5)


def wing_moving(s, flap=0.0, aileron=0.0, slat=0.0):
    """What moves on a wing: its slat, flap and aileron (rad)."""
    gap, front, back = 0.012 / s.span, 0.125, 0.765
    return dict(slat=s.panel(0.135, 0.965, 0.0, front - 0.004, turn=-slat, hinge=front), flap=s.panel(0.075, 0.52, back, 1.0, turn=flap),
                aileron=s.panel(0.52 + gap, 0.90, back, 1.0, turn=aileron))


def wing(s, flap=0.0, aileron=0.0, slat=0.0, moving=True):
    """A wing with slats, flap and aileron. s: the Surface of the left one."""
    m, gap = Model(), 0.012 / s.span
    front, back = 0.125, 0.765
    m.add(s.panel(0.0, 1.0, front, back - 0.004))
    m.add(s.panel(0.0, 0.135 - gap, 0.0, front))  # fixed beside the body
    m.add(s.panel(0.0, 0.075 - gap, back, 1.0), s.panel(0.90 + gap, 1.0, back, 1.0))
    m.add(s.panel(0.965 + gap, 1.0, 0.0, front))
    if moving:
        m.add(*wing_moving(s, flap, aileron, slat).values())
    for side in (1.0, -1.0):
        m.add(s.seam([(0.04, 0.30), (0.97, 0.30)], side), s.seam([(0.04, 0.56), (0.97, 0.56)], side))
        for u in (0.28, 0.52, 0.76):
            m.add(s.seam([(u, front + 0.01), (u, back - 0.01)], side))
    for u in (0.16, 0.40, 0.64, 0.82):  # the jacks of flap and aileron, in their housings below
        a, b = s.at(u, 0.60, -1.0), s.at(u, 0.86, -1.0)
        m.add(sweep([a + (b - a) * t - s.normal * 0.034 * math.sin(math.pi * t) ** 0.6 for t in np.linspace(0.0, 1.0, 9)], [0.004 + 0.026 * math.sin(math.pi * t) ** 0.6 for t in np.linspace(0.0, 1.0, 9)], 'Skin', 12))
    # A slim body at the tip, with the light that says which side this is, and wicks that let static off.
    o = s.at(1.0, 0.0) + (0.28, 0.035, 0.0)
    length = s.chord(1.0) + 0.50
    m.add(turned([(0.0, 0.0), (0.018, 0.03), (0.036, 0.13), (0.045, 0.28), (0.045, length - 0.35), (0.030, length - 0.06), (0.0, length)], o, AFT, 'SkinAccent', 24))
    for u in (0.60, 0.72, 0.84):
        p = s.at(u, 1.0)
        m.add(cylinder(p + (0.01, 0, 0), p + AFT * 0.11, 0.0022, 'CabinDark', 6))
    return m


def tip_light(s, slot):
    return ellipsoid(s.at(1.0, 0.0) + (-0.02, 0.078, 0.0), (0.060, 0.016, 0.018), slot, 20, 12)


def tailplane(s, turn=0.0):
    """A tail that turns as a whole, on its pin."""
    m = Model()
    m.add(s.panel(0.0, 1.0, 0.0, 1.0, turn=turn, hinge=0.55, across=22))
    for side in (1.0, -1.0):
        m.add(s.seam([(0.06, 0.12), (0.97, 0.12)], side), s.seam([(0.06, 0.74), (0.97, 0.74)], side)) if not turn else None
    p = s.at(0.0, 0.55)
    m.add(cylinder(p - s.along * 0.16, p + s.along * 0.02, 0.055, 'Metal', 24, 0.004))
    return m


def rudder_panel(s, rudder=0.0):
    return s.panel(0.10, 0.80, 0.725, 1.0, turn=rudder)


def fin(s, rudder=0.0, moving=True):
    """An upright tail with a rudder, a painted tip and a glowing strip for flying in formation."""
    m, gap = Model(), 0.012 / s.span
    back = 0.725
    m.add(s.panel(0.0, 0.86, 0.0, back - 0.005), s.panel(0.86, 1.0, 0.0, back - 0.005, 'SkinAccent', spans=2))
    m.add(s.panel(0.0, 0.10 - gap, back, 1.0), s.panel(0.80 + gap, 0.86, back, 1.0, spans=1), s.panel(0.86, 1.0, back, 1.0, 'SkinAccent', spans=2))
    if moving:
        m.add(rudder_panel(s, rudder))
    for side in (1.0, -1.0):
        m.add(s.seam([(0.05, 0.16), (0.86, 0.16)], side), s.seam([(0.30, 0.17), (0.30, back - 0.02)], side), s.seam([(0.58, 0.17), (0.58, back - 0.02)], side))
        strip = [s.at(u, q, side) + s.normal * side * 0.002 for u, q in ((0.36, 0.30), (0.36, 0.335), (0.52, 0.335), (0.52, 0.30))]
        m.add(Piece(strip, [(0, 1, 2, 3)], None, 'LampStrip', False).looking(s.normal * side))
    m.add(ellipsoid(s.at(0.90, 1.0) + AFT * 0.01, (0.030, 0.012, 0.018), 'LampWhite', 14, 8))
    return m


# --- The body -----------------------------------------------------------------------------------------

JOINT, TAIL = -2.4, -8.55  # where the cockpit's hull ends, and where the jet pipe comes out
body_side = smooth([(TAIL, 0.585), (-7.6, 0.655), (-6.5, 0.735), (-5.0, 0.775), (-3.4, 0.755), (JOINT, 0.70)])
body_up = smooth([(TAIL, 0.585), (-7.6, 0.625), (-6.2, 0.69), (-4.6, 0.775), (-3.3, 0.828), (JOINT, 0.82)])
body_down = smooth([(TAIL, 0.585), (-7.0, 0.69), (-5.5, 0.76), (-3.5, 0.79), (JOINT, 0.78)])

# The trunks on either side, from the intakes back to the tail: middle, half width, its height and half
# height, and how square it is.
LIP = -1.05
trunk_y = smooth([(-9.05, 0.665), (-8.5, 0.63), (-7.8, 0.56), (-6.8, 0.615), (-5.5, 0.745), (-4.0, 0.860), (-2.4, 0.930), (LIP, 0.930)])
trunk_a = smooth([(-9.05, 0.045), (-8.5, 0.110), (-7.8, 0.235), (-6.8, 0.400), (-5.5, 0.440), (-4.0, 0.360), (-2.4, 0.270), (LIP, 0.230)])
trunk_z = smooth([(-9.05, -0.755), (-8.5, -0.760), (-7.8, -0.775), (-6.8, -0.800), (-5.5, -0.835), (-4.0, -0.855), (LIP, -0.855)])
trunk_b = smooth([(-9.05, 0.050), (-8.5, 0.115), (-7.8, 0.225), (-6.8, 0.350), (-5.5, 0.395), (-4.0, 0.415), (-2.4, 0.405), (LIP, 0.385)])
trunk_n = smooth([(-9.05, 2.4), (-6.8, 2.8), (-4.0, 3.6), (LIP, 4.6)])


def body_row(x, count=72, grow=0.0):
    return [(x, (body_side(x) + grow) * math.sin(a), AXIS + ((body_up(x) if math.cos(a) > 0.0 else body_down(x)) + grow) * math.cos(a)) for a in np.linspace(0.0, TAU, count + 1)[:-1]]


def body_at(x, a, grow=0.0):
    return np.array([x, (body_side(x) + grow) * math.sin(a), AXIS + ((body_up(x) if math.cos(a) > 0.0 else body_down(x)) + grow) * math.cos(a)])


def trunk_point(x, a, shrink=0.0):
    """On the left trunk: a = 0 outwards, then up. Its mouth is raked: the top and the inner side lead."""
    n, c, s = trunk_n(x), math.cos(a), math.sin(a)
    r = (abs(c) ** n + abs(s) ** n) ** (-1.0 / n)
    y, z = (trunk_a(x) - shrink) * r * c, (trunk_b(x) - shrink) * r * s
    lean = min(max((x + 2.1) / (LIP + 2.1), 0.0), 1.0) ** 1.5
    return np.array([x + lean * (0.42 * z - 0.45 * y), trunk_y(x) + y, trunk_z(x) + z])


def trunk(count=64):
    """The left trunk with its intake."""
    m = Model()
    angles = np.linspace(0.0, TAU, count + 1)[:-1]
    xs = stations(LIP, -2.4, 10) + [-2.4 - (9.05 - 2.4) * i / 40 for i in range(1, 41)]
    outer = [[trunk_point(x, a) for a in angles] for x in xs]
    m.add(tube(outer, 'Skin', (False, True)))
    lip = [[trunk_point(LIP, a, s) + (d, 0, 0) for a in angles] for s, d in ((0.0, 0.0), (0.006, 0.010), (0.014, 0.010), (0.022, 0.0))]
    m.add(tube(lip, 'SkinDark'))
    # The duct: light for the first metre, then dark, bending towards the engine.
    duct = [[trunk_point(x, a, 0.022 + 0.05 * t) - (0, 0.30 * t * t, 0) for a in angles] for t, x in ((t, LIP - 2.1 * t) for t in np.linspace(0.0, 1.0, 13))]
    for rows, slot in ((duct[:7], 'White'), (duct[6:], 'CabinDark')):
        p = tube(rows, slot, (False, slot != 'White'))
        p.inside = True
        m.add(p)
    # The plate that keeps the slow air along the body out of the intake.
    edge = [(-0.62, -0.52), (-0.50, -0.60), (-0.78, -1.14), (-0.95, -1.22), (-2.30, -1.22), (-2.30, -0.50)]
    plate = [(x, y, z) for y in (0.672, 0.690) for x, z in edge]
    k = len(edge)
    m.add(Piece(plate, [tuple(range(k)), tuple(range(2 * k - 1, k - 1, -1))] + [(i, (i + 1) % k, k + (i + 1) % k, k + i) for i in range(k)], None, 'Skin', False))
    for x in (-2.45, -3.6, -4.9, -6.2, -7.4):  # joints
        path = [trunk_point(x, a) for a in angles]
        m.add(sweep([p for p in path], 0.0022, 'SkinSeam', 5, closed=True))
    for i in range(5):  # slots that let the air out again
        p = trunk_point(-2.75 - 0.075 * i, 0.5 * math.pi)
        m.add(kit.box(p + (0, 0, 0.001), (0.035, 0.26, 0.006), 'CabinDark', 0.002))
    return m


def strake():
    """The sharp edge that runs from the wing forward along the cockpit: at steep angles its eddies hold the wing up."""
    m = Model()
    edge = smooth([(-3.30, 1.66), (-2.75, 1.335), (-2.0, 1.085), (-1.1, 0.83), (-0.5, 0.645), (-0.12, 0.50)])
    rows, n = [], 9
    for x in stations(-0.12, -3.30, 26):
        half, y1 = 0.052 * min((-0.12 - x) / 0.7, 1.0), edge(x)
        ys = [0.40 + (y1 - 0.40) * i / n for i in range(n + 1)]
        up = [(x, y, WING_Z + half * (1.0 - (i / n) ** 2.2)) for i, y in enumerate(ys)]
        rows.append(up + [(x, y, 2.0 * WING_Z - z) for x, y, z in reversed(up[:-1])])
    m.add(tube(rows, 'Skin', (True, True)))
    return m


def middle_body():
    """From the cockpit to the engine: tanks inside, intakes at the sides, the wheels' bays below."""
    m = Model()
    xs = [JOINT + (-6.2 - JOINT) * i / 24 for i in range(25)]
    m.add(tube([body_row(x) for x in xs], 'Skin', (True, False)))
    both(m, trunk())
    both(m, strake())
    for x in (-3.6, -4.9, -6.2):
        m.add(sweep([np.array(p) for p in body_row(x)], 0.0022, 'SkinSeam', 5, closed=True))
    for side in (-1, 1):  # seams along the back, and covers
        m.add(sweep([body_at(x, side * 0.34) for x in np.linspace(JOINT, -6.2, 20)], 0.0020, 'SkinSeam', 5))
    spine = [body_at(x, 0.0, -0.012) for x in np.linspace(JOINT - 0.3, -7.4, 24)]  # cables and pipes run in a ridge on the back
    m.add(sweep(spine, [0.02 + 0.075 * math.sin(math.pi * i / 23) ** 0.5 for i in range(24)], 'Skin', 18))
    blade(m, body_at(-3.0, 0.0, 0.055), (0, 0, 1), 0.20, 0.17)
    blade(m, body_at(-3.4, math.pi), (0, 0, -1), 0.17, 0.14)
    blade(m, body_at(-4.1, math.pi), (0, 0, -1), 0.14, 0.10)
    m.add(ellipsoid(body_at(-5.0, 0.0, 0.07), (0.055, 0.030, 0.030), 'LampRed', 18, 10), ellipsoid(body_at(-4.6, math.pi), (0.055, 0.030, 0.030), 'LampRed', 18, 10))
    # The lid over the fuel hose's socket follows the skin.
    for grow, slot, inset in ((0.0015, 'SkinSeam', 0.0), (0.0030, 'SkinDark', 0.004)):
        lid = [[tuple(body_at(x, a, grow)) for a in np.linspace(0.50 + inset, 0.78 - inset, 9)] for x in np.linspace(-3.38 + inset, -3.06 - inset, 5)]
        m.add(grid(lid, slot).looking((0, 0.6, 0.8)))
    return m


def blade(m, o, up, long, high):
    """A small aerial shaped like a fin."""
    up = np.asarray(up, dtype=float)
    side = np.cross((1.0, 0.0, 0.0), up)
    v = [np.asarray(o) + np.array([x, 0, 0]) + up * z + side * y for z, x0, x1, t in ((-0.03, 0.5 * long, -0.5 * long, 0.010), (high, 0.02 * long, -0.42 * long, 0.005)) for x, y in ((x0, 0.0), (0.4 * x0 + 0.6 * x1, t), (x1, 0.0), (0.4 * x0 + 0.6 * x1, -t))]
    m.add(Piece(v, [(0, 1, 2, 3), (7, 6, 5, 4)] + [(i, (i + 1) % 4, 4 + (i + 1) % 4, 4 + i) for i in range(4)], None, 'SkinDark', False))


def tail_body():
    """Round the engine: the body narrows to the jet pipe, between two small keels."""
    m = Model()
    xs = [-6.2 + (TAIL + 6.2) * i / 16 for i in range(17)]
    m.add(tube([body_row(x) for x in xs], 'Skin'))
    inner = tube([[(x, 0.575 * math.sin(a), AXIS + 0.575 * math.cos(a)) for a in np.linspace(0.0, TAU, 73)[:-1]] for x in (TAIL, TAIL + 0.5)], 'CabinDark')
    inner.inside = True
    m.add(inner)
    m.add(turned([(0.585, 0.0), (0.600, 0.03), (0.592, 0.30), (0.585, 0.30)], (TAIL + 0.28, 0, AXIS), AFT, 'Metal', 72))  # bare metal where it gets hot
    m.add(sweep([np.array(p) for p in body_row(-7.4)], 0.0022, 'SkinSeam', 5, closed=True))
    for side in (-1, 1):
        s = Surface((-6.55, 0.40 * side, -1.27), (-6.95, 0.62 * side, -1.62), 1.25, 0.72, (0.035, 0.035))
        m.add(s.panel(0.0, 1.0, 0.0, 1.0))
    # The hook for short landings, folded up under the tail.
    m.add(sweep([(-6.9, 0.0, AXIS - 0.70), (-8.55, 0.0, AXIS - 0.66), (-8.72, 0.0, AXIS - 0.68)], 0.020, 'Metal', 12), kit.box((-8.75, 0.0, AXIS - 0.70), (0.10, 0.085, 0.045), 'CabinDark', 0.010))
    for i in range(8):
        m.add(sweep([(-7.02 - 0.2 * i, 0.0, AXIS - 0.6970 + 0.0048 * i), (-7.12 - 0.2 * i, 0.0, AXIS - 0.6946 + 0.0048 * i)], 0.0212, 'White', 12))
    return m


# --- The jet ------------------------------------------------------------------------------------------

JET_LENGTH = 4.0  # from the fan to where the nozzle's petals start


def nozzle(m, o, opening=0.6, count=18):
    """Petals that open and close: wide with the afterburner, narrow without. o: middle of the pipe's end."""
    exit_, throat = 0.335 + 0.10 * opening, 0.285 + 0.085 * opening

    def petals(r0, r1, x0, x1, thick, slot, phase, width):
        for i in range(count):
            a, w = TAU * (i + phase) / count, width * math.pi / count
            v = []
            for lift in (0.0, thick):
                for x, r in ((x0, r0), (x1, r1)):
                    for k in (-1.0, 0.0, 1.0):
                        rr = (r + lift) / (1.0 if k == 0.0 else 1.0 / math.cos(w) * 0.5 + 0.5)
                        v.append(o + np.array([-x, rr * math.sin(a + k * w), rr * math.cos(a + k * w)]))
            q = lambda l, j, k: 6 * l + 3 * j + k  # noqa: E731
            f = [(q(l, 0, k), q(l, 0, k + 1), q(l, 1, k + 1), q(l, 1, k)) for l in (0, 1) for k in (0, 1)]
            f += [(q(0, j, k), q(0, j, k + 1), q(1, j, k + 1), q(1, j, k)) for j in (0, 1) for k in (0, 1)]
            f += [(q(0, 0, k), q(0, 1, k), q(1, 1, k), q(1, 0, k)) for k in (0, 2)]
            m.add(Piece(v, f, None, slot, False))

    petals(0.552, exit_ + 0.030, 0.02, 0.92, 0.014, 'Nozzle', 0.0, 0.90)
    petals(0.540, exit_ + 0.020, 0.02, 0.91, 0.012, 'NozzleDark', 0.5, 0.60)
    petals(throat, exit_ + 0.008, 0.40, 0.94, 0.008, 'NozzleDark', 0.0, 0.97)
    petals(0.470, throat, 0.02, 0.40, 0.008, 'NozzleDark', 0.0, 0.97)
    petals(throat + 0.006, exit_ + 0.014, 0.40, 0.93, 0.005, 'Nozzle', 0.5, 0.5)


def jet_engine(opening=0.6):
    """The J-80: a fan, a core and an afterburner. Its fan is at 0, 0, 0 and it blows along -x."""
    m, o = Model(), np.zeros(3)
    add = lambda profile, slot, sides=64: m.add(turned(profile, o, AFT, slot, sides))  # noqa: E731
    add([(0.425, -0.02), (0.445, -0.02), (0.452, 0.0), (0.452, 0.05), (0.440, 0.06), (0.440, 0.42), (0.452, 0.43), (0.452, 0.47), (0.425, 0.48), (0.395, 0.62), (0.385, 1.05), (0.400, 1.07),
         (0.400, 1.11), (0.390, 1.13), (0.410, 1.45), (0.430, 1.75), (0.445, 1.77), (0.445, 1.82), (0.432, 1.84), (0.432, 2.55), (0.470, 2.72), (0.485, 2.74), (0.485, 2.79), (0.475, 2.81), (0.505, 3.10)], 'Casing')
    add([(0.505, 3.10), (0.520, 3.11), (0.520, 3.16), (0.508, 3.17), (0.508, 3.88), (0.545, 3.90), (0.545, 4.00), (0.520, 4.02)], 'Nozzle')
    for x, r, n in ((0.025, 0.452, 28), (0.45, 0.452, 28), (1.09, 0.400, 24), (1.795, 0.445, 28), (2.765, 0.485, 32), (3.135, 0.520, 32)):
        for i in range(n):
            a = TAU * i / n
            m.add(hex_bolt((-x - 0.022, (r - 0.006) * math.sin(a), (r - 0.006) * math.cos(a)), AFT, 0.0065, 0.010))
    liner = turned([(0.425, -0.02), (0.425, 0.40), (0.30, 0.45)], o, AFT, 'CabinDark', 64)
    liner.inside = True
    m.add(liner)
    add([(0.0, -0.10), (0.035, -0.085), (0.085, -0.03), (0.125, 0.06), (0.135, 0.12)], 'CabinDark', 40)  # the spinner, and the fan behind it
    for i in range(27):
        a = TAU * i / 27
        v = []
        for k in range(6):
            r = 0.130 + (0.418 - 0.130) * k / 5
            twist, half = math.radians(28.0 + 34.0 * k / 5), 0.045 + 0.018 * k / 5
            side, out = np.array([0.0, math.cos(a), -math.sin(a)]), np.array([0.0, math.sin(a), math.cos(a)])
            for t in (-1.0, 0.0, 1.0):
                v.append(out * r + side * math.sin(twist) * half * t + AFT * (0.10 + math.cos(twist) * half * t + 0.010 * (1 - t * t)))
        f = [(3 * k + t, 3 * k + t + 1, 3 * k + t + 4, 3 * k + t + 3) for k in range(5) for t in (0, 1)]
        m.add(Piece(v, f, None, 'Metal').looking((1, 0, 0)))
        m.add(Piece([p + AFT * 0.003 for p in v], f, None, 'Metal').looking((-1, 0, 0)))
    for i in range(9):  # struts behind the fan
        a = TAU * i / 9
        m.add(cylinder((-0.36, 0.10 * math.sin(a), 0.10 * math.cos(a)), (-0.36, 0.42 * math.sin(a), 0.42 * math.cos(a)), 0.016, 'CabinDark', 10))
    # Below: the gearbox with pumps and starter. Round the rest: fuel rings, pipes and cables.
    m.add(kit.box((-0.85, 0, -0.470), (0.62, 0.30, 0.13), 'CockpitGrey', 0.025), kit.box((-0.62, 0.17, -0.440), (0.16, 0.16, 0.17), 'CabinDark', 0.02), kit.box((-1.45, -0.10, -0.47), (0.34, 0.22, 0.12), 'CockpitGrey', 0.02))
    m.add(cylinder((-0.98, -0.18, -0.46), (-1.25, -0.18, -0.46), 0.070, 'Metal', 24, 0.01), cylinder((-0.55, -0.10, -0.47), (-0.40, -0.10, -0.47), 0.062, 'CabinDark', 24, 0.008), cylinder((-1.02, 0.10, -0.49), (-1.28, 0.10, -0.49), 0.050, 'Gold', 24, 0.008))
    for x, r, slot in ((1.20, 0.422, 'Metal'), (1.28, 0.428, 'Metal'), (2.62, 0.462, 'Copper'), (2.90, 0.505, 'Copper'), (3.30, 0.526, 'Metal')):
        m.add(ring(r, 0.011, 0.0, slot, 72, 10).moved(np.column_stack([(0, 1, 0), (0, 0, 1), (1, 0, 0)]), (-x, 0, 0)))
    for k, (a, x0, x1, r0, r1, t, slot) in enumerate(((2.5, 0.95, 2.62, 0.43, 0.47, 0.013, 'Copper'), (2.75, 1.20, 2.90, 0.44, 0.51, 0.011, 'Metal'), (3.55, 0.90, 2.65, 0.44, 0.47, 0.015, 'Metal'), (3.85, 1.45, 3.30, 0.45, 0.53, 0.010, 'Metal'),
                                                      (1.35, 0.55, 2.30, 0.45, 0.45, 0.016, 'CabinDark'), (-1.2, 0.60, 2.70, 0.45, 0.49, 0.018, 'Metal'), (0.5, 0.50, 1.75, 0.45, 0.45, 0.009, 'Rubber'))):
        path = [np.array([-(x0 + (x1 - x0) * t_), (r0 + (r1 - r0) * t_ + 0.012) * math.sin(a + 0.16 * math.sin(3.0 * t_ + k)), (r0 + (r1 - r0) * t_ + 0.012) * math.cos(a + 0.16 * math.sin(3.0 * t_ + k))]) for t_ in np.linspace(0.0, 1.0, 22)]
        m.add(sweep(path, t, slot, 10))
    for k in range(6):  # actuators for the petals
        a = TAU * (k + 0.5) / 6
        p = lambda x, r, a=a: np.array([-x, r * math.sin(a), r * math.cos(a)])  # noqa: E731
        m.add(cylinder(p(3.24, 0.540), p(3.66, 0.540), 0.024, 'Metal', 16, 0.004), cylinder(p(3.66, 0.540), p(3.92, 0.545), 0.011, 'Metal', 10), kit.box(p(3.20, 0.528), (0.05, 0.05, 0.05), 'CabinDark', 0.008))
    # Inside the pipe: turbine, flame holders, the pipe's lining.
    pipe_ = turned([(0.470, 4.03), (0.480, 3.2), (0.470, 2.70), (0.0, 2.70)], o, AFT, 'NozzleDark', 64)
    pipe_.inside = True
    m.add(pipe_)
    add([(0.0, 3.15), (0.09, 3.02), (0.17, 2.80), (0.19, 2.70)], 'NozzleDark', 40)
    for r in (0.20, 0.33):
        m.add(ring(r, 0.018, 0.0, 'Nozzle', 60, 8).moved(np.column_stack([(0, 1, 0), (0, 0, 1), (1, 0, 0)]), (-3.22, 0, 0)))
    for i in range(12):
        a = TAU * i / 12
        m.add(cylinder((-3.20, 0.15 * math.sin(a), 0.15 * math.cos(a)), (-3.20, 0.465 * math.sin(a), 0.465 * math.cos(a)), 0.010, 'Nozzle', 8))
    nozzle(m, np.array([-JET_LENGTH, 0.0, 0.0]), opening)
    return m


# --- Wheels -------------------------------------------------------------------------------------------


def wheel(centre, radius, width, side=1.0):
    """A tyre on its hub; the axle runs along y."""
    m, w, r = Model(), 0.5 * width, radius
    tyre = [(0.56 * r, -0.72 * w), (0.66 * r, -0.92 * w), (0.84 * r, -w), (0.95 * r, -0.80 * w), (0.990 * r, -0.50 * w)]
    for x in (-0.36, 0.0, 0.36):  # grooves
        tyre += [(r, (x - 0.12) * w), (r - 0.007, (x - 0.09) * w), (r - 0.007, (x + 0.09) * w), (r, (x + 0.12) * w)]
    tyre += [(a, -b) for a, b in reversed(tyre[:5])]
    axis = np.array([0.0, 1.0, 0.0])
    m.add(turned(tyre, centre, axis, 'Rubber', 56))
    hub = [(0.0, -0.50 * w), (0.20 * r, -0.50 * w), (0.26 * r, -0.30 * w), (0.46 * r, -0.36 * w), (0.52 * r, -0.74 * w), (0.585 * r, -0.76 * w), (0.585 * r, 0.76 * w), (0.52 * r, 0.74 * w), (0.46 * r, 0.36 * w), (0.26 * r, 0.30 * w), (0.20 * r, 0.50 * w), (0.0, 0.50 * w)]
    m.add(turned(hub, centre, axis, 'White', 40))
    for e in (-1.0, 1.0):
        for i in range(9):
            a = TAU * i / 9
            p = np.asarray(centre) + np.array([0.36 * r * math.cos(a), e * 0.34 * w, 0.36 * r * math.sin(a)])
            m.add(cylinder(p, p + axis * e * 0.004, 0.045 * r, 'CabinDark', 12))
            q = np.asarray(centre) + np.array([0.23 * r * math.cos(a), e * 0.40 * w, 0.23 * r * math.sin(a)])
            m.add(hex_bolt(q, axis * e, 0.025 * r, 0.006))
    return m


def scissors(m, top, low, back, width=0.05):
    """The two links that keep the wheel from turning on its piston."""
    top, low, back = (np.asarray(p, dtype=float) for p in (top, low, back))
    knee = 0.5 * (top + low) + back
    for a, b in ((top, knee), (low, knee)):
        for y in (-1.0, 1.0):
            m.add(cylinder(a + (0, y * width, 0), b + (0, y * 0.4 * width, 0), 0.011, 'Metal', 10))
    m.add(cylinder(knee - (0, 0.6 * width, 0), knee + (0, 0.6 * width, 0), 0.015, 'Metal', 12))


def door(m, a, b, down, out, slot='Skin'):
    """An open lid along the edge a-b of a bay, hanging down."""
    a, b, down, out = (np.asarray(p, dtype=float) for p in (a, b, down, out))
    v = [p + d + o for o in (out * 0.0, out) for p, d in ((a, 0.0 * down), (b, 0.0 * down), (b - 0.10 * (b - a), down), (a + 0.10 * (b - a), down))]
    outer = Piece(v, [(0, 1, 2, 3), (7, 6, 5, 4)] + [(i, (i + 1) % 4, 4 + (i + 1) % 4, 4 + i) for i in range(4)], None, slot, False)
    m.add(outer)
    inside = [p - out * 0.06 for p in (a + 0.12 * (b - a) + 0.1 * down, b - 0.12 * (b - a) + 0.1 * down, b - 0.18 * (b - a) + 0.88 * down, a + 0.18 * (b - a) + 0.88 * down)]
    m.add(Piece(inside, [(0, 1, 2, 3)], None, 'White', False).looking(-out))


NOSE_DOOR = ((1.10, 0.165, -1.395), (0.40, 0.165, -1.418), (0, 0.10, -0.34), (0, 0.014, 0.004))  # the left one, for door()


def nose_gear():
    """One wheel that steers, under the cockpit. It folds forward."""
    m = Model()
    for piece in nose_pieces().values():
        m.add(piece)
    bay(m, 1.12, 0.22, 0.15)
    for side in (-1, 1):
        door(m, *(np.asarray(p) * (1, side, 1) for p in NOSE_DOOR))
    return m


def nose_pieces():
    """leg: what only folds, foot: what also slides in and steers, wheel: what also rolls."""
    m, low = Model(), Model()
    top, axle = np.array([0.45, 0.0, -1.30]), np.array([0.36, 0.0, GROUND + 0.235])
    along = (axle - top) / np.linalg.norm(axle - top)
    m.add(cylinder(top - along * 0.10, top + along * 0.52, 0.058, 'White', 28, 0.008))
    low.add(cylinder(top + along * 0.30, top + along * 0.66, 0.040, 'Metal', 24))
    m.add(turned([(0.066, 0.0), (0.072, 0.02), (0.072, 0.10), (0.060, 0.12)], top + along * 0.42, along, 'White', 28))
    fork = top + along * 0.66
    low.add(kit.box(fork, (0.11, 0.21, 0.06), 'White', 0.015))
    for y in (-0.098, 0.098):
        low.add(sweep([fork + (0, y, 0), axle + (0, y, 0.10), axle + (0, y, 0)], [0.024, 0.026, 0.030], 'White', 14))
        low.add(cylinder(axle + (0, y - 0.016, 0), axle + (0, y + 0.016, 0), 0.034, 'Metal', 20, 0.004))
    scissors(m, top + along * 0.44 - (0.06, 0, 0), fork - (0.04, 0, 0), (-0.13, 0, 0), 0.032)
    m.add(cylinder(top + along * 0.26, (1.02, 0.0, -1.22), 0.028, 'White', 18), cylinder(top + along * 0.26 - (0, 0.07, 0), top + along * 0.26 + (0, 0.07, 0), 0.022, 'Metal', 14))
    for y in (-0.085, 0.085):  # steering jacks, taxi and landing lamps
        m.add(cylinder(top + along * 0.36 + (0.0, y, 0), top + along * 0.36 + (-0.16, y * 0.8, 0.05), 0.020, 'Metal', 14))
        lamp = top + along * 0.20 + np.array([0.075, y, 0.0])
        m.add(turned([(0.0, 0.0), (0.040, 0.0), (0.052, 0.045), (0.052, 0.055)], lamp, (1, 0, -0.1), 'CabinDark', 24), turned([(0.0, 0.0), (0.046, 0.0)], lamp + (0.054, 0, -0.005), (1, 0, -0.1), 'LampWhite', 24))
    m.add(sweep(fillet([top + (-0.05, 0.05, 0), top + along * 0.3 + (-0.075, 0.05, 0), top + along * 0.55 + (-0.10, 0.06, 0), fork + (-0.03, 0.09, 0.02)], 0.05, 5), 0.008, 'Rubber', 8))
    return dict(leg=m, foot=low, wheel=wheel(axle, 0.235, 0.145))


def hull_bottom(x, y):
    """The height of the skin below, at this place beside the middle."""
    from cockpit import half_width, height_down
    hw, hd = (half_width(x), height_down(x)) if x > JOINT else (body_side(x), body_down(x))
    return AXIS - hd * math.sqrt(max(1.0 - (y / hw) ** 2, 0.0))


def bay(m, x0, x1, half, slot='CabinDark', out=0.003):
    """The open hole in the skin below, as a dark patch (or its shut lids)."""
    rows = [[(x, y, hull_bottom(x, y) - out) for y in np.linspace(-half, half, 9)] for x in np.linspace(x0, x1, 12)]
    m.add(grid(rows, slot).looking((0, 0, -1)))
    if slot != 'CabinDark':
        m.add(sweep([rows[i][4] for i in range(12)], 0.0025, 'SkinSeam', 5))


def main_bay(slot='CabinDark', out=0.003):
    """The left main wheel's bay, and its lids: the edge each hangs from, and how (for door())."""
    x, m = MAIN_X, Model()
    low = lambda u, y: trunk_point(u, -0.5 * math.pi) * (1, 0, 1) + (0, y, -out)  # noqa: E731
    rows = [[low(u, y) for y in np.linspace(0.74, 1.02, 5)] for u in np.linspace(x + 1.05, x - 0.22, 12)]
    m.add(grid([[tuple(p) for p in row] for row in rows], slot).looking((0, 0, -1)))
    return m, dict(inner=(low(x + 1.05, 0.715), low(x - 0.10, 0.715), (0, -0.07, -0.46), (0, -0.014, 0.002)),
                   outer=(low(x + 0.30, 1.06) + (0, 0, 0.02), low(x - 0.20, 1.06) + (0, 0, 0.02), (-0.02, 0.21, -0.62), (0, 0.016, 0.004)))


def main_gear():
    """The left main wheel, on a leg that folds forward into the trunk."""
    m, doors = main_bay()
    for piece in main_pieces().values():
        m.add(piece)
    for lid in doors.values():
        door(m, *lid)
    return m


def main_pieces():
    """As nose_pieces."""
    m, low = Model(), Model()
    x = MAIN_X
    top, axle = np.array([x + 0.02, 0.90, -1.14]), np.array([x - 0.06, 1.205, GROUND + 0.335])
    along = (axle - top) / np.linalg.norm(axle - top)
    m.add(cylinder(top - along * 0.05, top + along * 0.55, 0.076, 'White', 32, 0.010))
    low.add(cylinder(top + along * 0.30, top + along * 0.93, 0.052, 'Metal', 28))
    m.add(turned([(0.086, 0.0), (0.094, 0.02), (0.094, 0.12), (0.080, 0.14)], top + along * 0.44, along, 'White', 32))
    m.add(cylinder(top - (0.17, 0, -0.02), top + (0.17, 0, 0.02), 0.052, 'White', 24, 0.008))
    foot = top + along * 0.93
    low.add(kit.box(foot, (0.15, 0.13, 0.13), 'White', 0.025), cylinder(foot + (0, 0.02, 0), axle + (0, 0.20, 0), 0.040, 'Metal', 22))
    tyre = np.array([axle[0], axle[1] + 0.145, axle[2]])
    low.add(turned([(0.0, 0.0), (0.17, 0.0), (0.18, 0.02), (0.18, 0.07), (0.0, 0.07)], tyre - (0, 0.135, 0), (0, 1, 0), 'CabinDark', 32))  # brakes
    m.add(cylinder(top + along * 0.40, (x + 0.72, 0.84, -1.17), 0.034, 'White', 20), cylinder(top + along * 0.40 - (0.09, 0, 0), top + along * 0.40 + (0.09, 0, 0), 0.026, 'Metal', 14))
    m.add(cylinder(top + along * 0.30, (x - 0.02, 0.52, -1.18), 0.028, 'Metal', 18))
    scissors(m, top + along * 0.50 - (0.07, 0, 0), foot - (0.05, 0, 0), (-0.15, 0, 0), 0.045)
    m.add(sweep(fillet([top + (0.08, 0.03, 0), top + along * 0.35 + (0.095, 0.02, 0), top + along * 0.75 + (0.11, 0.02, 0), foot + (0.06, 0.05, 0.02), tyre + (0.07, -0.13, 0.09)], 0.06, 5), 0.009, 'Rubber', 8))
    return dict(leg=m, foot=low, wheel=wheel(tyre, 0.335, 0.215))


def tank_pylon(s, u=0.36):
    """A drop tank under the left wing."""
    m = Model()
    o = s.at(u, 0.30, -1.0)
    v, rows = [], []
    for z, x0, x1, half in ((0.02, 0.95, -1.00, 0.048), (-0.30, 0.62, -0.95, 0.040)):
        rows.append([o + np.array([x0 + (x1 - x0) * q, y * half * float(section(q)), z]) for q, y in [(q, 1.0) for q in np.linspace(0.0, 1.0, 12)] + [(q, -1.0) for q in np.linspace(1.0, 0.0, 12)[1:-1]]])
    m.add(tube(rows, 'Skin', (True, True)))
    c = o + np.array([2.05, 0.0, -0.585])
    m.add(turned([(0.0, 0.0), (0.07, 0.08), (0.17, 0.40), (0.25, 0.90), (0.29, 1.50), (0.295, 2.2), (0.28, 3.0), (0.22, 3.75), (0.13, 4.30), (0.05, 4.62), (0.0, 4.68)], c, AFT, 'Skin', 56))
    for d, r in ((1.20, 0.2755), (2.95, 0.283)):
        m.add(ring(r, 0.003, 0.0, 'SkinSeam', 64, 6).moved(np.column_stack([(0, 1, 0), (0, 0, 1), (1, 0, 0)]), c + AFT * d))
    for a in (0.5, -0.5, 1.5):
        f = Surface(c + AFT * 3.75 + (0, 0.17 * math.sin(a * math.pi), 0.17 * math.cos(a * math.pi)), c + AFT * 4.15 + (0, 0.47 * math.sin(a * math.pi), 0.47 * math.cos(a * math.pi)), 0.75, 0.35, (0.04, 0.04))
        m.add(f.panel(0.0, 1.0, 0.0, 1.0, spans=1, across=8))
    return m


# --- The FC-1 prototype -------------------------------------------------------------------------------

WING_Z = -0.42
MAIN_X = -4.72  # 0.7 m behind the balance point: steady on its wheels, and the nose still comes up at take-off
WING = Surface((-2.75, 1.0, WING_Z), (-5.73, 4.55, WING_Z - 0.105), 4.00, 1.12, (0.050, 0.042))
TAILPLANE = Surface((-7.42, 0.69, -0.765), (-9.28, 2.72, -0.830), 1.92, 0.66, (0.045, 0.035))
FIN = Surface((-5.72, 0.66, -0.50), (-7.62, 1.47, 1.62), 2.38, 0.88, (0.045, 0.035))


def fighter(gear=1.0, flap=0.0, tanks=False, cockpit=True, opening=0.6, pitch=0.0, moving=True):
    """All of it. gear: down or not. moving: with what moves, or only what stays where it is (the game's
    main model: MOVING_PIECES go with it)."""
    m = Model()
    m.add(middle_body(), tail_body())
    left = wing(WING, flap, 0.35 * flap, 0.5 * flap, moving)
    both(m, left)
    m.add(tip_light(WING, 'LampRed'), mirrored(Model().add(tip_light(WING, 'LampGreen'))))
    if moving:
        both(m, tailplane(TAILPLANE, pitch))
    both(m, fin(FIN, 0.0, moving))
    if tanks:
        both(m, tank_pylon(WING))
    if gear and moving:
        m.add(nose_gear())
        both(m, main_gear())
    if not moving:
        bay(m, 1.12, 0.22, 0.15)
        both(m, main_bay()[0])
    m.add(jet_engine(opening).moved(None, (TAIL + JET_LENGTH - 0.02, 0.0, AXIS)))
    part = to_part(m)
    part.add(fighter_hull(joint=False))
    if cockpit:
        part.add(fighter_cockpit())
    return part


# Each part by itself, still where it sits on the FC-1 (only the jet has its fan at 0, 0, 0); the left
# one where there are two.
PLANE_PARTS = {name: (lambda make=make: to_part(make())) for name, make in dict(
    body_fc1=middle_body, tail_fc1=tail_body, jet_j80=jet_engine, gear_nose=nose_gear, gear_main=main_gear,
    wing_fc1=lambda: wing(WING).add(tip_light(WING, 'LampRed')), tailplane_fc1=lambda: tailplane(TAILPLANE), fin_fc1=lambda: fin(FIN), tank_drop=lambda: tank_pylon(WING)).items()}
PLANE_PARTS['plane_fc1'] = lambda: fighter(moving=False)
PLANE_PARTS['plane_fc1_whole'] = fighter  # for pictures


def shut_bays():
    """All the lids, shut: shown instead of the open ones once the wheels are in."""
    m = Model()
    bay(m, 1.12, 0.22, 0.15, 'Skin', 0.007)
    both(m, main_bay('Skin', 0.007)[0])
    return m


def lid(corners):
    m = Model()
    door(m, *corners)
    return m


# What moves on the FC-1 in the game, left ones only, where they are with the stick let go and the wheels
# down. Named after the wings, wheels and doors in Data/Parts/planes.json.
MOVING_PIECES = dict(
    wing_slat=lambda: Model().add(wing_moving(WING)['slat']), wing_flap=lambda: Model().add(wing_moving(WING)['flap']), wing_aileron=lambda: Model().add(wing_moving(WING)['aileron']),
    tailplane_elevator=lambda: tailplane(TAILPLANE), fin_rudder=lambda: Model().add(rudder_panel(FIN)),
    nose_leg=lambda: nose_pieces()['leg'], nose_foot=lambda: nose_pieces()['foot'], nose_wheel=lambda: nose_pieces()['wheel'],
    main_leg=lambda: main_pieces()['leg'], main_foot=lambda: main_pieces()['foot'], main_wheel=lambda: main_pieces()['wheel'],
    gear_shut=shut_bays, door_nose=lambda: lid(NOSE_DOOR), door_inner=lambda: lid(main_bay()[1]['inner']), door_outer=lambda: lid(main_bay()[1]['outer']))
PLANE_PARTS.update({'plane_fc1_' + name: (lambda make=make: to_part(make())) for name, make in MOVING_PIECES.items()})
