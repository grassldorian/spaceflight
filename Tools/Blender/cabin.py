# The insides of the capsules, seen from a seat (built by build_parts.py like the parts).
#
# Part space: z towards the nose. In C-1, C-19 and C-50 the crew lie on their backs and look at the
# nose, with their feet at the hatch, the way the nav ball has it: ahead +z, the head's side -x, left
# +y. So W tips the nose towards the feet, and in a gravity turn the crew fly heads up. In the LC-2
# they stand and look out along +x, so W tips the craft the way they look, and D turns it right.
#
# The windows and the hatch are where the hull has them (C1_WINDOWS and so on): the cabin's wall has
# real holes there, and sunlight comes in through them.
#
# Texture slots that the game draws itself: 'Screen0' flight, 'Screen1' orbit map, 'Screen2' systems
# (u and v 0..1) and 'PanelFace' (the lettering, see panel_face.py).

import math

import numpy as np

import kit
from cabin_kit import (COUCH_EYE, SHORT_LEGS, Facet, Section, Shell, abort_handle, air_hoses, anticlockwise, breaker_board, build_panel, checklist, couch, cushion, deck,
                       extinguisher, glare_shield, grown, hand_controller, handrail, hatch, liner, lockers, matched, soft_bag, standard_switches, strap, torch, tunnel, wall_lamp,
                       window, wings)
from kit import TAU, Model, Piece, cylinder, ellipsoid, harness, hex_bolt, lathe, pipe, polar, rim, ring, rot_z, rounded, sweep, turned


def lying(places):
    """Where the eyes are of crew on couches at these places."""
    return [tuple(np.asarray(p, dtype=float) + COUCH_EYE) for p in places]


# --- C-1: three seats side by side --------------------------------------------------------------------

C1 = Shell([(1.835, -0.84), (0.765, 0.86)], 0.13, 0.72, -0.80)
C1_WINDOWS = [C1.opening(0.30, math.pi - 0.62, 0.36, 0.42, 0.10), C1.opening(0.30, math.pi + 0.62, 0.36, 0.42, 0.10),  # ahead, over the panel
              C1.opening(0.24, 0.92, 0.26, 0.36, 0.06), C1.opening(0.24, -0.92, 0.26, 0.36, 0.06)]                    # at the feet
C1_HATCH = C1.opening(0.0, 0.0, 0.70, 0.88, 0.13, 0.0)
C1_SEATS = [(0.0, 0.62, 0.0), (0.0, 0.0, 0.0), (0.0, -0.62, 0.0)]

NAMES = ('FLOOD,LAMP,FAN A,FAN B,PUMP 1,PUMP 2,HEAT,VENT,HEATER,VALVE,FILL,DRAIN', 'RADIO,CAM,TLM,NAV,SAS,DOCK,LOOP A,LOOP B,TANK 1,TANK 2',
         'CELL 1,CELL 2,BUS A,BUS B,AUX,PURGE,MAIN,SPARE,PUMP 3,PUMP 4,FAN C,FAN D')
KNOBS = ('DIM,VOL', 'TEMP,FLOW', 'MODE,RATE')
GUARDED = (None, 'STAGE,ABORT', None)
WARNINGS = (('MASTER', 'PRESS', 'POWER', 'HATCH', 'SAS'), ('FUEL', 'TEMP', 'CHUTE', 'LEGS', 'ABORT'))


def c1_panel():
    sections = wings((-0.26, 0.0, 0.335), (0.50, 0.66, 0.50), 0.44, math.radians(20.0), math.radians(19.0))
    for i, (s, x) in enumerate(zip(sections, (0.02, 0.0, -0.02))):
        s.screen('Screen%d' % i, x, 0.045, 0.300)
        standard_switches(s, x, NAMES[i], KNOBS[i], GUARDED[i])
    lit = {'MASTER': 'LampAmber', 'TEMP': 'LampGreen', 'CHUTE': 'LampGreen'}
    for x, labels in zip((-0.245, 0.245), WARNINGS):
        for j, label in enumerate(labels):
            sections[1].add('lamp', x, 0.135 - 0.044 * j, label, lit.get(label))
    for side, section in ((-1, 0), (1, 2)):
        for y, unit in ((0.105, 'kPa'), (0.010, 'V')):
            sections[section].add('gauge', side * 0.195, y, unit, 2.2 - 0.9 * (side > 0) - 8.0 * y)
    return sections


def pod_c1_cabin():
    m = Model()
    wall = C1.inside()
    at = lambda z, angle, lift=0.012: wall.frame(wall.s_at_z(z), angle, lift)  # noqa: E731
    liner(m, wall, C1_WINDOWS + [C1_HATCH])
    for w in C1_WINDOWS:
        window(m, w)
    hatch(m, C1_HATCH)
    deck(m, wall)
    tunnel(m, wall)
    lockers(m, wall, (math.radians(58), math.radians(146)), 1.27, -0.79, -0.36, 5)
    lockers(m, wall, (math.radians(214), math.radians(302)), 1.27, -0.79, -0.36, 5)
    lockers(m, wall, (math.radians(152), math.radians(208)), 1.20, -0.79, -0.30, 3)
    for side in (-1, 1):
        breaker_board(m, at(0.02, side * math.radians(98)))
    for place, left, right in zip(C1_SEATS, ('push', None, 'push'), ('turn', None, 'turn')):
        couch(m, place, left, right)
    sections = c1_panel()
    build_panel(m, sections)
    glare_shield(m, sections)
    abort_handle(m, sections[0], -0.205, -0.135)
    # What holds the panel, and the cables behind it.
    for s, x, side in ((sections[0], -0.20, 1), (sections[2], 0.20, -1)):
        for y in (-0.16, 0.16):
            p = s.at(x, y, -0.13)
            m.add(cylinder(p, p + np.array([-0.02, side * 0.05, 0.16]), 0.014, 'Metal', 14))
    for i in range(7):
        x = -0.27 + 0.09 * i
        p = sections[1].at(x, 0.05 * math.sin(3.0 * i), -0.13)
        m.add(harness([p, p + np.array([0.02, 0.0, 0.07]), p + np.array([0.10, 0.02 * math.cos(2.0 * i), 0.14]), np.array([0.30 + 0.015 * i, -0.8 * x, 0.69])], 0.009 + 0.003 * (i % 3), 'Rubber'))
    # Rails by the windows and the hatch.
    for a in (math.pi - 1.02, math.pi + 1.02, 0.52, -0.52):
        f, o = at(0.34, a)
        handrail(m, o, at(-0.02, a)[1], f[:, 2])
    for a in (math.pi, 1.95, -1.95):
        wall_lamp(m, at(0.42 if a != math.pi else 0.30, a))
    for side in (-1, 1):
        air_hoses(m, at(-0.22, side * math.radians(74)), [(0.02 + 0.07 * k, side * 0.90, -0.50) for k in (0, 1)], (0.08, side * 0.06, 0.13))
    f, o = at(-0.45, math.radians(33), 0.06)
    extinguisher(m, o + f[:, 1] * 0.15, -f[:, 1])
    f, o = at(-0.35, math.radians(-33), 0.035)
    torch(m, o, -f[:, 1])
    return m


# --- C-19: one seat -----------------------------------------------------------------------------------
# So narrow that the wall is a hand's width from the helmet. The window is straight ahead of the eyes.

C19 = Shell([(0.965, -1.025), (0.42, 0.525)], 0.08, 0.46, -1.00)
C19_WINDOWS = [C19.opening(-0.10, math.pi, 0.36, 0.48, 0.10, 0.02), C19.opening(-0.42, 1.38, 0.22, 0.22, 0.1099, 0.02), C19.opening(-0.42, -1.38, 0.22, 0.22, 0.1099, 0.02)]
C19_HATCH = C19.opening(-0.30, 0.0, 0.60, 0.70, 0.12, 0.0)
C19_SEATS = [(0.04, 0.0, -0.20)]


def c19_panel():
    left, middle, right = wings((-0.20, 0.0, -0.13), (0.17, 0.35, 0.17), 0.40, math.radians(20.0), math.radians(38.0), depth=0.09)
    middle.screen('Screen0', 0.0, 0.075, 0.260).screen('Screen1', -0.070, -0.125, 0.140)
    middle.add('gauge', 0.095, -0.095, 'g', 1.2).add('guarded', 0.065, -0.168, 'STAGE').add('guarded', 0.125, -0.168, 'CHUTE')
    # The flight, step by step: each lamp comes on when its moment has passed.
    steps = (('LIFTOFF', 'LampGreen'), ('STAGE 1', 'LampGreen'), ('STAGE 2', 'LampGreen'), ('ORBIT', 'LampAmber'), ('RETRO', None), ('SHIELD', None), ('DROGUE', None), ('MAIN', None))
    for j, (label, lit) in enumerate(steps):
        left.add('lamp', 0.030, 0.165 - 0.045 * j, label, lit).add('toggle' if j else 'button', -0.045, 0.160 - 0.045 * j)
    right.add('gauge', 0.0, 0.140, 'kPa', 2.0).add('gauge', 0.0, 0.045, 'O2', 1.1).add('gauge', 0.0, -0.050, 'V', 1.6)
    right.row('toggle', 'FAN,HEAT,SUIT', 0.0, -0.128, 0.046).row('toggle', 'RADIO,LAMP,CAM', 0.0, -0.178, 0.046)
    sides = []
    for side in (1, -1):  # a board at each arm
        up = np.array([-math.cos(0.5), 0.0, math.sin(0.5)])
        z = np.array([-math.sin(0.5), -side * 0.9, -math.cos(0.5)])
        z -= up * (z @ up)
        z /= np.linalg.norm(z)
        s = Section((np.column_stack([np.cross(up, z), up, z]), np.array([0.02, side * 0.500, -0.56])), 0.15, 0.34, 0.05)
        s.row('toggle', 'TANK A,TANK B,VENT' if side > 0 else 'BUS A,BUS B,CELL', 0.0, 0.120, 0.044).row('toggle', 'PITCH,YAW,ROLL' if side > 0 else 'TLM,NAV,SAS', 0.0, 0.062, 0.044)
        s.row('knob', 'AIR,WATER' if side > 0 else 'VOL,DIM', 0.0, -0.005, 0.066).row('button', '1,2,3,4', 0.0, -0.075, 0.032).row('button', '5,6,7,8', 0.0, -0.120, 0.032)
        sides.append(s.box(-0.069, 0.035, 0.069, 0.152))
    return [left, middle, right, *sides]


def pod_c19_cabin():
    m = Model()
    wall = C19.inside()
    at = lambda z, angle, lift=0.012: wall.frame(wall.s_at_z(z), angle, lift)  # noqa: E731
    liner(m, wall, C19_WINDOWS + [C19_HATCH], (0.36, 0.92), 8, (150, 64))
    for w in C19_WINDOWS:
        window(m, w)
    hatch(m, C19_HATCH)
    deck(m, wall, 3, 0.28)
    # Overhead: the underside of the parachute's box, with its releases.
    top = wall.at(0.0)
    m.add(lathe([(top[0] + 0.01, top[1] - 0.02), (top[0] - 0.02, top[1]), (0.0, top[1])], 'CabinFrame', 64).looking((0, 0, -1)))
    m.add(lathe(kit.chamfered([(0.0, top[1] - 0.06), (0.20, top[1] - 0.06), (0.20, top[1])], 0.012), 'CabinLiner', 48).looking((0, 0, -1)))
    for i in range(6):
        m.add(hex_bolt(polar(0.165, TAU * i / 6, top[1] - 0.06), (0, 0, -1), 0.010, 0.006))
    for a in (0.6, -0.6):
        wall_lamp(m, at(0.30, a), 0.20)
    for a in (math.pi - 0.78, math.pi + 0.78):
        wall_lamp(m, at(-0.30, a), 0.22)
    couch(m, C19_SEATS[0], 'push', 'turn', SHORT_LEGS)
    sections = c19_panel()
    build_panel(m, sections)
    glare_shield(m, sections[:3])
    abort_handle(m, sections[3], 0.0, 0.200)
    for s, x in ((sections[0], -0.06), (sections[2], 0.06)):  # the panel's struts to the wall
        for y in (-0.14, 0.14):
            p = s.at(x, y, -0.10)
            m.add(cylinder(p, p + np.array([0.0, 0.10 * np.sign(p[1]), 0.10]), 0.010, 'Metal', 12))
    for s in sections[3:]:
        for y in (-0.12, 0.12):
            p = s.at(0.0, y, -0.05)
            m.add(cylinder(p, p + np.array([0.0, 0.20 * np.sign(p[1]), -0.06]), 0.010, 'Metal', 12))
    for i in range(5):
        p = sections[1].at(-0.12 + 0.06 * i, 0.04 * math.sin(3.0 * i), -0.095)
        m.add(harness([p, p + np.array([0.03, 0.0, 0.08]), np.array([0.10 + 0.02 * i, 0.10 - 0.05 * i, 0.20]), np.array([0.16, 0.08 - 0.04 * i, top[1] - 0.01])], 0.008 + 0.002 * (i % 3), 'Rubber'))
    air_hoses(m, at(-0.66, math.radians(58)), [(0.06 + 0.06 * k, 0.30, -0.80) for k in (0, 1)], (0.05, 0.10, 0.10))
    for side in (-1, 1):  # food and water beside each hip, against the wall
        for k, (dz, dx) in enumerate(((0.10, 0.0), (0.10, -0.24), (0.27, -0.10))):
            soft_bag(m, (-0.10 + dx, side * 0.555, -0.99 + dz), (0.22, 0.17, 0.16), 0.08 * side * (k - 1), ('CabinFabric', 'White', 'CabinBlue')[k])
    for a in (0.80, -0.80):
        f, o = at(-0.08, a)
        handrail(m, o, at(-0.40, a)[1], f[:, 2])
    f, o = at(-0.72, math.radians(-42), 0.05)
    extinguisher(m, o + f[:, 1] * 0.14, -f[:, 1])
    checklist(m, at(-0.20, 2.02))
    return m


# --- C-50: six seats in two rows ----------------------------------------------------------------------
# Pilots under the three windows, passengers behind them, a ladder between the rows up to the docking
# hatch, a galley on the left and a wash room behind a curtain on the right.

C50 = Shell([(2.517, -1.42), (2.42, -1.25), (1.05, 1.15)], 0.16, 1.05, -1.42)
C50_WINDOWS = [C50.opening(-0.28, math.pi + a, 0.46, 0.60, 0.12) for a in (0.46, 0.0, -0.46)] + [C50.opening(-0.10, a, 0.36, 0.42, 0.10) for a in (0.78, -0.78)]
C50_HATCH = C50.opening(-0.36, 0.0, 0.80, 1.00, 0.15, 0.0)
C50_SEATS = [(-0.96, y, -0.62) for y in (0.74, 0.0, -0.74)] + [(0.86, y, -0.62) for y in (0.74, 0.0, -0.74)]


def c50_panel():
    sections = wings((-1.12, 0.0, -0.29), (0.66, 0.84, 0.66), 0.46, math.radians(24.0), math.radians(17.0))
    for i, (s, x, big, small) in enumerate(zip(sections, (-0.12, 0.0, 0.12), ('Screen0', 'Screen1', 'Screen0'), ('Screen2', None, 'Screen1'))):
        s.screen(big, x, 0.045, 0.300)
        standard_switches(s, x, NAMES[i], KNOBS[i], GUARDED[i])
        if small:
            side = -1.0 if x > 0.0 else 1.0
            s.screen(small, side * 0.195, 0.085, 0.180)
            s.add('gauge', side * 0.145, -0.085, 'kPa', 2.0).add('gauge', side * 0.245, -0.085, 'V', 1.2).row('toggle', 'BUS,GEN,FAN,AIR', side * 0.195, -0.180, 0.042)
    for x, labels in zip((-0.245, 0.245), WARNINGS):
        for j, label in enumerate(labels):
            sections[1].add('lamp', x, 0.150 - 0.046 * j, label, {'SAS': 'LampGreen', 'CHUTE': 'LampGreen', 'MASTER': 'LampAmber'}.get(label))
        sections[1].add('gauge', x * 1.42, 0.110, 'T', 1.4).add('gauge', x * 1.42, 0.010, 'A', 2.3)
        sections[1].row('toggle', 'A,B,C' if x < 0 else 'D,E,F', x * 1.38, -0.128, 0.040).row('toggle', 'G,H,I' if x < 0 else 'J,K,L', x * 1.38, -0.185, 0.040)
    tablets = []
    for k, (_, y, _) in enumerate(C50_SEATS[3:]):  # a small screen on an arm for each passenger
        up, right = np.array([-math.cos(0.42), 0.0, math.sin(0.42)]), np.array([0.0, -1.0, 0.0])
        s = Section((np.column_stack([right, up, np.cross(right, up)]), np.array([0.54, y, -0.44])), 0.27, 0.25, 0.022)
        tablets.append(s.screen(('Screen1', 'Screen0', 'Screen1')[k], 0.0, 0.012, 0.220))
        for i in range(4):
            s.add('key', 0.050 * (i - 1.5), -0.113)
    return [*sections, *tablets]


def pod_c50_cabin():
    m = Model()
    wall, floor = C50.inside(), C50.floor
    at = lambda z, angle, lift=0.012: wall.frame(wall.s_at_z(z), angle, lift)  # noqa: E731
    liner(m, wall, C50_WINDOWS + [C50_HATCH], (0.62, 1.52, 2.16), 16, (330, 96))
    for w in C50_WINDOWS:
        window(m, w)
    hatch(m, C50_HATCH)
    deck(m, wall, 5, 0.46)
    tunnel(m, wall, 0.46, 0.20, 0.70, 0.30)
    for a0, a1, count in ((140, 220, 8), (106, 138, 3), (222, 254, 3), (28, 70, 4), (290, 332, 4)):
        lockers(m, wall, (math.radians(a0), math.radians(a1)), 1.95, floor + 0.01, floor + 0.46, count)
    for i, place in enumerate(C50_SEATS):
        couch(m, place, *(('push', 'turn') if i in (0, 2) else (None, None)))
    sections = c50_panel()
    build_panel(m, sections)
    glare_shield(m, sections[:3])
    abort_handle(m, sections[0], 0.300, 0.0)
    for s, x in ((sections[0], -0.27), (sections[0], 0.2), (sections[2], -0.2), (sections[2], 0.27)):  # up to the wall and the ring overhead
        p = s.at(x, 0.12, -0.13)
        m.add(cylinder(p, p + np.array([0.10, 0.0, 0.55 if abs(p[1]) > 0.8 else 0.80]), 0.016, 'Metal', 14))
    for i in range(8):
        p = sections[1].at(-0.35 + 0.10 * i, 0.05 * math.sin(3.0 * i), -0.13)
        m.add(harness([p, p + np.array([0.03, 0.0, 0.10]), p + np.array([0.14, 0.02 * math.cos(2.0 * i), 0.45]), np.array([-0.62 + 0.01 * i, 0.28 - 0.08 * i, 1.03])], 0.010 + 0.003 * (i % 3), 'Rubber'))
    # The passengers' screens hang from the ring overhead.
    for s in sections[3:]:
        p = s.at(0.0, 0.08, -0.03)
        knee, hook = np.array([0.66, 0.85 * p[1], 0.25]), np.array([0.60, 0.62 * p[1], 1.03])
        m.add(ellipsoid(p, (0.024, 0.024, 0.024), 'CabinDark', 16, 10))
        m.add(pipe([p, p + np.array([0.02, 0.0, 0.14]), knee, hook], 0.012, 'Metal', 0.06, 12))
        m.add(turned([(0.036, 0.0), (0.036, 0.012), (0.0, 0.012)], hook, (0, 0, -1), 'Metal', 18))
    # The ladder between the rows, up into the tunnel.
    for y in (-0.17, 0.17):
        m.add(cylinder((-0.02, y, floor), (-0.02, y, 1.16), 0.018, 'Metal', 18))
        m.add(turned([(0.045, 0.0), (0.045, 0.010), (0.022, 0.018)], (-0.02, y, floor + 0.010), (0, 0, 1), 'Metal', 20))
    for i in range(8):
        m.add(cylinder((-0.02, -0.17, floor + 0.28 + 0.28 * i), (-0.02, 0.17, floor + 0.28 + 0.28 * i), 0.013, 'CabinYellow', 14))
    galley(m, wall, 1.47, floor)
    wash_room(m, floor)
    for side in (-1, 1):
        for k, a in enumerate((1.16, 1.40)):  # sleeping bags, rolled up over the passengers
            f, o = at(0.42, side * a, 0.10)
            m.add(sweep([o + f[:, 0] * x for x in (-0.21, -0.19, 0.19, 0.21)], [0.070, 0.092, 0.092, 0.070], ('CabinBlue', 'CabinFabric')[k], 20))
            for x in (-0.12, 0.12):
                m.add(cylinder(o + f[:, 0] * (x - 0.014), o + f[:, 0] * (x + 0.014), 0.096, 'CabinSeat2', 20))
        for k in range(3):
            soft_bag(m, polar(1.72, side * (0.62 + 0.21 * k), floor + 0.58 + 0.02 * (k % 2)), (0.22, 0.33, 0.24), side * (0.62 + 0.21 * k), ('CabinFabric', 'White', 'CabinFabric')[k])
        breaker_board(m, at(-0.36, side * math.radians(108)), 12, 6)
        f, o = at(-0.06, side * 0.40)
        handrail(m, o, at(-0.60, side * 0.40)[1], f[:, 2])
        air_hoses(m, at(-0.72, side * math.radians(128)), [(-0.94 + 0.07 * k, side * 1.02, -1.12) for k in (0, 1)], (0.04, side * 0.12, 0.16))
    for a in (math.pi - 0.95, math.pi + 0.95, 0.40, -0.40, 1.75, -1.75):
        wall_lamp(m, at(0.62, a), 0.44)
    for a in (math.pi - 0.23, math.pi + 0.23):
        f, o = at(0.28, a)
        handrail(m, o, at(-0.02, a)[1], f[:, 2])
    f, o = at(-0.75, math.radians(18), 0.06)
    extinguisher(m, o + f[:, 1] * 0.15, -f[:, 1])
    f, o = at(-0.62, math.radians(-19), 0.035)
    torch(m, o, -f[:, 1])
    return m


def galley(m, wall, front, floor):
    """A cupboard on the left with the water tap, the food warmer and drawers of food."""
    up, wide = 1.02, 0.92
    edge = lambda z: math.sqrt(wall.at(wall.s_at_z(z))[0] ** 2 - (0.5 * wide) ** 2)  # noqa: E731
    outline = [(front, floor), (front, floor + up - 0.02), (front + 0.02, floor + up), (edge(floor + up), floor + up), (edge(floor), floor)]
    n = len(outline)
    v = [(x, y, z) for x in (-0.5 * wide, 0.5 * wide) for y, z in outline]
    m.add(Piece(v, [(0, 1, 2, 3, 4), (9, 8, 7, 6, 5)] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)], None, 'CabinFrame', False))
    turn = np.column_stack([(1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, -1.0, 0.0)])  # x along it, y up, z to the room
    put = lambda p, x, y: m.add(p.moved(turn, np.array([x, front, floor + y])))  # noqa: E731
    for i in range(3):
        for j in range(3):  # drawers
            x, y = -0.30 + 0.30 * i, 0.10 + 0.155 * j
            put(kit.box((0, 0, 0.008), (0.285, 0.145, 0.018), 'CabinLiner', 0.005), x, y)
            put(kit.box((0, 0.03, 0.022), (0.09, 0.014, 0.014), 'CabinDark', 0.004), x, y)
            put(kit.box((-0.10, -0.045, 0.018), (0.05, 0.020, 0.002), ('CabinBlue', 'CabinRed', 'CabinYellow')[(i + 2 * j) % 3], 0.0005), x, y)
    put(kit.box((0, 0, 0.012), (0.42, 0.34, 0.026), 'Metal', 0.008), -0.225, 0.755)  # the warmer
    put(kit.extrude_outline(rounded(0.33, 0.20, 0.03, 5), 0.024, 0.028, 'CabinDark', 0.001), -0.225, 0.785)
    put(kit.box((0, 0, 0.045), (0.30, 0.018, 0.018), 'CabinDark', 0.005), -0.225, 0.640)
    put(kit.box((0, 0, 0.012), (0.40, 0.34, 0.024), 'CabinPanel', 0.006), 0.215, 0.755)  # the water
    put(kit.extrude_outline(rounded(0.24, 0.17, 0.02, 4), 0.022, 0.026, 'CabinDark', 0.001), 0.185, 0.715)
    for k, slot in enumerate(('CabinBlue', 'CabinRed')):
        x = 0.135 + 0.10 * k
        put(turned([(0.020, 0.0), (0.020, 0.030), (0.012, 0.036), (0.012, 0.060), (0.0, 0.060)], (0, 0, 0.024), (0, 0, 1), slot, 18), x, 0.865)
        m.add(pipe([(x, front - 0.026, floor + 0.80), (x, front - 0.085, floor + 0.80), (x, front - 0.085, floor + 0.745)], 0.009, 'Metal', 0.02, 12))
    put(kit.box((0, 0, 0.026), (0.07, 0.03, 0.008), 'LampGreen', 0.002), 0.355, 0.865)
    for x in (-0.46, 0.46):
        m.add(pipe([(x, front - 0.004, floor + 0.12), (x, front - 0.055, floor + 0.12), (x, front - 0.055, floor + 0.92), (x, front - 0.004, floor + 0.92)], 0.011, 'CabinBlue', 0.03, 12))


def wash_room(m, floor):
    """A curtain on a rail, half open, with the toilet behind it."""
    centre, radius, high = np.array([0.0, -1.98, 0.0]), 0.66, 1.46
    m.add(sweep([centre + polar(radius, a, floor + high) for a in np.linspace(0.35, math.pi - 0.35, 33)], 0.012, 'Metal', 10))
    n, rows = 150, 8
    v = []
    for j in range(rows + 1):
        z = floor + 0.03 + (high - 0.06) * j / rows
        for i in range(n + 1):
            fold = 0.026 * math.sin(i * TAU / 10.0) * (1.0 - 0.25 * j / rows) + 0.008 * math.sin(i * 0.61 + 0.5 * j)
            v.append(centre + polar(radius + fold, 0.35 + (math.pi - 0.70) * 0.64 * i / n, z))
    w = n + 1
    f = [(j * w + i, j * w + i + 1, (j + 1) * w + i + 1, (j + 1) * w + i) for j in range(rows) for i in range(n)]
    m.add(Piece(v, f, None, 'CabinFabric').looking((0, 1, 0)))
    m.add(Piece([p - (0, 0.004, 0) for p in v], f, None, 'CabinFabric').looking((0, -1, 0)))  # its other side
    seat = np.array([0.0, -1.80, floor])
    m.add(turned(kit.chamfered([(0.0, 0.0), (0.19, 0.0), (0.17, 0.30), (0.205, 0.36), (0.205, 0.40), (0.10, 0.40), (0.08, 0.34), (0.0, 0.34)], 0.012), seat, (0, 0, 1), 'White', 40))
    m.add(ring(0.155, 0.028, 0.0, 'CabinSeat2', 40, 12).moved(None, seat + np.array([0, 0, 0.41])))
    m.add(pipe([seat + np.array(p) for p in ((0.10, -0.10, 0.10), (0.26, -0.12, 0.12), (0.28, -0.10, 0.62), (0.22, 0.05, 0.66))], 0.022, 'Rubber', 0.08, 14))


# --- LC-2: two pilots, standing -----------------------------------------------------------------------
# Flat walls like a folded box. Big windows lean in over the desk, so the ground stays in view all the
# way down. The way out is between the pilots, under the desk; the way back to the ship is overhead.

LC2_WALL = 0.10


def lc2_plan(z, front, front_half, side, back, back_half):
    """The walls' corners at one height: front left, then round the left side to the back."""
    left = [(front, front_half), (front - 1.25 * (side - front_half), side), (back + (side - back_half), side), (back, back_half)]
    return [np.array([x, y, z - 1.25]) for x, y in left] + [np.array([x, -y, z - 1.25]) for x, y in reversed(left)]


LC2_PLANS = [lc2_plan(0.10, 1.05, 0.80, 1.16, -1.01, 0.66), lc2_plan(0.45, 1.05, 0.85, 1.25, -1.10, 0.75), lc2_plan(1.10, 1.05, 0.85, 1.25, -1.10, 0.75),
             lc2_plan(2.08, 0.58, 0.72, 1.00, -0.85, 0.65)]


def lc2_facets():
    """The walls by name; 'low' is up to the waist, 'high' leans in above it."""
    low, knee, waist, top = LC2_PLANS
    within, out = (0, 0, -0.2), {}
    for b, name in enumerate(('front', 'left front', 'left', 'left back', 'back', 'right back', 'right', 'right front')):
        a = b - 1
        if name == 'front':
            out['front low'] = Facet([low[a], low[b], knee[b], waist[b], waist[a], knee[a]], within)
        else:
            out[name + ' foot'] = Facet([low[a], low[b], knee[b], knee[a]], within)
            out[name + ' low'] = Facet([knee[a], knee[b], waist[b], waist[a]], within)
        out[name + ' high'] = Facet([waist[a], waist[b], top[b], top[a]], within)
    return out


LC2 = lc2_facets()


def lc2_openings():
    def up_from_the_foot(facet, points, mirror=1.0):
        low = facet.points[:, 1].min()
        return np.array([(x * mirror, y + low) for x, y in points])

    front, shape = LC2['front high'], [(0.20, 0.17), (0.69, 0.40), (0.62, 0.94), (0.135, 0.94)]
    windows = [front.opening(up_from_the_foot(front, shape, s), LC2_WALL, 0.07) for s in (-1.0, 1.0)]
    for name in ('left front high', 'right front high'):
        windows.append(LC2[name].opening(up_from_the_foot(LC2[name], [(-0.13, 0.36), (0.13, 0.36), (0.10, 0.86), (-0.10, 0.86)]), LC2_WALL, 0.05, 0.02))
    door = LC2['front low']
    return windows, door.opening(up_from_the_foot(door, [(-0.36, 0.12), (0.36, 0.12), (0.36, 0.76), (-0.36, 0.76)]), LC2_WALL, 0.09, 0.0)


LC2_WINDOWS, LC2_HATCH = lc2_openings()
LC2_EYES = [(0.25, 0.42, 0.47), (0.25, -0.42, 0.47)]


def lc2_panel():
    left, middle, right = wings((0.80, 0.0, -0.235), (0.46, 0.56, 0.46), 0.37, math.radians(50.0), math.radians(17.0), (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), 0.10)
    for s, slot, side, names, units in ((left, 'Screen0', -1.0, 'PITCH,YAW,ROLL,SAS,LAMP,RADAR,GUIDE', ('m/s', 'kN')), (right, 'Screen2', 1.0, 'PUMP 1,PUMP 2,FAN A,FAN B,HEAT,SUIT 1,SUIT 2', ('kPa', 'V'))):
        s.screen(slot, side * -0.055, 0.048, 0.270)
        s.row('toggle', names, side * -0.030, -0.142, 0.048).box(side * -0.030 - 0.172, -0.168, side * -0.030 + 0.172, -0.110)
        s.add('gauge', side * 0.165, 0.110, units[0], 2.3).add('gauge', side * 0.165, 0.015, units[1], 0.9)
    middle.screen('Screen1', 0.0, 0.048, 0.270)
    for x, labels in ((-0.215, ('MASTER', 'FUEL', 'TEMP', 'LEGS')), (0.215, ('GROUND', 'RADAR', 'HATCH', 'DOCK'))):
        for j, label in enumerate(labels):
            middle.add('lamp', x, 0.150 - 0.050 * j, label, {'GROUND': 'LampAmber', 'LEGS': 'LampGreen', 'RADAR': 'LampGreen'}.get(label))
    middle.add('guarded', -0.215, -0.142, 'ENGINE').add('guarded', 0.215, -0.142, 'ABORT').row('toggle', 'RADIO,CAM,TLM,BUS A,BUS B', 0.0, -0.142, 0.048).box(-0.125, -0.168, 0.125, -0.110)
    return [left, middle, right]


def pod_lc2_cabin():
    m = Model()
    low, top = LC2_PLANS[0][0][2], LC2_PLANS[3][0][2]
    holes = {'front high': LC2_WINDOWS[:2], 'left front high': LC2_WINDOWS[2:3], 'right front high': LC2_WINDOWS[3:], 'front low': [LC2_HATCH]}
    for name, facet in LC2.items():
        wide = float(np.ptp(facet.points[:, 0]))
        across = {'front high': (0.0,), 'front low': (-0.47, 0.47)}.get(name, (-wide / 6.0, wide / 6.0) if wide > 1.0 else ())
        facet.cover(m, holes.get(name, ()), across, (0.02,) if 'high' in name and name not in holes else (), margin=0.03 if name == 'front low' else 0.010)
    for w in LC2_WINDOWS:
        window(m, w)
    hatch(m, LC2_HATCH)
    # Floor: plates with a grip, and loops to stand in.
    floor = anticlockwise([(p[0], p[1]) for p in LC2_PLANS[0]])
    m.add(kit.extrude_outline([tuple(p) for p in floor], low - 0.03, low, 'CabinDark'))
    for i in range(6):
        for j in range(8):
            x, y = -0.83 + 0.34 * i, -1.05 + 0.30 * j
            corners = np.array([(x + dx, y + dy) for dx in (-0.165, 0.165) for dy in (-0.145, 0.145)])
            edges = np.roll(floor, -1, axis=0) - floor
            if all(np.all(e[0] * (corners[:, 1] - p[1]) - e[1] * (corners[:, 0] - p[0]) > 0.0) for p, e in zip(floor, edges)):
                m.add(kit.box((x, y, low + 0.005), (0.33, 0.29, 0.010), 'CabinFrame', 0.003))
    for side in (-1, 1):
        for dy in (-0.11, 0.11):
            o = np.array([0.30, side * 0.42 + dy, low + 0.010])
            m.add(strap([o + np.array(p) for p in ((0.0, -0.065, 0.0), (0.02, -0.055, 0.055), (0.02, 0.055, 0.055), (0.0, 0.065, 0.0))], 0.045, (1, 0, 0), 'CabinYellow'))
    flat_ceiling(m, LC2_PLANS[3], top)
    sections = lc2_panel()
    build_panel(m, sections)
    glare_shield(m, sections)
    for s in (sections[0], sections[2]):  # the desk's brackets
        for x in (-0.16, 0.16):
            p = s.at(x, 0.0, -0.10)
            m.add(cylinder(p, np.array([1.03, p[1], p[2] - 0.10]), 0.014, 'Metal', 14))
    for i in range(6):
        p, side = sections[1].at(-0.22 + 0.088 * i, -0.10, -0.10), 1 if i < 3 else -1
        m.add(harness([p, p + np.array([0.06, 0.0, -0.06]), np.array([1.0, 0.47 * side + 0.02 * i, -0.42]), np.array([1.02, 0.52 * side + 0.02 * i, -0.95])], 0.009 + 0.002 * (i % 3), 'Rubber'))
    for y, kind in ((0.74, 'push'), (0.13, 'turn'), (-0.13, 'push'), (-0.74, 'turn')):  # arm rests, a controller at each hand
        m.add(cushion((0.10, y, -0.135), (0.44, y, -0.135), 0.075, 0.030, 'CabinSeat2', round_=0.012))
        m.add(cushion((0.08, y, -0.155), (0.60, y, -0.155), 0.050, 0.020, 'CabinDark', round_=0.005))
        hand_controller(m, np.array([0.52, y, -0.135]), kind)
        s = np.sign(y)
        m.add(pipe([(0.20, y, -0.150), (0.20, y, -0.26), (0.62, y, -0.36)] if abs(y) < 0.3 else [(0.20, y, -0.150), (0.20, y + s * 0.10, -0.22), (0.20, s * 1.24, -0.22)], 0.013, 'Metal', 0.05, 12))
    for side in (-1, 1):  # belts that hold a pilot to the floor
        for dx in (-0.16, 0.16):
            reel = np.array([0.22 + dx, side * 1.22, -0.50])
            m.add(kit.box(reel, (0.09, 0.05, 0.11), 'CabinDark', 0.01))
            m.add(strap([reel + np.array(p) * (1, side, 1) for p in ((0, -0.03, 0.0), (0, -0.05, -0.10), (0.01, -0.04, -0.42))], 0.030, (1, 0, 0)))
            m.add(kit.box(reel + np.array([0.01, -side * 0.04, -0.44]), (0.045, 0.014, 0.05), 'Metal', 0.004))
    for name in ('left high', 'right high'):
        breaker_board(m, LC2[name].frame(0.0, -0.10, 0.014), 13, 7)
        wall_lamp(m, LC2[name].frame(0.0, 0.36, 0.014), 0.50)
    back_wall(m, low)
    for name in ('left front low', 'right front low'):
        f = LC2[name]
        handrail(m, f.at(0.0, 0.24, 0.014), f.at(0.0, -0.24, 0.014), f.m[:, 2])
    extinguisher(m, (0.80, 0.98, low + 0.02), (0, 0, 1))
    return m


def flat_ceiling(m, plan, top):
    """The round way to the docking hatch in a flat ceiling, with lamps and grips."""
    centre = np.array([-0.14, 0.0, top])
    turn = np.diag([1.0, -1.0, -1.0])  # seen from below
    axis = centre * (1, 1, 0)
    outline = [(p[0] - centre[0], centre[1] - p[1]) for p in plan]
    circle = [(0.415 * math.cos(a), 0.415 * math.sin(a)) for a in np.linspace(0.0, TAU, 49)[:-1]]
    for inset, z0, z1, slot, bevel in ((-0.01, -0.012, 0.0, 'CabinFrame', 0.001), (0.012, 0.0, 0.014, 'CabinLiner', 0.004)):
        outer, hole = matched(grown(outline, -inset), circle)
        m.add(rim(outer, hole, z0, z1, slot, bevel).moved(turn, centre))
    way = lathe([(0.415, top - 0.014), (0.395, top + 0.02), (0.395, top + 0.22)], 'CabinLiner', 64)
    way.inside = True
    m.add(way.moved(None, axis))
    m.add(ring(0.42, 0.016, top - 0.016, 'CabinFrame', 64, 10).moved(None, axis))
    m.add(lathe(kit.chamfered([(0.0, top + 0.16), (0.30, top + 0.16), (0.345, top + 0.18), (0.392, top + 0.21)], 0.01), 'CabinLiner', 64).looking((0, 0, -1)).moved(None, axis))
    m.add(ring(0.15, 0.010, top + 0.135, 'CabinRed', 40, 10).moved(None, axis))
    m.add([pipe([centre + (0, 0, 0.135), centre + polar(0.15, a, 0.135)], 0.009, 'Metal', 0.02, 10) for a in (0.4, 0.4 + TAU / 3, 0.4 + 2 * TAU / 3)])
    m.add(cylinder(centre + (0, 0, 0.16), centre + (0, 0, 0.125), 0.045, 'Metal', 24, 0.005))
    for side in (-1, 1):
        for x in (-0.50, 0.22):
            wall_lamp(m, (turn @ rot_z(0.5 * math.pi), np.array([x, side * 0.70, top - 0.014])), 0.40)
        handrail(m, (-0.36, side * 0.50, top - 0.014), (0.08, side * 0.50, top - 0.014), (0, 0, -1))


def back_wall(m, low):
    """Behind the pilots: the engine's cover with a cushion, two packs for walks outside with their helmets, and stowage."""
    centre = np.array([-0.62, 0.0, low])
    m.add(turned(kit.chamfered([(0.0, 0.0), (0.34, 0.0), (0.34, 0.40), (0.0, 0.40)], 0.02), centre, (0, 0, 1), 'CabinLiner', 48))
    m.add(turned(kit.chamfered([(0.0, 0.40), (0.31, 0.40), (0.31, 0.455), (0.0, 0.47)], 0.02), centre, (0, 0, 1), 'CabinSeat', 48))
    for i in range(8):
        m.add(hex_bolt(centre + polar(0.34, TAU * (i + 0.5) / 8, 0.06), polar(1.0, TAU * (i + 0.5) / 8, 0.0), 0.012, 0.008))
    for side in (-1, 1):
        o = np.array([-1.085, side * 0.36, -0.10])
        m.add(kit.box(o + np.array([0.11, 0, 0.0]), (0.21, 0.46, 0.64), 'White', 0.045))
        m.add(kit.box(o + np.array([0.15, 0, 0.36]), (0.17, 0.40, 0.12), 'White', 0.03))
        m.add(kit.box(o + np.array([0.218, 0, 0.12]), (0.020, 0.30, 0.22), 'CabinFabric', 0.008))
        m.add(kit.box(o + np.array([0.220, 0, -0.18]), (0.026, 0.20, 0.10), 'CabinDark', 0.006))
        m.add(kit.box(o + np.array([0.234, 0.05, -0.16]), (0.004, 0.05, 0.02), 'LampGreen', 0.001))
        for k, dy in enumerate((-0.14, 0.14)):
            a = o + np.array([0.215, dy, -0.10])
            m.add(sweep(kit.fillet([a, a + np.array([0.07, 0, 0.0]), a + np.array([0.09, 0.02, -0.28]), a + np.array([0.01, 0.0, -0.36])], 0.06, 8), 0.014, ('CabinBlue', 'CabinRed')[k], 12))
            m.add(strap([o + np.array(p) for p in ((0.21, dy * 0.8, 0.31), (0.235, dy * 0.8, 0.25), (0.24, dy * 0.8, -0.02), (0.215, dy * 1.2, -0.30))], 0.045, (0, 1, 0)))
        head = o + np.array([0.24, 0.0, 0.55])
        m.add(ellipsoid(head, (0.145, 0.135, 0.15), 'White', 32, 20))
        m.add(ellipsoid(head + np.array([0.022, 0, 0.004]), (0.140, 0.118, 0.112), 'Gold', 32, 20))
        m.add(ring(0.112, 0.012, 0.0, 'Metal', 40, 10).moved(None, head - np.array([0, 0, 0.125])))
    for name in ('left back', 'right back'):  # cupboards across the corners, bags above them
        f, h = LC2[name + ' low'], LC2[name + ' high']
        wide = float(np.ptp(f.points[:, 0])) - 0.04
        m.add(kit.box((0, 0.0, 0.10), (wide, 0.62, 0.18), 'CabinFrame', 0.008).moved(f.m, f.o))
        for j in range(2):
            y = 0.155 - 0.31 * j
            m.add(kit.box((0, y, 0.195), (wide - 0.03, 0.29, 0.016), 'CabinLiner', 0.005).moved(f.m, f.o))
            m.add(kit.box((0, y + 0.11, 0.208), (0.09, 0.016, 0.014), 'CabinDark', 0.004).moved(f.m, f.o))
            m.add(kit.box((0.14, y - 0.105, 0.204), (0.05, 0.02, 0.002), ('CabinBlue', 'CabinRed')[j], 0.0005).moved(f.m, f.o))
            soft_bag(m, h.at(0.0, -0.26 + 0.31 * j, 0.10), (0.40, 0.27, 0.19), h.m, ('CabinFabric', 'CabinBlue')[j])


# --- What build_parts.py and the game need ------------------------------------------------------------

CABINS = {  # part: (model, panel, where the eyes are, looking along, up)
    'pod_c1': (pod_c1_cabin, c1_panel, lying(C1_SEATS), (0, 0, 1), (-1, 0, 0)),
    'pod_c19': (pod_c19_cabin, c19_panel, lying(C19_SEATS), (0, 0, 1), (-1, 0, 0)),
    'pod_c50': (pod_c50_cabin, c50_panel, lying(C50_SEATS), (0, 0, 1), (-1, 0, 0)),
    'pod_lc2': (pod_lc2_cabin, lc2_panel, LC2_EYES, (1, 0, 0), (0, 0, 1)),
}
