# The fixed parts' models, one function per part id (see build_parts.py). Sizes follow the
# profiles in Data/Parts/core_parts.json: the profile stays what physics and collision use, so a
# model may be slimmer than it but must not stick out much.

import math

import numpy as np

import cabin
import cockpit
import plane
from kit import (TAU, Curve, Model, Piece, at_distance, bolt_ring, box, chamfered, cylinder, ellipsoid, extrude_outline, flange, fluted, foil, harness, hex_bolt, lathe, loft,
                 panel, pipe, polar, rao_bell, rim, ring, rot_z, rotation, rounded, sweep, turned)

PARTS = {}


def part(part_id, **options):
    def register(function):
        PARTS[part_id] = (function, options)
        return function
    return register


# --- Engine components ------------------------------------------------------------------


def bell(contour, throat_z, wall, joint=None, bands=(), segments=96, upper='Nozzle', lower='Nozzle', band_size=0.018, tubes=0):
    """A nozzle hanging down from its throat: inside, lip and outside, with hat bands round it.
    joint: distance below the throat where the cooled part ends and the extension begins.
    tubes: the cooled part's wall is made of so many."""
    out = []
    inner = [(r, throat_z - x) for r, x in contour]
    outer = [(r + wall, throat_z - x) for r, x in contour]
    lip = [(contour[-1][0] + 0.5 * wall, throat_z - contour[-1][1] - 0.4 * wall)]
    out.append(lathe(inner, lower, segments))
    out[-1].inside = True
    # The throat is closed by the fire's end, out of sight up in the chamber.
    out.append(lathe([(0.0, throat_z + 0.02), (contour[0][0], throat_z + 0.02), (contour[0][0], throat_z)], 'Dark', 24))
    out[-1].inside = True
    if joint is None:
        out.append(lathe(outer + lip + inner[-1:], upper, segments))
    else:
        split = min(range(len(contour)), key=lambda i: abs(contour[i][1] - joint))
        out.append(fluted([(r - 0.3 * wall, z) for r, z in outer[:split + 1]], tubes, 0.6 * wall, upper) if tubes else lathe(outer[:split + 1], upper, segments))
        out.append(lathe([(r - 0.3 * wall, z) for r, z in outer[split:]] + lip + inner[-1:], lower, segments))
        r, z = outer[split]
        w = 1.6 * band_size
        out.append(lathe(chamfered([(r - wall, z + w), (r + 1.3 * w, z + w), (r + 1.3 * w, z - w), (r - wall, z - w)], 0.2 * w), 'Metal', segments))
    for x in bands:
        r = at_distance(contour, x) + (wall if joint is None or x < joint else 0.7 * wall)
        slope = (at_distance(contour, x + 0.01) - at_distance(contour, x - 0.01)) / 0.02
        s = band_size
        z = throat_z - x
        out.append(lathe([(r - 0.5 * slope * 2 * s - 0.002, z + s), (r + 0.8 * s, z + 0.55 * s), (r + 0.8 * s, z - 0.55 * s), (r + 0.5 * slope * 2 * s - 0.002, z - s)],
                         lower if joint is not None and x > joint else upper, segments))
    return out


def chamber(throat, throat_z, radius, converge, straight, wall, slot='Nozzle', segments=48, ribs=5):
    """The combustion chamber above a throat; returns the pieces and the height of its top."""
    top = throat_z + converge + straight
    profile = [(throat + wall, throat_z)]
    for i in range(1, 9):
        t = i / 8
        profile.append((throat + wall + (radius - throat) * (0.5 - 0.5 * math.cos(math.pi * t)), throat_z + converge * t))
    profile.append((radius + wall, top))
    out = [lathe(profile, slot, segments)]
    for i in range(ribs):
        z = throat_z + converge + straight * (i + 0.5) / ribs
        out.append(lathe(chamfered([(radius + wall - 0.002, z + 0.008), (radius + wall + 0.008, z + 0.008), (radius + wall + 0.008, z - 0.008), (radius + wall - 0.002, z - 0.008)], 0.002),
                         'Metal', segments))
    # Throat saddle.
    out.append(lathe(chamfered([(throat + wall - 0.002, throat_z + 0.35 * converge), (throat + 2.6 * wall, throat_z + 0.2 * converge), (throat + 2.6 * wall, throat_z - 0.15 * converge),
                                (throat + wall - 0.002, throat_z - 0.3 * converge)], 0.004), 'Metal', segments))
    return out, top


def injector(radius, z, height, slot='Metal', bolts=28):
    """Injector flange and the oxidiser dome on a chamber; returns the pieces and its top."""
    t = 0.12 * radius
    out = [lathe(chamfered([(0.8 * radius, z - t), (1.28 * radius, z - t), (1.28 * radius, z - 0.1 * t), (1.25 * radius, z - 0.1 * t), (1.25 * radius, z + 0.1 * t), (1.28 * radius, z + 0.1 * t),
                            (1.28 * radius, z + t), (0.9 * radius, z + t)], 0.1 * t), slot, 64)]
    out += bolt_ring((0, 0, z + t), (0, 0, 1), 1.16 * radius, bolts, 0.055 * radius, 'Metal')
    out += bolt_ring((0, 0, z - t), (0, 0, -1), 1.16 * radius, bolts, 0.055 * radius, 'Metal')
    dome = [(radius, z + t), (0.98 * radius, z + t + 0.35 * height), (0.85 * radius, z + t + 0.65 * height), (0.6 * radius, z + t + 0.88 * height), (0.3 * radius, z + t + height), (0.0, z + t + height)]
    out.append(lathe(dome, slot, 48))
    return out, z + t + height


def gimbal(z0, z1, radius):
    """The bearing that carries the thrust: two clevises and a cross."""
    h = z1 - z0
    out = [lathe(chamfered([(0.0, z0), (radius, z0), (radius, z0 + 0.18 * h), (0.0, z0 + 0.18 * h)], 0.004), 'Metal', 32),
           lathe(chamfered([(0.0, z1 - 0.18 * h), (radius, z1 - 0.18 * h), (radius, z1), (0.0, z1)], 0.004), 'Metal', 32)]
    for s in (-1, 1):
        out.append(box((s * 0.55 * radius, 0, z0 + 0.38 * h), (0.22 * radius, 0.7 * radius, 0.5 * h), 'Metal', 0.006))
        out.append(box((0, s * 0.55 * radius, z1 - 0.38 * h), (0.7 * radius, 0.22 * radius, 0.5 * h), 'Metal', 0.006))
    middle = 0.5 * (z0 + z1)
    out.append(cylinder((-0.78 * radius, 0, middle), (0.78 * radius, 0, middle), 0.13 * radius, 'Metal', 16, 0.004))
    out.append(cylinder((0, -0.78 * radius, middle), (0, 0.78 * radius, middle), 0.13 * radius, 'Metal', 16, 0.004))
    out.append(ellipsoid((0, 0, middle), (0.3 * radius,) * 3, 'Metal', 16, 8))
    for p in out:
        p.swings = p.v[:, 2].max() < z1 - 0.1 * h and p.v[:, 2].min() < middle
    return out


def volute(centre, axis, radius, tube, outlet, slot='Metal', start=0.0, sides=14):
    """A pump's snail housing; the outlet is where its pipe begins (a point, continued by a pipe)."""
    turn = rotation((0, 0, 1), axis)
    snail = ring(radius, 0.45 * tube, 0.0, slot, 40, sides, start, 0.93 * TAU, tube)
    end = start + 0.93 * TAU
    out = [snail.moved(turn, centre), turned(chamfered([(0.0, -0.8 * tube), (radius, -0.8 * tube), (radius, 0.8 * tube), (0.0, 0.8 * tube)], 0.15 * tube), centre, axis, slot, 40)]
    mouth = np.asarray(centre) + turn @ polar(radius, end, 0.0)
    ahead = turn @ np.array([-math.sin(end), math.cos(end), 0.0])
    if outlet is not None:
        out += flange(mouth + ahead * 0.06, ahead, 1.7 * tube, 0.035, slot, 8)
        out.append(pipe([mouth, mouth + ahead * 0.16] + list(outlet), tube, slot, 3.2 * tube, 16))
    return out


def valve(centre, axis, radius, actuator, slot='Metal'):
    """A valve body in a pipe with its actuator on the side."""
    centre, axis, actuator = (np.asarray(v, dtype=float) for v in (centre, axis, actuator))
    axis, actuator = axis / np.linalg.norm(axis), actuator / np.linalg.norm(actuator)
    r = radius
    out = [turned(chamfered([(0.0, -1.5 * r), (1.35 * r, -1.5 * r), (1.35 * r, -1.1 * r), (1.2 * r, -0.9 * r), (1.45 * r, 0.0), (1.2 * r, 0.9 * r), (1.35 * r, 1.1 * r), (1.35 * r, 1.5 * r),
                             (0.0, 1.5 * r)], 0.06 * r), centre, axis, slot, 28)]
    out.append(cylinder(centre, centre + actuator * 2.4 * r, 0.6 * r, slot, 20, 0.05 * r))
    out.append(cylinder(centre + actuator * 2.2 * r, centre + actuator * 4.2 * r, 0.95 * r, 'Dark', 24, 0.1 * r))
    out.append(cylinder(centre + actuator * 4.2 * r, centre + actuator * 4.5 * r, 0.6 * r, 'Metal', 20, 0.05 * r))
    return out


def actuator(a, b, radius):
    """A hydraulic or electric actuator between two points; its rod and the fitting at b swing."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    d = (b - a) / np.linalg.norm(b - a)
    length = np.linalg.norm(b - a)
    out = [cylinder(a + d * 0.01 * length, a + d * 0.6 * length, radius, 'White', 24, 0.12 * radius),
           cylinder(a + d * 0.56 * length, a + d * 0.63 * length, 1.15 * radius, 'Metal', 24, 0.1 * radius),
           cylinder(a + d * 0.4 * length, b - d * 0.3 * radius, 0.45 * radius, 'Metal', 16)]
    out[2].swings = True
    side = np.cross(d, (0, 0, 1.0))
    side /= np.linalg.norm(side)
    out.append(cylinder(a + d * 0.2 * length + side * radius, a + d * 0.5 * length + side * radius, 0.42 * radius, 'Dark', 14, 0.05 * radius))
    for p in (a, b):
        out.append(cylinder(p - side * 0.9 * radius, p + side * 0.9 * radius, 0.35 * radius, 'Metal', 14, 0.05 * radius))
        out.append(ellipsoid(p, (0.62 * radius,) * 3, 'Metal', 16, 8))
    out[-1].swings = out[-2].swings = True
    return out


def sphere_bottle(centre, radius, slot='Metal'):
    out = [ellipsoid(centre, (radius,) * 3, slot, 28, 14)]
    out.append(lathe(chamfered([(0.98 * radius, -0.03 * radius), (1.03 * radius, -0.03 * radius), (1.03 * radius, 0.03 * radius), (0.98 * radius, 0.03 * radius)], 0.005), 'Metal', 32).moved(None, centre))
    c = np.asarray(centre)
    out.append(cylinder(c + (0, 0, 0.95 * radius), c + (0, 0, 1.2 * radius), 0.15 * radius, 'Metal', 12, 0.003))
    return out


# --- KV-980: gas generator vacuum engine ---------------------------------------------------


def lerp_up(z, low, high):
    """Hottest near the throat, half as much at the lip."""
    t = max(0.0, min(1.0, (z - low) / (high - low)))
    return 0.5 + 0.45 * t


@part('engine_kv980', soot=lambda p: max(0.0, min(1.0, (0.2 - p[2]) / 1.1)) * 0.85,
      views={'': ((1.0, -1.35, 0.35),), '_head': ((1.0, -0.9, -0.12), (0.15, 0, 0.75), 0.95), '_below': ((0.6, -1.0, -0.9),)})
def kv980():
    m = Model()
    throat_z, rt = 0.68, 0.13
    contour = rao_bell(rt, 1.46, throat_z + 1.5, 42.0, 13.0, 36)
    joint = 0.62
    m.swing(bell(contour, throat_z, 0.022, joint, [0.2, 0.34, 0.48, 0.95, 1.28, 1.62, 1.92, 2.14], 112, band_size=0.02, tubes=110))
    pieces, top = chamber(rt, throat_z, 0.215, 0.17, 0.2, 0.02)
    m.swing(pieces)
    pieces, dome = injector(0.215, top + 0.02, 0.09)
    m.swing(pieces)
    m.add(gimbal(dome - 0.005, 1.36, 0.12))
    # Thrust frame: a cone up to the tank, with lightening holes' rims and a ring.
    m.add(lathe(chamfered([(0.0, 1.36), (0.17, 1.36), (0.3, 1.4), (1.02, 1.47), (1.02, 1.5), (0.0, 1.5)], 0.008), 'Metal', 64))
    for i in range(12):
        a = TAU * (i + 0.5) / 12
        m.add(box(polar(0.62, a, 1.425), (0.74, 0.012, 0.07), 'Metal', 0.003, rot_z(a)))
    m.add(bolt_ring((0, 0, 1.47), (0, 0, -1), 0.98, 48, 0.012))

    # Cooled bell: the manifold its fuel comes in through, at the joint.
    joint_r = at_distance(contour, joint) + 0.022
    joint_z = throat_z - joint
    m.swing(ring(joint_r + 0.05, 0.05, joint_z + 0.07, 'Nozzle', 96, 14))
    # Turbine exhaust goes into the extension through a tapering torus below.
    m.swing(ring(joint_r + 0.12, 0.05, joint_z - 0.085, 'Nozzle', 96, 16, 0.3, 0.97 * TAU, 0.11))
    for i in range(24):
        a = TAU * i / 24
        m.swing(box(polar(joint_r + 0.03, a, joint_z - 0.005), (0.1, 0.008, 0.13), 'Metal', 0.002, rot_z(a)))

    # Turbopump beside the chamber: oxidiser pump, fuel pump, turbine on one shaft.
    tp = np.array([0.52, 0.0, 0.0])
    up = (0, 0, 1)
    m.swing(turned(chamfered([(0.0, 0.66), (0.1, 0.66), (0.135, 0.7), (0.135, 0.78), (0.1, 0.8), (0.1, 0.86), (0.085, 0.88), (0.085, 0.95), (0.1, 0.97), (0.1, 1.02), (0.075, 1.05), (0.075, 1.12),
                            (0.1, 1.14), (0.1, 1.17), (0.0, 1.17)], 0.004), tp, up, 'Metal', 40))
    m.swing(volute(tp + (0, 0, 0.92), up, 0.115, 0.042, [(0.42, 0.42, 0.86), (0.28, 0.6, 0.45), (joint_r * math.cos(1.2) + 0.02, joint_r * math.sin(1.2) + 0.05, joint_z + 0.07)], start=1.2))
    m.swing(volute(tp + (0, 0, 1.04), up, 0.12, 0.05, [(0.36, -0.36, 1.06), (0.12, -0.3, 1.15), (0.06, -0.12, dome - 0.06)], start=3.6))
    m.swing(bolt_ring(tp + (0, 0, 0.80), (0, 0, 1), 0.122, 20, 0.008))
    # Feed lines from the tank, with bellows.
    for path, r in (([(0.52, 0.0, 1.16), (0.52, 0.0, 1.5)], 0.075), ([(0.72, 0.38, 1.5), (0.72, 0.38, 1.12), (0.62, 0.14, 0.98), (0.56, 0.05, 0.955)], 0.055)):
        m.swing(pipe(path, r, 'Metal', 0.1, 20))
        x, y, _ = path[0] if path[0][2] < 1.4 else path[0]
        for k in range(6):
            m.swing(ring(r + 0.006, 0.011, 1.3 + 0.022 * k, 'Metal', 28, 8).moved(None, (x, y, 0.0)))
        m.swing(flange((x, y, 1.45), up, 1.45 * r, 0.03, 'Metal', 12))
    # Gas generator over the turbine inlet, and its exhaust down to the torus.
    gg = np.array([0.7, -0.2, 0.0])
    m.swing(turned(chamfered([(0.0, 0.8), (0.055, 0.8), (0.07, 0.83), (0.07, 1.0), (0.085, 1.0), (0.085, 1.03), (0.06, 1.03), (0.05, 1.07), (0.0, 1.07)], 0.004), gg, up, 'Nozzle', 28))
    m.swing(pipe([gg + (0, 0, 0.82), gg + (0, 0, 0.73), (0.6, -0.08, 0.73)], 0.05, 'Nozzle', 0.08, 16))
    end = 0.3 + 0.97 * TAU
    mouth = polar(joint_r + 0.12, end, joint_z - 0.085)
    ahead = np.array([-math.sin(end), math.cos(end), 0.0])
    m.swing(pipe([(0.52, 0.0, 0.68), (0.52, 0.0, 0.5), (0.8, 0.16, 0.36), mouth + ahead * 0.2 + (0, 0, 0.06), mouth], 0.1, 'Nozzle', 0.16, 20))
    m.swing(flange((0.52, 0.0, 0.6), up, 0.135, 0.03, 'Metal', 14))

    # Main valves, small lines.
    m.swing(valve((0.2, -0.335, 1.11), (0.95, 0.2, -0.2), 0.052, (0.1, -1.0, 0.35)))
    m.swing(valve((0.36, 0.5, 0.68), (0.3, -0.3, 0.9), 0.045, (0.3, 1.0, 0.0)))
    m.swing(pipe([(0.62, 0.04, 0.9), (0.74, 0.05, 0.94), (0.78, -0.1, 1.02), (0.72, -0.2, 1.05)], 0.016, 'Metal', 0.05, 10))
    m.swing(pipe([(0.6, -0.1, 1.06), (0.66, -0.3, 1.1), (0.72, -0.24, 1.06)], 0.014, 'Metal', 0.04, 10))
    for k, a in enumerate((2.2, 2.45, 2.7)):
        m.swing(pipe([polar(0.235, a, 0.98), polar(0.36, a, 1.0), polar(0.36, a + 0.5, 0.72), polar(0.3, a + 0.7, 0.45), polar(joint_r + 0.06, a + 0.75, joint_z + 0.1)], 0.009, 'Copper' if k == 1 else 'Metal', 0.05, 8))

    # Two actuators at right angles, to brackets on the bell.
    for a in (math.pi * 0.75, math.pi * 1.25):
        low = polar(at_distance(contour, 0.42) + 0.1, a, throat_z - 0.36)
        m.add(actuator(polar(0.86, a, 1.38), low, 0.045))
        m.swing(box(polar(at_distance(contour, 0.42) + 0.05, a, throat_z - 0.37), (0.12, 0.07, 0.05), 'Metal', 0.006, rot_z(a)))
        m.add(box(polar(0.86, a, 1.42), (0.09, 0.07, 0.07), 'Metal', 0.006, rot_z(a)))
    # Helium bottles, the engine's computer, cables.
    m.add(sphere_bottle(polar(0.62, 2.75, 1.2), 0.12, 'Dark'))
    m.add(sphere_bottle(polar(0.62, 3.35, 1.2), 0.12, 'Dark'))
    m.add(box(polar(0.52, 1.75, 1.22), (0.16, 0.24, 0.16), 'White', 0.012, rot_z(1.75)))
    m.add(box(polar(0.61, 1.75, 1.22), (0.02, 0.18, 0.1), 'Dark', 0.004, rot_z(1.75)))
    m.swing(harness([polar(0.5, 1.75, 1.15), polar(0.42, 1.8, 1.05), polar(0.3, 2.0, 1.0), polar(0.3, 2.3, 0.86), polar(0.28, 2.6, 0.7)], 0.011))
    m.swing(harness([polar(0.5, 1.65, 1.15), polar(0.5, 1.3, 1.0), polar(0.52, 0.9, 0.95), (0.6, 0.2, 0.86)], 0.009))
    m.add(harness([polar(0.5, 1.9, 1.3), polar(0.6, 2.2, 1.36), polar(0.75, 2.35, 1.4), polar(0.9, 2.3, 1.45)], 0.013))
    return m


def open_pipe(points, radius, slot, bend=None, sides=16):
    """A pipe whose end is open and black inside."""
    end, before = np.asarray(points[-1], dtype=float), np.asarray(points[-2], dtype=float)
    d = (end - before) / np.linalg.norm(end - before)
    return [pipe(points, radius, slot, bend, sides), turned([(1.0 * radius, -0.04), (1.12 * radius, -0.035), (1.12 * radius, 0.0), (0.9 * radius, 0.004), (0.88 * radius, 0.002), (0.0, 0.002)],
                                                            end, d, 'Metal', sides), turned([(0.0, 0.005), (0.87 * radius, 0.005)], end, d, 'Dark', sides).looking(d)]


def bar(outline, z0, z1, slot, spacing=0.15):
    """An outline pulled along z in steps, so that it can be shaded along its length."""
    count = max(int((z1 - z0) / spacing), 2)
    return loft([(outline, 1.0, z0 + (z1 - z0) * i / count) for i in range(count + 1)], slot)


def strut(a, b, radius, slot='Metal', ends=1.7):
    """A tube between two fittings."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    return [cylinder(a, b, radius, slot, 16), ellipsoid(a, (ends * radius,) * 3, slot, 14, 8), ellipsoid(b, (ends * radius,) * 3, slot, 14, 8)]


# --- KL-9: nine sea-level engines under one base --------------------------------------------


@part('engine_kl9', soot=lambda p: max(0.0, min(1.0, (0.1 - p[2]) / 0.9)) * 0.8, rays=24,
      views={'': ((1.0, -1.35, -0.35),), '_below': ((0.25, -0.5, -1.0),), '_side': ((1.0, -0.3, 0.1), (1.2, 0, -0.4), 1.2)})
def kl9():
    m = Model()
    base = -0.36
    contour = rao_bell(0.115, 0.445, 1.3, 33.0, 9.0, 22)
    e = Model()
    e.add(bell(contour, -0.28, 0.013, None, [0.5, 0.72, 0.94, 1.14], 56, band_size=0.011))
    e.add(ring(at_distance(contour, 0.32) + 0.035, 0.028, -0.6, 'Nozzle', 48, 10))
    # The blanket boot that closes the base round it.
    e.add(lathe([(0.43, base + 0.05), (0.43, base - 0.004), (0.42, base - 0.035), (0.385, base - 0.055), (0.375, base - 0.075), (0.35, base - 0.095), (0.335, base - 0.12), (0.31, base - 0.14),
                 (0.295, base - 0.165), (0.26, base - 0.185)], 'Blanket', 48))
    # Its frame stays with the base.
    frame = Model()
    frame.add(lathe(chamfered([(0.4, base), (0.4, base - 0.02), (0.46, base - 0.02), (0.46, base)], 0.004), 'Metal', 48))
    frame.add(bolt_ring((0, 0, base - 0.02), (0, 0, -1), 0.43, 24, 0.009))
    for k, a in enumerate((2.3, 4.0)):
        # Gimbal actuators reach out of the base to the bell.
        low = polar(at_distance(contour, 0.52) + 0.035, a, -0.8)
        e.add(cylinder(polar(0.4, a, base - 0.03), low, 0.02, 'Metal', 14))
        e.add(cylinder(polar(0.4, a, base - 0.02), polar(0.4, a, base - 0.02) * 0.6 + low * 0.4, 0.034, 'White', 16, 0.004))
        e.add(box(low, (0.06, 0.05, 0.05), 'Metal', 0.005, rot_z(a)))
    engine = e
    exhaust = Model()
    exhaust.add(open_pipe([(0.41, 0.0, base + 0.05), (0.41, 0.0, base - 0.18), (0.5, 0.0, base - 0.52)], 0.056, 'Nozzle', 0.2))
    exhaust.add(flange((0.41, 0.0, base - 0.07), (0, 0, 1), 0.088, 0.026, 'Metal', 10))
    exhaust.add(box((0.41, 0.0, base - 0.22), (0.03, 0.15, 0.02), 'Metal', 0.004))
    m.swing(engine)
    m.add(frame)
    m.add(exhaust.moved(rot_z(0.5 * math.pi + TAU / 16)))
    for i in range(8):
        a = TAU * i / 8
        m.swing(engine.moved(None, polar(1.22, a, 0.0)), how=None)
        m.add(frame.moved(None, polar(1.22, a, 0.0)))
        m.add(exhaust.moved(rot_z(a + (0.42 if i % 2 else -0.42)), polar(1.22, a, 0.0)))

    # The skirt: panels over a frame.
    skirt = Curve([(1.66, base - 0.02), (1.7, base + 0.06), (1.8, 0.12), (1.83, 0.3), (1.83, 1.5), (1.83, 1.6)])
    m.add(lathe([tuple(q) for q in skirt.p], 'Dark', 96))
    for i in range(16):
        a0, a1 = TAU * i / 16 + 0.006, TAU * (i + 1) / 16 - 0.006
        m.add(panel(skirt, 0.05, skirt.s_at_z(0.22), a0, a1, 0.014, 'Paint', 0.004, 0.14))
        m.add(panel(skirt, skirt.s_at_z(0.24), skirt.s_at_z(0.86), a0, a1, 0.014, 'Paint', 0.004, 0.14))
        m.add(panel(skirt, skirt.s_at_z(0.88), skirt.s_at_z(1.47), a0, a1, 0.014, 'Paint', 0.004, 0.14))
        for z in (0.3, 0.8, 0.94, 1.41):
            for k in range(6):
                a = a0 + (a1 - a0) * (k + 0.5) / 6
                m.add(hex_bolt(polar(1.843, a, z), polar(1.0, a, 0.0), 0.011, 0.006))
    m.add(lathe(chamfered([(1.8, 1.49), (1.85, 1.49), (1.85, 1.6), (1.8, 1.6)], 0.008), 'Metal', 96))
    m.add([hex_bolt(polar(1.85, TAU * (i + 0.5) / 72, 1.545), polar(1.0, TAU * (i + 0.5) / 72, 0.0), 0.014, 0.008) for i in range(72)])
    # Hold-down fittings and hat stiffeners between the engines.
    for i in range(8):
        a = TAU * (i + 0.5) / 8
        turn = rot_z(a)
        m.add(box(polar(1.855, a, 0.55), (0.06, 0.1, 1.5), 'Metal', 0.012, turn))
        m.add(box(polar(1.85, a, -0.16), (0.12, 0.2, 0.22), 'Metal', 0.015, turn))
        m.add(cylinder(polar(1.86, a, -0.16) - turn @ np.array([0, 0.12, 0]), polar(1.86, a, -0.16) + turn @ np.array([0, 0.12, 0]), 0.035, 'Metal', 20, 0.005))
    # Vents and the umbilical plates.
    for a in (0.0, math.pi):
        f, o = skirt.frame(skirt.s_at_z(1.18), a, 0.014)
        m.add(rim(rounded(0.42, 0.34, 0.03), rounded(0.36, 0.28, 0.02), 0.0, 0.02, 'Metal').moved(f, o))
        m.add(extrude_outline(rounded(0.37, 0.29, 0.02), -0.004, 0.005, 'Metal').moved(f, o))
        for x, y, r in ((-0.1, 0.05, 0.055), (0.08, 0.06, 0.04), (0.02, -0.07, 0.045), (-0.12, -0.08, 0.025), (0.13, -0.06, 0.025)):
            m.add(turned([(r, 0.0), (r, 0.03), (0.8 * r, 0.032), (0.78 * r, 0.01), (0.0, 0.01)], o + f @ np.array([x, y, 0.0]), f[:, 2], 'Dark' if r > 0.03 else 'Copper', 20))
    for a in (0.5 * math.pi, 1.5 * math.pi):
        f, o = skirt.frame(skirt.s_at_z(1.18), a, 0.014)
        m.add(rim(rounded(0.4, 0.22, 0.02), rounded(0.35, 0.17, 0.015), 0.0, 0.014, 'Metal').moved(f, o))
        for k in range(6):
            tilt = np.array([[1, 0, 0], [0, 0.82, -0.57], [0, 0.57, 0.82]])
            m.add(box((0, 0, 0), (0.35, 0.03, 0.005), 'Dark', 0.001, tilt).moved(f, o + f @ np.array([0, -0.07 + 0.028 * k, 0.006])))

    # The base: a plate with radial ribs, coated.
    m.add(lathe([(0.0, base), (1.67, base)], 'White', 96).looking((0, 0, -1)))
    ribs = Model()
    ribs.add(box((1.12, 0, base - 0.03), (1.06, 0.035, 0.07), 'White', 0.008))
    for k in range(7):
        ribs.add(hex_bolt((0.68 + 0.14 * k, 0.035, base), (0, 0, -1), 0.011, 0.007))
        ribs.add(hex_bolt((0.68 + 0.14 * k, -0.035, base), (0, 0, -1), 0.011, 0.007))
    m.add(ribs.around(8, TAU / 16))
    m.add(lathe(chamfered([(0.57, base), (0.57, base - 0.065), (0.605, base - 0.065), (0.605, base)], 0.006), 'White', 64))
    m.add(lathe(chamfered([(1.62, base), (1.62, base - 0.05), (1.68, base - 0.05), (1.68, base + 0.02)], 0.008), 'Metal', 96))
    # The thrust structure seen from above.
    m.add(lathe([(0.0, 1.44), (1.82, 1.44)], 'Metal', 96).looking((0, 0, 1)))
    for i in range(8):
        m.add(box(polar(0.95, TAU * i / 8, 1.49), (1.7, 0.04, 0.11), 'Metal', 0.006, rot_z(TAU * i / 8)))
    m.add(lathe(chamfered([(0.3, 1.44), (0.36, 1.44), (0.36, 1.57), (0.3, 1.57)], 0.006), 'Metal', 48))
    return m


# --- HV-110: hydrogen expander ---------------------------------------------------------------


@part('engine_hv110', soot=lambda p: max(0.0, min(1.0, (-0.2 - p[2]) / 0.8)) * 0.7, views={'': ((1.0, -1.35, 0.3),), '_head': ((0.9, -1.0, 0.15), (0.05, 0, 0.35), 0.55)})
def hv110():
    m = Model()
    throat_z, rt = 0.2, 0.055
    contour = rao_bell(rt, 0.775, 1.39, 40.0, 10.0, 34)
    joint = 0.56
    m.swing(bell(contour, throat_z, 0.012, joint, [0.14, 0.26, 0.4], 96, 'Metal', 'Dark', 0.011, tubes=120))
    r = at_distance(contour, joint) + 0.012
    z = throat_z - joint
    m.swing(ring(r + 0.026, 0.026, z + 0.05, 'Metal', 80, 12))
    m.swing(bolt_ring((0, 0, z + 0.012), (0, 0, 1), r + 0.02, 60, 0.006))
    m.swing(lathe(chamfered([(r - 0.01, z - 0.014), (r + 0.034, z - 0.014), (r + 0.034, z + 0.012), (r - 0.01, z + 0.012)], 0.003), 'Metal', 80))
    for x in (0.82, 1.1, 1.34):
        q = at_distance(contour, x) + 0.01
        m.swing(lathe(chamfered([(q - 0.01, throat_z - x - 0.012), (q + 0.01, throat_z - x - 0.012), (q + 0.008, throat_z - x + 0.012), (q - 0.012, throat_z - x + 0.012)], 0.003), 'Dark', 80))
    pieces, top = chamber(rt, throat_z, 0.1, 0.1, 0.12, 0.012, 'Metal', 40, 3)
    m.swing(pieces)
    pieces, dome = injector(0.1, top + 0.012, 0.045, bolts=24)
    m.swing(pieces)
    m.add(gimbal(dome - 0.004, 0.75, 0.07))
    m.add(lathe(chamfered([(0.0, 0.75), (0.14, 0.75), (0.2, 0.765), (0.46, 0.775), (0.46, 0.8), (0.0, 0.8)], 0.004), 'Metal', 56))
    m.add(bolt_ring((0, 0, 0.775), (0, 0, -1), 0.42, 32, 0.008))
    for i in range(8):
        m.add(box(polar(0.32, TAU * (i + 0.5) / 8, 0.76), (0.26, 0.008, 0.035), 'Metal', 0.002, rot_z(TAU * (i + 0.5) / 8)))

    # Turbopumps: the hydrogen pump and turbine on one shaft, the oxygen pump geared to it.
    a, along = np.array([0.22, -0.05, 0.36]), np.array([0.0, 1.0, 0.0])
    m.swing(turned(chamfered([(0.0, -0.22), (0.045, -0.22), (0.06, -0.2), (0.06, -0.13), (0.045, -0.12), (0.045, -0.06), (0.075, -0.05), (0.075, 0.02), (0.05, 0.03), (0.05, 0.1), (0.07, 0.12),
                            (0.07, 0.2), (0.04, 0.23), (0.0, 0.23)], 0.003), a, along, 'Metal', 32))
    m.swing(volute(a + along * -0.16, -along, 0.06, 0.022, [(0.2, -0.3, 0.2), (0.16, -0.26, -0.1), polar(r + 0.02, -1.1, z + 0.05)], start=2.0))
    m.swing(box(a + (0.0, 0.0, 0.075), (0.15, 0.09, 0.2), 'Metal', 0.018))
    m.swing([hex_bolt(a + np.array([0.075, y, h]), (1, 0, 0), 0.007, 0.005) for y in (-0.035, 0.035) for h in (0.0, 0.05, 0.1, 0.15)])
    o = a + np.array([0.0, 0.14, 0.14])
    m.swing(turned(chamfered([(0.0, -0.1), (0.04, -0.1), (0.06, -0.08), (0.06, 0.02), (0.045, 0.04), (0.045, 0.08), (0.0, 0.08)], 0.003), o, along, 'Metal', 28))
    m.swing(volute(o + along * -0.02, along, 0.055, 0.02, [(0.1, 0.24, 0.5), (0.04, 0.16, dome - 0.03), (0.02, 0.06, dome - 0.03)], start=0.5))
    m.swing(pipe([a + along * -0.22, a + along * -0.28, (0.3, -0.3, 0.45), (0.3, -0.3, 0.8)], 0.042, 'Foam', 0.08, 18))
    m.swing(pipe([o + along * 0.06, o + along * 0.13, (0.24, 0.24, 0.62), (0.24, 0.24, 0.8)], 0.034, 'Metal', 0.07, 18))
    for x, y, q in ((0.3, -0.3, 0.052), (0.24, 0.24, 0.042)):
        m.swing(flange((x, y, 0.735), (0, 0, 1), 1.35 * q, 0.02, 'Metal', 10))
        m.swing([ring(q - 0.004, 0.007, 0.64 + 0.014 * k, 'Metal', 24, 8).moved(None, (x, y, 0.0)) for k in range(5)])
    # Hot hydrogen back up from the nozzle through the turbine, then into the injector.
    m.swing(pipe([polar(r + 0.02, 0.9, z + 0.05), (0.36, 0.3, 0.0), (0.33, 0.22, 0.32), a + along * 0.17 + (0.04, 0, 0)], 0.024, 'Metal', 0.09, 14))
    m.swing(pipe([a + along * 0.08 + (0, 0, -0.02), (0.14, 0.06, 0.24), (0.05, 0.14, 0.34), (0.03, 0.1, 0.42)], 0.022, 'Metal', 0.05, 14))
    m.swing(valve((-0.02, 0.22, 0.46), (0.0, 1.0, 0.1), 0.026, (-1.0, 0.1, 0.1)))
    m.swing(pipe([(-0.02, 0.2, 0.46), (-0.02, 0.1, 0.45)], 0.02, 'Metal', 0.05, 12))
    m.swing(pipe([(-0.02, 0.25, 0.465), (0.0, 0.34, 0.47), (0.12, 0.33, 0.42), a + along * 0.2], 0.018, 'Metal', 0.05, 12))
    for angle in (2.5, 4.2):
        low = polar(at_distance(contour, 0.3) + 0.04, angle, throat_z - 0.28)
        m.add(actuator(polar(0.4, angle, 0.72), low, 0.022))
        m.add(box(polar(0.4, angle, 0.755), (0.05, 0.04, 0.04), 'Metal', 0.004, rot_z(angle)))
        m.swing(box(polar(at_distance(contour, 0.3) + 0.02, angle, throat_z - 0.29), (0.06, 0.04, 0.03), 'Metal', 0.004, rot_z(angle)))
    m.add(box(polar(0.26, 3.3, 0.62), (0.1, 0.15, 0.12), 'White', 0.008, rot_z(3.3)))
    m.add(sphere_bottle(polar(0.3, 1.95, 0.62), 0.065, 'Dark'))
    m.swing(harness([polar(0.24, 3.3, 0.56), polar(0.2, 3.2, 0.46), polar(0.15, 2.9, 0.42), polar(0.14, 2.5, 0.36)], 0.007))
    m.swing(harness([polar(0.26, 3.55, 0.6), polar(0.28, 4.4, 0.6), polar(0.3, 5.2, 0.55), a + along * -0.1 + (0.04, 0, 0.05)], 0.006))
    return m


# --- Descent engines: pressure-fed, a pintle and a wide throttle range ---------------------------


def descent_engine(exit_radius, bottom, top, frame, throat, valves):
    m = Model()
    h = top - bottom
    k = exit_radius / 0.57
    throat_z = top - 0.46 * h * (1.0 if h < 1.5 else 0.93)
    contour = rao_bell(throat, exit_radius, throat_z - bottom, 42.0, 14.0, 30)
    joint = 0.28 * (throat_z - bottom)
    m.swing(bell(contour, throat_z, 0.008 * k, joint, [], 80, 'Blanket', 'Nozzle', 0.012 * k))
    for x in (0.55, 0.78, 0.97):
        q = at_distance(contour, x * (throat_z - bottom)) + 0.005 * k
        z = throat_z - x * (throat_z - bottom)
        m.swing(lathe(chamfered([(q - 0.006, z - 0.008 * k), (q + 0.008 * k, z - 0.008 * k), (q + 0.006 * k, z + 0.008 * k), (q - 0.008, z + 0.008 * k)], 0.002), 'Nozzle', 80))
    r = at_distance(contour, joint) + 0.01 * k
    m.swing(bolt_ring((0, 0, throat_z - joint + 0.02 * k), (0, 0, 1), r + 0.014 * k, 30, 0.0065 * k))
    # The chamber: an ablative liner in a glass-fibre wrap, held by straps.
    rc = 0.15 * k
    c = chamfered([(throat + 0.02 * k, throat_z - 0.1 * h), (throat + 0.05 * k, throat_z), (rc, throat_z + 0.09 * h), (rc, throat_z + 0.22 * h)], 0.02 * k)
    m.swing(lathe(c, 'Blanket', 48))
    for t in (0.1, 0.15, 0.2):
        z = throat_z + t * h
        m.swing(lathe(chamfered([(rc - 0.002, z - 0.008 * k), (rc + 0.006 * k, z - 0.008 * k), (rc + 0.006 * k, z + 0.008 * k), (rc - 0.002, z + 0.008 * k)], 0.002), 'Metal', 48))
        m.swing(box(polar(rc + 0.008 * k, 0.4, z), (0.02 * k, 0.03 * k, 0.018 * k), 'Metal', 0.003, rot_z(0.4)))
    pieces, dome = injector(rc, throat_z + 0.22 * h + 0.015 * k, 0.035 * k, bolts=20)
    m.swing(pieces)
    # The pintle's actuator on top, inside the gimbal ring.
    m.swing(cylinder((0, 0, dome - 0.01), (0, 0, dome + 0.07 * k), 0.045 * k, 'Metal', 24, 0.005))
    plate = top - 0.03 * k
    m.add(lathe(chamfered([(0.0, plate), (frame, plate), (frame, top), (0.0, top)], 0.005), 'Metal', 64))
    m.add(bolt_ring((0, 0, plate), (0, 0, -1), 0.93 * frame, 28, 0.008 * k))
    ring_z = throat_z + 0.25 * h
    ring_r = 0.6 * frame + 0.25 * rc
    m.add(lathe(chamfered([(ring_r - 0.012 * k, ring_z - 0.02 * k), (ring_r + 0.012 * k, ring_z - 0.02 * k), (ring_r + 0.012 * k, ring_z + 0.02 * k), (ring_r - 0.012 * k, ring_z + 0.02 * k),
                           (ring_r - 0.012 * k, ring_z - 0.02 * k)], 0.004, False), 'Metal', 64))
    for i in range(4):
        a = TAU * i / 4
        if i % 2:
            m.add(cylinder(polar(1.2 * rc, a, ring_z), polar(ring_r + 0.03 * k, a, ring_z), 0.016 * k, 'Metal', 16, 0.003))
        else:
            m.add(box(polar(ring_r + 0.02 * k, a, 0.5 * (ring_z + plate)), (0.03 * k, 0.07 * k, plate - ring_z + 0.04 * k), 'Metal', 0.006, rot_z(a)))
            m.add(cylinder(polar(ring_r - 0.02 * k, a, ring_z), polar(ring_r + 0.05 * k, a, ring_z), 0.018 * k, 'Metal', 16, 0.003))
    # Two propellant valves with their lines down from the tanks.
    for i in range(valves):
        a = 0.8 + TAU * i / valves
        slot = 'Metal' if i % 2 else 'Copper'
        mid = polar(0.72 * frame, a, throat_z + 0.16 * h)
        m.add(pipe([polar(0.74 * frame, a, top), mid + (0, 0, 0.05 * k), mid, polar(1.1 * rc, a, throat_z + 0.2 * h), polar(0.9 * rc, a, throat_z + 0.24 * h)], 0.019 * k, slot, 0.05 * k, 14))
        m.add(flange(polar(0.74 * frame, a, plate - 0.02 * k), (0, 0, 1), 0.034 * k, 0.014 * k, 'Metal', 6))
        m.add(valve(mid + (0, 0, 0.06 * k), (0, 0, 1), 0.026 * k, polar(1.0, a + 1.4, 0.0)))
    for a in (2.1, 3.67):
        low = polar(at_distance(contour, joint) + 0.03 * k, a, throat_z - joint + 0.03 * k)
        m.add(actuator(polar(0.86 * frame, a, plate - 0.02 * k), low, 0.02 * k))
        m.swing(box(low - polar(0.025 * k, a, 0.0), (0.06 * k, 0.04 * k, 0.03 * k), 'Metal', 0.004, rot_z(a)))
        m.add(box(polar(0.86 * frame, a, plate - 0.01 * k), (0.05 * k, 0.04 * k, 0.04 * k), 'Metal', 0.004, rot_z(a)))
    # Gold foil over the chamber's shoulder, and the cables.
    m.swing(lathe([(c[0][0] + 0.004, c[0][1] - 0.002), *[(q + 0.012 * k, z) for q, z in c[:-1]], (c[-2][0] + 0.004, c[-2][1] + 0.006)], 'Gold', 48))
    m.add(box(polar(0.66 * frame, 5.0, plate - 0.04 * k), (0.09 * k, 0.12 * k, 0.06 * k), 'White', 0.006, rot_z(5.0)))
    m.add(harness([polar(0.66 * frame, 5.0, plate - 0.07 * k), polar(0.6 * frame, 5.1, ring_z), polar(1.25 * rc, 5.3, throat_z + 0.2 * h), polar(1.1 * rc, 5.5, throat_z + 0.14 * h)], 0.006 * k))
    return m


@part('engine_ld45', soot=lambda p: max(0.0, min(1.0, (0.2 - p[2]) / 0.3)) * lerp_up(p[2], -0.9, 0.1), views={'': ((1.0, -1.35, 0.2),)})
def ld45():
    return descent_engine(0.57, -0.9, 0.5, 0.43, 0.055, 2)


@part('engine_ld120', soot=lambda p: max(0.0, min(1.0, (0.2 - p[2]) / 0.3)) * lerp_up(p[2], -1.2, 0.1), views={'': ((1.0, -1.35, 0.2),)})
def ld120():
    return descent_engine(0.87, -1.2, 0.5, 0.58, 0.085, 4)


# --- S-12: a segmented solid booster ------------------------------------------------------------


@part('srb_s12', soot=lambda p: max(0.0, min(1.0, (-5.0 - p[2]) / 0.7)), reach=0.4, rays=20,
      views={'': ((1.0, -1.35, 0.15),), '_aft': ((1.0, -1.2, -0.45), (0, 0, -5.3), 1.0), '_nose': ((-1.0, -1.2, 0.3), (0, 0, 5.0), 1.2)})
def s12():
    m = Model()
    r = 0.585
    case = [(r, -4.95), (r, 4.75)]
    m.add(lathe([(r, z) for z in np.linspace(-4.95, 4.75, 12)], 'Paint', 64))
    for z in (-4.95, -2.5, 0.0, 2.5, 4.75):
        # Field joints: a clevis band, its pins, and the weather seal.
        m.add(lathe(chamfered([(r - 0.01, z - 0.075), (r + 0.012, z - 0.075), (r + 0.012, z - 0.008), (r + 0.005, z - 0.004), (r + 0.005, z + 0.004), (r + 0.012, z + 0.008), (r + 0.012, z + 0.075),
                               (r - 0.01, z + 0.075)], 0.003), 'Metal', 64))
        m.add([cylinder(polar(r + 0.008, TAU * i / 40, z - 0.04), polar(r + 0.02, TAU * i / 40, z - 0.04), 0.009, 'Metal', 10, 0.002) for i in range(40)])
    # Roll marks and the band.
    curve = Curve(case)
    for i in range(2):
        a = math.pi * i + 0.5 * math.pi
        m.add(panel(curve, curve.s_at_z(3.25), curve.s_at_z(4.2), a, a + 0.5 * math.pi, 0.002, 'Dark', 0.0008, 0.1))
        m.add(panel(curve, curve.s_at_z(2.62), curve.s_at_z(3.25), a - 0.5 * math.pi, a, 0.002, 'Dark', 0.0008, 0.1))
    m.add(lathe([(r, 4.35), (r + 0.0025, 4.352), (r + 0.0025, 4.448), (r, 4.45)], 'Red', 64))
    # The tunnel for the wiring, with its straps.
    m.add(bar([(0.055, 0.0), (0.055, 0.035), (0.04, 0.05), (-0.04, 0.05), (-0.055, 0.035), (-0.055, 0.0)], -4.85, 4.65, 'Paint').moved(None, (0, r - 0.004, 0)))
    for z in np.arange(-4.4, 4.6, 0.62):
        m.add(box((0, r + 0.022, z), (0.15, 0.058, 0.03), 'Metal', 0.004))
        m.add([hex_bolt((x, r + 0.012, z), (0, 1, 0), 0.007, 0.005) for x in (-0.066, 0.066)])
    # Forward skirt and nose.
    nose = [(r, 4.82), (r + 0.006, 4.84), (r + 0.006, 5.1)]
    for i in range(1, 25):
        t = math.sin(0.5 * math.pi * i / 24)
        nose.append(((r + 0.006) * math.sqrt(max(1.0 - t ** 1.75, 0.0)) if i < 24 else 0.0, 5.1 + 0.9 * t))
    m.add(lathe(nose, 'Paint', 64))
    m.add(lathe(chamfered([(r - 0.01, 5.07), (r + 0.011, 5.07), (r + 0.011, 5.11), (r - 0.01, 5.11)], 0.003), 'Metal', 64))
    m.add([hex_bolt(polar(r + 0.006, TAU * i / 32, 4.95), polar(1.0, TAU * i / 32, 0), 0.009, 0.005) for i in range(32)])
    # Separation motors, pointing away from the core (which is at -x).
    for a in (-0.35, 0.35):
        for z, up in ((5.28, 0.25), (-5.18, -0.1)):
            at = polar(0.55 if z > 0 else 0.56, math.pi + a, z)
            d = polar(1.0, math.pi + a, up)
            m.add(turned([(0.05, -0.1), (0.05, 0.05), (0.06, 0.07), (0.06, 0.085), (0.045, 0.085), (0.02, 0.02), (0.0, 0.02)], at, d, 'Metal', 20))
    # Fittings that carry it.
    for z in (3.9, -4.3):
        m.add(lathe(chamfered([(r - 0.01, z - 0.07), (r + 0.015, z - 0.07), (r + 0.015, z + 0.07), (r - 0.01, z + 0.07)], 0.005), 'Metal', 64))
        m.add([hex_bolt(polar(r + 0.015, TAU * i / 24, z + dz), polar(1.0, TAU * i / 24, 0), 0.009, 0.006) for i in range(24) for dz in (-0.045, 0.045)])
        for y in (-0.13, 0.13):
            m.add(box((-r - 0.01, y, z), (0.08, 0.05, 0.12), 'Metal', 0.01))
    # Aft skirt, and the nozzle on its flexible bearing.
    m.add(lathe(chamfered([(r - 0.005, -5.02), (r + 0.012, -5.06), (0.598, -5.5), (0.6, -5.6), (0.575, -5.6), (0.565, -5.45), (0.54, -5.3)], 0.006), 'Paint', 64))
    m.add(lathe(chamfered([(0.57, -5.56), (0.606, -5.56), (0.606, -5.62), (0.565, -5.62)], 0.005), 'Metal', 64))
    for i in range(16):
        m.add(box(polar(r + 0.012, TAU * (i + 0.5) / 16, -5.28), (0.02, 0.03, 0.42), 'Metal', 0.004, rot_z(TAU * (i + 0.5) / 16)))
    m.add(lathe([(0.0, -5.28), (0.3, -5.3), (0.56, -5.33)], 'Blanket', 48).looking((0, 0, -1)))
    contour = rao_bell(0.13, 0.37, 0.6, 28.0, 12.0, 16)
    m.add(bell(contour, -5.4, 0.022, None, [0.5], 56, 'Dark', 'Dark', 0.012))
    m.add(lathe([(0.34, -5.32), (0.33, -5.36), (0.3, -5.38), (0.295, -5.41), (0.265, -5.43), (0.26, -5.46), (0.2, -5.5)], 'Blanket', 48))
    for a in (0.8, 0.8 + 0.5 * math.pi):
        m.add(actuator(polar(0.5, a, -5.36), polar(at_distance(contour, 0.42) + 0.04, a, -5.8), 0.022))
    return m


# --- C-1 capsule ----------------------------------------------------------------------------------


@part('pod_c1', reach=0.5, rays=32, views={'': ((1.0, -0.55, 0.32),), '_side': ((0.5, 1.2, 0.5),), '_hatch': ((1.0, -0.25, 0.45), (1.1, 0, 0.1), 0.8)})
def pod_c1():
    m = Model()
    cone = Curve([(1.835, -0.84), (0.765, 0.86)])
    at = cone.s_at_z
    m.add(lathe([(0.0, -1.0), (1.7, -1.0), (1.79, -0.985), (1.835, -0.95), (1.835, -0.84), (0.765, 0.86)], 'Dark', 96))
    m.add(lathe(chamfered([(1.8, -0.945), (1.85, -0.945), (1.85, -0.865), (1.82, -0.845)], 0.006), 'Metal', 96))
    m.add([box(polar(1.845, TAU * (i + 0.5) / 12, -0.905), (0.02, 0.12, 0.05), 'Dark', 0.004, rot_z(TAU * (i + 0.5) / 12)) for i in range(12)])
    rows = (at(-0.835), at(-0.6), at(-0.14), at(0.36), at(0.855))
    counts = (24, 20, 16, 12)
    for k in range(4):
        for i in range(counts[k]):
            a = TAU * (i + (0.5 if k % 2 else 0.0)) / counts[k]
            gap = 0.0045 / cone.at(0.5 * (rows[k] + rows[k + 1]))[0]
            m.add(panel(cone, rows[k] + 0.004, rows[k + 1] - 0.004, a + gap, a + TAU / counts[k] - gap, 0.016, 'Paint' if k else 'Tiles', 0.0035, 0.11))
            for t in (0.16, 0.84) if k else ():
                for sp in (rows[k] + 0.06, rows[k + 1] - 0.06):
                    f, o = cone.frame(sp, a + t * TAU / counts[k], 0.0158)
                    m.add(lathe([(0.013, 0.0), (0.011, 0.0012), (0.0, 0.0012)], 'Metal', 10).moved(f, o))

    # Hatch.
    f, o = cone.frame(at(0.0), 0.0, 0.014)
    m.add(rim(rounded(0.78, 0.96, 0.16, 8), rounded(0.68, 0.86, 0.12, 8), -0.01, 0.03, 'Metal', 0.006).moved(f, o))
    m.add(extrude_outline(rounded(0.665, 0.845, 0.115, 8), -0.01, 0.022, 'Paint', 0.006).moved(f, o))
    m.add(rim(rounded(0.27, 0.27, 0.134, 8), rounded(0.2, 0.2, 0.099, 8), 0.02, 0.036, 'Metal', 0.004).moved(f, o + f @ np.array([0, 0.18, 0])))
    m.add(extrude_outline(rounded(0.205, 0.205, 0.1, 8), 0.02, 0.026, 'Glass').moved(f, o + f @ np.array([0, 0.18, 0])))
    m.add(pipe([(-0.1, -0.16, 0.02), (-0.1, -0.16, 0.06), (0.1, -0.16, 0.06), (0.1, -0.16, 0.02)], 0.011, 'Red', 0.02, 10).moved(f, o))
    m.add(cylinder(o + f @ np.array([0.2, -0.25, 0.02]), o + f @ np.array([0.2, -0.25, 0.034]), 0.04, 'Metal', 24, 0.004))
    for y in (-0.27, 0.0, 0.27):
        m.add(box((-0.39, y, 0.03), (0.1, 0.09, 0.035), 'Metal', 0.006).moved(f, o))
        m.add(cylinder(o + f @ np.array([-0.39, y - 0.06, 0.05]), o + f @ np.array([-0.39, y + 0.06, 0.05]), 0.014, 'Metal', 14, 0.003))
    m.add([hex_bolt(o + f @ np.array([x, y, 0.03]), f[:, 2], 0.008, 0.005) for y in (-0.455, 0.455) for x in np.linspace(-0.2, 0.2, 5)])
    # Windows.
    for window in cabin.C1_WINDOWS:  # where the cabin has them
        f, o = window.m, window.o + window.m[:, 2] * 0.014
        m.add(rim(window.outline(0.05), window.outline(), -0.01, 0.026, 'Dark', 0.006).moved(f, o))
        m.add(extrude_outline(window.outline(0.004), -0.01, 0.006, 'Glass').moved(f, o))
        x, y = 0.5 * window.w + 0.025, 0.5 * window.h + 0.025
        bolts = [(i * x, j * 0.39 * window.h) for i in (-1, 1) for j in (-1, 0, 1)] + [(i * 0.27 * window.w, j * y) for i in (-1, 1) for j in (-1, 1)]
        m.add([hex_bolt(o + f @ np.array([i, j, 0.026]), f[:, 2], 0.007, 0.004) for i, j in bolts])
    # Thruster pods.
    for i in range(4):
        a = TAU * (i + 0.5) / 4
        f, o = cone.frame(at(-0.38), a, 0.014)
        m.add(extrude_outline(rounded(0.56, 0.34, 0.08, 6), -0.01, 0.028, 'Paint', 0.012).moved(f, o))
        for x, y, wide, high in ((-0.165, 0.0, 0.085, 0.052), (0.165, 0.0, 0.085, 0.052), (0.0, -0.075, 0.05, 0.068), (0.0, 0.085, 0.05, 0.058)):
            outer = [(wide * math.cos(TAU * j / 28), high * math.sin(TAU * j / 28)) for j in range(28)]
            inner = [(0.84 * u, 0.84 * w) for u, w in outer]
            m.add(rim(outer, inner, 0.02, 0.036, 'Nozzle', 0.003).moved(f, o + f @ np.array([x, y, 0.0])))
            m.add(extrude_outline(inner, 0.02, 0.0295, 'Rubber').moved(f, o + f @ np.array([x, y, 0.0])))
        m.add([hex_bolt(o + f @ np.array([x, y, 0.028]), f[:, 2], 0.007, 0.004) for x in (-0.25, 0.25) for y in (-0.11, 0.0, 0.11)])
    # The umbilical fairing, antennas, star trackers, lifting points.
    f, o = cone.frame(at(-0.6), math.pi, 0.012)
    m.add(extrude_outline([(-0.2, -0.2), (0.2, -0.2), (0.15, 0.22), (-0.15, 0.22)], -0.02, 0.09, 'Paint', 0.03).moved(f, o))
    m.add([turned([(q, 0.0), (q, 0.02), (0.8 * q, 0.022), (0.78 * q, 0.006), (0.0, 0.006)], o + f @ np.array([x, y, 0.085]), f[:, 2], 'Dark', 18) for x, y, q in ((-0.07, 0.0, 0.035), (0.05, 0.05, 0.028), (0.06, -0.07, 0.028))])
    for a in (0.5 * math.pi, 1.5 * math.pi):
        f, o = cone.frame(at(0.2), a, 0.014)
        m.add(extrude_outline(rounded(0.3, 0.42, 0.05, 5), -0.01, 0.012, 'White', 0.005).moved(f, o))
        m.add([hex_bolt(o + f @ np.array([x, y, 0.012]), f[:, 2], 0.006, 0.004) for x in (-0.125, 0.125) for y in (-0.18, -0.06, 0.06, 0.18)])
        f, o = cone.frame(at(0.64), a, 0.014)
        m.add(turned([(0.075, -0.01), (0.075, 0.03), (0.055, 0.034), (0.05, 0.0), (0.0, 0.0)], o, f[:, 2], 'Dark', 24))
        m.add(turned([(0.05, 0.001), (0.0, 0.006)], o, f[:, 2], 'Glass', 24))
    for a in (0.42, -0.42, math.pi):
        for s0, s1 in ((at(-0.1), at(0.28)), ) if a != math.pi else ((at(-0.1), at(0.3)), ):
            f0, o0 = cone.frame(s0, a, 0.014)
            f1, o1 = cone.frame(s1, a, 0.014)
            m.add(pipe([o0, o0 + f0[:, 2] * 0.06, o1 + f1[:, 2] * 0.06, o1], 0.011, 'Metal', 0.02, 10))

    # The forward bay: covers over the parachutes, then the docking ring.
    m.add(lathe(chamfered([(0.76, 0.85), (0.775, 0.86), (0.765, 0.9), (0.72, 0.95), (0.55, 1.0), (0.47, 1.02)], 0.01), 'Metal', 72))
    top = Curve([(0.765, 0.9), (0.72, 0.95), (0.55, 1.0), (0.47, 1.02)])
    for i in range(6):
        m.add(panel(top, 0.02, top.length - 0.01, TAU * i / 6 + 0.02, TAU * (i + 1) / 6 - 0.02, 0.012, 'Paint', 0.003, 0.06))
        f, o = top.frame(0.5 * top.length, TAU * i / 6, 0.0)
        m.add(box((0, 0, 0.018), (0.05, 0.2, 0.018), 'Metal', 0.004).moved(f, o))
    m.add(lathe(chamfered([(0.49, 1.0), (0.49, 1.045), (0.42, 1.05), (0.42, 1.1), (0.345, 1.1), (0.325, 1.03), (0.0, 1.03)], 0.006), 'Metal', 72))
    m.add(bolt_ring((0, 0, 1.045), (0, 0, 1), 0.455, 36, 0.008))
    for i in range(12):
        m.add(box(polar(0.43, TAU * (i + 0.5) / 12, 1.075), (0.03, 0.045, 0.035), 'Dark', 0.004, rot_z(TAU * (i + 0.5) / 12)))
    m.add(lathe(chamfered([(0.27, 1.03), (0.27, 1.06), (0.0, 1.07)], 0.01), 'Paint', 48))
    m.add(pipe([(-0.1, 0.0, 1.055), (-0.1, 0.0, 1.1), (0.1, 0.0, 1.1), (0.1, 0.0, 1.055)], 0.01, 'Red', 0.02, 10))
    return m


# The insides, from the seats: the game shows them instead of the hull when the camera is in there.
for pod, (inside, *_) in cabin.CABINS.items():
    part(pod + '_cabin', reach=0.45, rays=32, inner=0.25, views={})(inside)
part('cockpit_fc1_cabin', reach=0.30, rays=32, inner=0.25, views={})(cockpit.fighter_cockpit)
part('cockpit_fc1', reach=0.45, rays=32, views={})(cockpit.fighter_hull)
for plane_part, made in plane.PLANE_PARTS.items():
    part(plane_part, reach=0.45, rays=32, views={})(made)


# --- P-1 probe core ----------------------------------------------------------------------------------


@part('probe_p1', reach=0.2, rays=40, views={'': ((1.0, -1.2, 0.7),), '_low': ((-1.0, -0.8, 0.15),)})
def probe_p1():
    m = Model()
    apothem = 0.5
    corner = apothem / math.cos(math.pi / 8)
    outline = [(corner * math.cos(TAU * (i + 0.5) / 8), corner * math.sin(TAU * (i + 0.5) / 8)) for i in range(8)]
    m.add(extrude_outline(outline, -0.2, 0.2, 'Metal', 0.008))
    # Launch rings above and below.
    for s in (-1, 1):
        m.add(lathe(chamfered([(0.5, s * 0.19), (0.6, s * 0.215), (0.6, s * 0.25), (0.52, s * 0.25), (0.5, s * 0.205), (0.5, s * 0.19)], 0.004), 'Metal', 72))
        m.add(bolt_ring((0, 0, s * 0.216), (0, 0, -s), 0.57, 40, 0.007))
        m.add([box(polar(0.545, TAU * (i + 0.5) / 8, s * 0.2), (0.08, 0.03, 0.05), 'Metal', 0.004, rot_z(TAU * (i + 0.5) / 8)) for i in range(8)])
    side = 2.0 * apothem * math.tan(math.pi / 8)
    for i in range(8):
        a = TAU * i / 8
        f = np.column_stack([polar(1.0, a + 0.5 * math.pi, 0.0), (0, 0, 1.0), polar(1.0, a, 0.0)])
        o = polar(apothem, a, 0.0)
        # Corner posts.
        m.add(box(polar(corner - 0.004, a + TAU / 16, 0.0), (0.035, 0.05, 0.4), 'Metal', 0.005, rot_z(a + TAU / 16)))
        if i % 2 == 0:
            m.add(foil(f, o + f @ np.array([0, 0, 0.004]), side - 0.05, 0.35, 'Gold', seed=i + 3))
            m.add([turned([(0.012, 0.0), (0.012, 0.004), (0.004, 0.007), (0.0, 0.007)], o + f @ np.array([x, y, 0.02]), f[:, 2], 'White', 12) for x in (-0.14, 0.14) for y in (-0.13, 0.13)])
        elif i in (1, 5):
            # A radiator with louvres.
            m.add(extrude_outline(rounded(side - 0.06, 0.33, 0.012, 3), 0.0, 0.012, 'White', 0.003).moved(f, o))
            m.add(rim(rounded(0.3, 0.24, 0.01, 3), rounded(0.275, 0.215, 0.006, 3), 0.01, 0.034, 'Metal', 0.002).moved(f, o))
            tilt = np.array([[1, 0, 0], [0, 0.6, -0.8], [0, 0.8, 0.6]])
            m.add([box((0, 0, 0), (0.272, 0.024, 0.002), 'Metal', 0.0006, tilt).moved(f, o + f @ np.array([0, -0.095 + 0.019 * k, 0.022])) for k in range(11)])
        else:
            # An equipment bay: boxes, connectors, a thruster pair.
            m.add(extrude_outline(rounded(side - 0.06, 0.33, 0.012, 3), 0.0, 0.01, 'Dark', 0.003).moved(f, o))
            m.add(box((-0.08, 0.05, 0.03), (0.16, 0.14, 0.05), 'White', 0.005).moved(f, o))
            m.add(box((0.1, -0.06, 0.025), (0.1, 0.16, 0.04), 'Metal', 0.005).moved(f, o))
            m.add([turned([(0.013, 0.0), (0.013, 0.018), (0.01, 0.02), (0.0, 0.02)], o + f @ np.array([-0.13 + 0.035 * k, -0.07, 0.01]), f[:, 2], 'Copper', 14) for k in range(4)])
            m.add(harness([o + f @ np.array([-0.13 + 0.035 * 1, -0.07, 0.03]), o + f @ np.array([-0.09, -0.07, 0.055]), o + f @ np.array([0.0, -0.1, 0.05]), o + f @ np.array([0.06, -0.06, 0.035])], 0.005))
            m.add(harness([o + f @ np.array([-0.025, -0.07, 0.03]), o + f @ np.array([-0.02, -0.03, 0.05]), o + f @ np.array([-0.05, 0.0, 0.04])], 0.005))
            for y in (-1, 1):
                d = f @ np.array([0.0, y, 0.45])
                m.add(turned([(0.008, 0.0), (0.01, 0.012), (0.022, 0.034), (0.019, 0.034), (0.006, 0.014), (0.0, 0.014)], o + f @ np.array([0.1, 0.105 + 0.028 * y, 0.03]), d, 'Nozzle', 16))
            m.add(box((0.1, 0.105, 0.02), (0.05, 0.06, 0.03), 'Metal', 0.004).moved(f, o))
    # The top deck: antennas, star trackers, wheel covers (inside the ring).
    m.add(foil(np.eye(3), (0, 0, 0.2), 0.7, 0.7, 'Gold', seed=21))
    m.add(lathe([(0.0, 0.203), (0.5, 0.203)], 'Gold', 48).looking((0, 0, 1)))
    m.add(turned([(0.11, 0.0), (0.11, 0.012), (0.1, 0.016), (0.0, 0.016)], (0.0, 0.0, 0.203), (0, 0, 1), 'White', 40))
    for a in (0.6, 2.7, 4.8):
        m.add(turned([(0.075, 0.0), (0.075, 0.02), (0.06, 0.034), (0.02, 0.038), (0.0, 0.038)], polar(0.3, a, 0.203), (0, 0, 1), 'Metal', 32))
    for a in (1.65, 3.75):
        m.add(box(polar(0.3, a, 0.222), (0.12, 0.09, 0.04), 'White', 0.006, rot_z(a)))
        m.add(turned([(0.03, 0.0), (0.038, 0.03), (0.034, 0.03), (0.022, 0.0), (0.0, 0.0)], polar(0.365, a, 0.222), polar(1.0, a, 0.25), 'Dark', 20))
    m.add(lathe([(0.0, -0.203), (0.5, -0.203)], 'Gold', 48).looking((0, 0, -1)))
    return m


# --- Heat shields ---------------------------------------------------------------------------------------


def tiled(curve, s0, s1, size, gap, lift, slot, bevel=0.006):
    """Rings of tiles over a curve."""
    out = []
    rings = max(int(round((s1 - s0) / size)), 1)
    for k in range(rings):
        a, b = s0 + (s1 - s0) * k / rings, s0 + (s1 - s0) * (k + 1) / rings
        r = curve.at(0.5 * (a + b))[0]
        count = max(int(round(TAU * r / size)), 3)
        for i in range(count):
            t = TAU * (i + (0.5 if k % 2 else 0.0)) / count
            g = 0.5 * gap / max(r, 0.05)
            out.append(panel(curve, a + 0.5 * gap, b - 0.5 * gap, t + g, t + TAU / count - g, lift, slot, bevel, 0.16))
    return out


def dish(radius, bottom, edge, top, shoulder, points=24):
    """A spherical face and its rounded shoulder: (radius, z) from the middle outwards."""
    inner = radius - shoulder
    sag = edge - bottom
    sphere = (inner ** 2 + sag ** 2) / (2.0 * sag)
    out = []
    for i in range(points + 1):
        r = inner * i / points
        out.append((r, bottom + sphere - math.sqrt(sphere ** 2 - r ** 2)))
    start = math.asin(inner / sphere)
    for i in range(1, 7):
        a = start + (0.5 * math.pi - start) * i / 6
        out.append((inner + shoulder * (math.sin(a) - math.sin(start)) / (1.0 - math.sin(start)), edge + shoulder * (math.cos(start) - math.cos(a))))
    out.append((radius, top))
    return out


@part('heatshield_h37', reach=0.2, rays=24, views={'': ((0.6, -1.0, -0.9),), '_top': ((0.6, -1.0, 0.9),)})
def h37():
    m = Model()
    face = dish(1.832, -0.183, 0.02, 0.2, 0.11)
    m.add(lathe(face, 'Dark', 96).looking((0, 0, -1)))
    curve = Curve(face)
    m.add(tiled(curve, 0.0, curve.s_at_r(1.72), 0.245, 0.007, 0.017, 'Ablator'))
    for i in range(32):
        m.add(panel(curve, curve.s_at_r(1.72) + 0.004, curve.length - 0.02, TAU * i / 32 + 0.002, TAU * (i + 1) / 32 - 0.002, 0.017, 'Ablator', 0.005, 0.1))
    # The carrier behind: a ribbed plate with the pads and bolts that hold the capsule.
    m.add(lathe(chamfered([(0.0, 0.15), (1.66, 0.15), (1.7, 0.2), (1.832, 0.2)], 0.008), 'Metal', 96).looking((0, 0, 1)))
    for i in range(12):
        m.add(box(polar(0.95, TAU * i / 12, 0.165), (1.3, 0.025, 0.03), 'Metal', 0.004, rot_z(TAU * i / 12)))
    m.add([lathe(chamfered([(r - 0.015, 0.15), (r - 0.015, 0.182), (r + 0.015, 0.182), (r + 0.015, 0.15)], 0.004), 'Metal', 72) for r in (0.35, 0.95, 1.55)])
    for i in range(6):
        m.add(cylinder(polar(1.35, TAU * (i + 0.5) / 6, 0.15), polar(1.35, TAU * (i + 0.5) / 6, 0.2), 0.08, 'White', 28, 0.008))
    return m


@part('heatshield_h90', reach=0.35, rays=20, views={'': ((0.6, -1.0, -0.9),), '_top': ((0.6, -1.0, 0.9),)})
def h90():
    m = Model()
    face = dish(4.475, -0.232, 0.05, 0.22, 0.14, 30)
    m.add(lathe(face, 'Dark', 128).looking((0, 0, -1)))
    curve = Curve(face)
    m.add(tiled(curve, 0.0, curve.s_at_r(4.33), 0.5, 0.009, 0.02, 'Ablator'))
    for i in range(64):
        m.add(panel(curve, curve.s_at_r(4.33) + 0.005, curve.length - 0.02, TAU * i / 64 + 0.0012, TAU * (i + 1) / 64 - 0.0012, 0.02, 'Ablator', 0.006, 0.2))
    # Behind: a shell of white blanket on radial ribs, two rings, and the one that carries the lander.
    back = [(0.0, -0.03), (1.6, 0.0), (4.3, 0.15), (4.475, 0.22)]
    m.add(lathe(back, 'Blanket', 128).looking((0, 0, 1)))
    for i in range(24):
        a = TAU * i / 24
        p0, p1 = polar(1.85, a, 0.04), polar(4.28, a, 0.17)
        m.add(sweep([p0, p1], 0.028, 'Metal', 8))
        m.add([hex_bolt(p0 + (p1 - p0) * t + (0, 0, 0.026), (0, 0, 1), 0.012, 0.007) for t in (0.1, 0.35, 0.6, 0.85)])
    for r, z in ((2.7, 0.08), (3.55, 0.13)):
        m.add(ring(r, 0.03, z, 'Metal', 96, 8))
    m.add(lathe(chamfered([(1.76, 0.0), (1.76, 0.25), (1.85, 0.25), (1.85, 0.02)], 0.008), 'Metal', 96))
    m.add(bolt_ring((0, 0, 0.1), (0, 0, 1), 1.92, 48, 0.014))
    m.add(lathe(chamfered([(4.36, 0.17), (4.36, 0.24), (4.44, 0.24), (4.46, 0.2)], 0.008), 'Metal', 128))
    for i in range(8):
        a = TAU * (i + 0.5) / 8
        m.add(box(polar(1.95, a, 0.11), (0.22, 0.16, 0.16), 'Metal', 0.012, rot_z(a)))
        m.add(cylinder(polar(1.95, a, 0.18), polar(1.95, a, 0.25), 0.05, 'Dark', 20, 0.005))
    return m


# --- Decouplers --------------------------------------------------------------------------------------------


@part('decoupler_sd37', reach=0.25, rays=24, views={'': ((1.0, -1.35, 0.6),), '_close': ((1.0, -0.1, 0.12), (1.85, 0, 0), 0.5)})
def sd37():
    m = Model()
    r = 1.825
    # Two rings with the cutting charge's groove between them; hollow.
    m.add(lathe(chamfered([(r, -0.21), (r, 0.035), (r - 0.012, 0.045), (r - 0.012, 0.06), (r, 0.07), (r, 0.21)], 0.004), 'Paint', 96))
    m.add(lathe([(r - 0.03, -0.25), (r - 0.03, 0.25)], 'Metal', 96))
    m.pieces[-1].inside = True
    for z0, z1 in ((-0.25, -0.2), (0.2, 0.25)):
        m.add(lathe(chamfered([(1.72, z0), (1.85, z0), (1.85, z1), (1.72, z1), (1.72, z0)], 0.005, False), 'Metal', 96))
    m.add([hex_bolt(polar(1.85, TAU * (i + 0.5) / 90, z), polar(1.0, TAU * (i + 0.5) / 90, 0.0), 0.011, 0.007) for i in range(90) for z in (-0.225, 0.225)])
    # Hat stringers.
    for i in range(48):
        a = TAU * (i + 0.5) / 48
        m.add(box(polar(r + 0.006, a, -0.085), (0.026, 0.045, 0.22), 'Paint', 0.006, rot_z(a)))
        m.add(box(polar(r + 0.006, a, 0.138), (0.026, 0.045, 0.115), 'Paint', 0.006, rot_z(a)))
    # Detonators, and the pushers and springs inside.
    for i in range(8):
        a = TAU * i / 8
        f = rot_z(a)
        m.add(box(polar(r + 0.016, a, 0.052), (0.04, 0.15, 0.11), 'Metal', 0.008, f))
        m.add(cylinder(polar(r + 0.034, a, 0.052) - f @ np.array([0, 0.1, 0]), polar(r + 0.034, a, 0.052) + f @ np.array([0, 0.1, 0]), 0.018, 'Red', 16, 0.003))
        if i % 2 == 0:
            m.add(cylinder(polar(1.66, a + 0.2, -0.22), polar(1.66, a + 0.2, 0.08), 0.06, 'White', 24, 0.006))
            m.add(cylinder(polar(1.66, a + 0.2, 0.08), polar(1.66, a + 0.2, 0.24), 0.032, 'Metal', 20, 0.004))
            m.add(box(polar(1.74, a + 0.2, -0.05), (0.12, 0.05, 0.26), 'Metal', 0.006, rot_z(a + 0.2)))
    m.add(harness([polar(1.775, TAU * i / 40, 0.02) for i in range(41)], 0.012, ties=True))
    return m


@part('decoupler_rd1', reach=0.2, rays=32, views={'': ((1.0, -1.35, 0.4),)})
def rd1():
    # A pylon along z: core at -x, booster at +x.
    m = Model()
    m.add(bar(rounded(0.2, 0.26, 0.05, 5), -0.62, 0.62, 'Paint'))
    for s in (-1, 1):
        # Streamlined ends.
        m.add(loft([(rounded(0.2, 0.26, 0.05, 5), math.sqrt(max(1.0 - t ** 2.2, 0.0)), s * (0.615 + 0.185 * t)) for t in (0.0, 0.15, 0.3, 0.45, 0.6, 0.72, 0.82, 0.9, 0.96, 0.99)], 'Paint'))
        m.add(box((0, 0, 0.6 * s), (0.212, 0.272, 0.03), 'Metal', 0.008))
        z = 0.42 * s
        for side, slot in ((-1, 'Metal'), (1, 'Metal')):
            m.add(box((side * 0.125, 0, z), (0.05, 0.34, 0.22), slot, 0.01))
            m.add([hex_bolt((side * 0.15, y, z + dz), (side, 0, 0), 0.014, 0.01) for y in (-0.14, 0.14) for dz in (-0.08, 0.08)])
        # The ball fitting and its explosive bolt, on the side that lets go.
        m.add(cylinder((-0.25, 0, z), (-0.13, 0, z), 0.055, 'Metal', 24, 0.006))
        m.add(cylinder((-0.2, 0, z), (-0.17, 0, z), 0.08, 'Red', 24, 0.005))
        m.add(cylinder((0.13, 0, z), (0.25, 0, z), 0.05, 'Metal', 24, 0.006))
        for y in (-1, 1):
            m.add(strut((-0.22, 0.2 * y, z - 0.16 * s), (0.22, 0.14 * y, z - 0.3 * s), 0.018))
            m.add(box((-0.235, 0.2 * y, z - 0.16 * s), (0.03, 0.08, 0.08), 'Metal', 0.006))
            m.add(box((0.235, 0.14 * y, z - 0.3 * s), (0.03, 0.07, 0.07), 'Metal', 0.006))
    # Pusher springs and the cable between.
    m.add(cylinder((-0.24, 0, 0), (0.12, 0, 0), 0.045, 'White', 24, 0.005))
    m.add([ring(0.05, 0.008, -0.22 + 0.022 * k, 'Metal', 24, 8).moved(rotation((0, 0, 1), (1, 0, 0))) for k in range(5)])
    m.add(harness([(0.06, 0.135, 0.5), (0.06, 0.15, 0.3), (0.0, 0.15, 0.0), (0.06, 0.15, -0.3), (0.06, 0.135, -0.5)], 0.01))
    return m


# --- Parachute packs --------------------------------------------------------------------------------------------


def parachute_pack(mortar, slot):
    m = Model()
    m.add(lathe(chamfered([(0.0, 0.0), (0.35, 0.0), (0.35, 0.035), (0.335, 0.04), (0.33, 0.05)], 0.004), 'Metal', 64))
    m.add(bolt_ring((0, 0, 0.038), (0, 0, 1), 0.338, 24, 0.008))
    wall = Curve([(0.33, 0.045), (0.3, 0.3)])
    m.add(lathe([tuple(q) for q in wall.p] + [(0.285, 0.325), (0.12, 0.36)], 'Dark', 64))
    for i in range(6):
        a0, a1 = TAU * i / 6 + 0.03, TAU * (i + 1) / 6 - 0.03
        m.add(panel(wall, 0.01, wall.length - 0.006, a0, a1, 0.012, slot, 0.003, 0.05))
        # Bridle straps over the lid, sewn down with loops.
        a = TAU * i / 6
        f, o = wall.frame(0.5 * wall.length, a, 0.012)
        m.add(box((0, 0, 0.003), (0.045, 0.25, 0.008), 'Fabric', 0.002).moved(f, o))
        m.add(sweep([polar(0.306, a, 0.302), polar(0.29, a, 0.332), polar(0.22, a, 0.352), polar(0.14, a, 0.366)], 0.011, 'Fabric', 8))
        m.add(box((0, -0.07, 0.01), (0.06, 0.035, 0.018), 'Metal', 0.003).moved(f, o))
    # The folded canopy under its cover, or the mortar's lid.
    if mortar:
        m.add(lathe(chamfered([(0.16, 0.34), (0.16, 0.46), (0.145, 0.475), (0.1, 0.49), (0.0, 0.495)], 0.006), 'White', 48))
        m.add(lathe(chamfered([(0.15, 0.415), (0.17, 0.415), (0.17, 0.445), (0.15, 0.445)], 0.003), 'Metal', 48))
        m.add([hex_bolt(polar(0.17, TAU * i / 12, 0.43), polar(1.0, TAU * i / 12, 0.0), 0.008, 0.006) for i in range(12)])
    else:
        bag = [(0.27, 0.33), (0.265, 0.36), (0.24, 0.395), (0.2, 0.42), (0.17, 0.43), (0.13, 0.47), (0.1, 0.485), (0.0, 0.49)]
        piece = lathe(bag, 'Fabric', 72)
        radius = np.hypot(piece.v[:, 0], piece.v[:, 1])
        angle = np.arctan2(piece.v[:, 1], piece.v[:, 0])
        swell = 1.0 + 0.035 * np.abs(np.sin(6.0 * angle)) * (radius > 0.05)
        piece.v[:, 0] *= swell
        piece.v[:, 1] *= swell
        m.add(piece)
        m.add(lathe(chamfered([(0.1, 0.47), (0.115, 0.475), (0.115, 0.488), (0.0, 0.5)], 0.003), 'Metal', 32))
    m.add(box(polar(0.345, 0.5, 0.1), (0.05, 0.1, 0.08), 'White', 0.006, rot_z(0.5)))
    m.add(harness([polar(0.35, 0.5, 0.07), polar(0.37, 0.8, 0.055), polar(0.36, 1.4, 0.055), polar(0.345, 1.6, 0.05)], 0.007))
    return m


@part('parachute_p35', reach=0.15, rays=40, views={'': ((1.0, -1.35, 0.6),)})
def p35():
    return parachute_pack(False, 'Paint')


@part('parachute_m40', reach=0.15, rays=40, views={'': ((1.0, -1.35, 0.6),)})
def m40():
    return parachute_pack(True, 'Paint')


# --- L-3 landing leg ------------------------------------------------------------------------------------------------


@part('leg_l3', reach=0.2, rays=32, views={'': ((1.0, -1.35, 0.25),), '_foot': ((1.0, -1.2, 0.35), (0, 0, -1.7), 0.5)})
def l3():
    m = Model()
    # The mast on two brackets; the foot that slides in it is l3_foot().
    m.add(cylinder((0, 0, -0.75), (0, 0, 0.98), 0.085, 'White', 32, 0.01))
    for z in (-0.72, -0.35, 0.1, 0.55, 0.94):
        m.add(lathe(chamfered([(0.08, z - 0.03), (0.1, z - 0.03), (0.1, z + 0.03), (0.08, z + 0.03)], 0.005), 'Metal', 32))
    for z in (0.72, -0.5):
        m.add(box((-0.1, 0, z), (0.1, 0.2, 0.16), 'Metal', 0.012))
        m.add(box((-0.142, 0, z), (0.016, 0.28, 0.24), 'Metal', 0.006))
        m.add([hex_bolt((-0.134, y, z + dz), (1, 0, 0), 0.012, 0.008) for y in (-0.115, 0.115) for dz in (-0.09, 0.09)])
    # Side braces.
    for y in (-1, 1):
        m.add(strut((-0.12, 0.13 * y, 0.35), (0.0, 0.07 * y, -0.66), 0.02))
        m.add(box((-0.137, 0.13 * y, 0.35), (0.02, 0.09, 0.1), 'Metal', 0.005))
    # Hydraulic line and the touchdown sensor's wire.
    m.add(pipe([(0.1, 0.03, 0.8), (0.12, 0.03, 0.7), (0.115, 0.03, -0.6), (0.09, 0.03, -0.74)], 0.009, 'Copper', 0.04, 10))
    m.add(harness([(0.09, -0.03, 0.85), (0.115, -0.04, 0.7), (0.11, -0.04, -0.66), (0.085, -0.03, -0.74)], 0.007))
    return m


@part('leg_l3_foot', reach=0.2, rays=32, views={'': ((1.0, -1.2, 0.35),)})
def l3_foot():
    """The foot, where it is when it is out: the strut with its honeycomb cartridge, the pad."""
    m = Model()
    m.add(cylinder((0, 0, -1.72), (0, 0, -0.45), 0.055, 'Metal', 28))
    m.add(cylinder((0, 0, -1.2), (0, 0, -1.0), 0.066, 'Gold', 28, 0.006))
    m.add(harness([(0.06, -0.02, -0.5), (0.066, -0.02, -0.95), (0.065, -0.02, -1.6), (0.05, -0.02, -1.74)], 0.006))
    # The pad on its ball joint.
    m.add(ellipsoid((0, 0, -1.76), (0.075, 0.075, 0.075), 'Metal', 24, 12))
    m.add(lathe(chamfered([(0.07, -1.8), (0.11, -1.83), (0.13, -1.87), (0.31, -1.93), (0.34, -1.92), (0.35, -1.94), (0.33, -1.98), (0.28, -2.0), (0.0, -2.0)], 0.008), 'Metal', 48))
    for i in range(8):
        a = TAU * i / 8
        m.add(Piece([polar(0.1, a, -1.83) + polar(0.006, a + 0.5 * math.pi, 0) * k for k in (-1, 1)] + [polar(0.29, a, -1.91) + polar(0.006, a + 0.5 * math.pi, 0) * k for k in (-1, 1)] +
                    [polar(0.1, a, -1.9) + polar(0.006, a + 0.5 * math.pi, 0) * k for k in (-1, 1)],
                    [(0, 2, 3, 1), (0, 4, 2), (1, 3, 5), (0, 1, 5, 4), (2, 4, 5, 3)], None, 'Metal', False))
    return m
