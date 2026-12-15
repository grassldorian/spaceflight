# The FC-1: a fighter's cockpit with its canopy, and the nose round it (built by build_parts.py).
#
# Modelled the way a pilot sees it: x forward, y left, z up, with the eye at 0, 0, 0. TO_PART turns
# that into part space, where a plane's nose is +z and its belly +x (docs/PLANES.md): the same axes as
# the capsules' crew, so the nav ball and the keys need nothing new.
#
# Texture slots that the game draws itself: 'Screen0' flight, 'Screen1' map, 'Screen2' systems,
# 'ScreenRadio' (two lines over the keypad), 'ScreenHud' (what stands in the glass ahead: it only adds
# light, and its horizon lies on the real one, see hud_height) and 'PanelFace' (the lettering).

import math

import numpy as np

import kit
from cabin_kit import Section, build_panel, checklist, cushion, strap
from kit import TAU, Model, Piece, cylinder, ellipsoid, fillet, harness, hex_bolt, pipe, rim, ring, rounded, sweep, turned

AXIS = -0.72  # the body's middle line, below the eye
TO_PART = np.array([[0.0, 0.0, -1.0], [0.0, 1.0, 0.0], [1.0, 0.0, 0.0]])
EYES = [(AXIS, 0.0, 0.0)]


def to_part(m):
    return m.moved(TO_PART, (AXIS, 0.0, 0.0))


def smooth(points):
    """A curve through (x, value) points that doesn't overshoot (Fritsch and Carlson)."""
    x, y = np.array(points, dtype=float).T
    h, d = np.diff(x), np.diff(y) / np.diff(x)
    m = np.concatenate([[d[0]], np.where(d[:-1] * d[1:] > 0.0, 2.0 * d[:-1] * d[1:] / np.where(d[:-1] + d[1:] == 0.0, 1.0, d[:-1] + d[1:]), 0.0), [d[-1]]])

    def at(q):
        i = int(np.clip(np.searchsorted(x, q) - 1, 0, len(h) - 1))
        t = (np.clip(q, x[0], x[-1]) - x[i]) / h[i]
        return float((2 * t ** 3 - 3 * t ** 2 + 1) * y[i] + (t ** 3 - 2 * t ** 2 + t) * h[i] * m[i] + (3 * t ** 2 - 2 * t ** 3) * y[i + 1] + (t ** 3 - t ** 2) * h[i] * m[i + 1])
    return at


# --- The shape of the nose ----------------------------------------------------------------------------

FRONT, BACK = 1.45, -1.55  # where the canopy's glass begins and ends
half_width = smooth([(-2.4, 0.70), (-1.5, 0.63), (0.0, 0.56), (1.0, 0.485), (1.45, 0.44), (2.6, 0.27), (3.3, 0.11), (3.62, 0.012)])
height_up = smooth([(-2.4, 0.82), (-1.55, 0.79), (-0.6, 0.73), (0.0, 0.69), (0.5, 0.655), (1.0, 0.54), (1.45, 0.42), (2.6, 0.245), (3.3, 0.10), (3.62, 0.012)])
height_down = smooth([(-2.4, 0.78), (0.0, 0.71), (1.45, 0.55), (2.6, 0.31), (3.3, 0.12), (3.62, 0.012)])
glass_top = smooth([(-1.55, 0.075), (-1.2, 0.165), (-0.7, 0.265), (0.0, 0.30), (0.4, 0.255), (0.8, 0.115), (1.15, -0.085), (1.45, -0.295)])


def sill(x):
    """(half width, height) of the canopy's lower edge."""
    q = x / (FRONT if x > 0.0 else -BACK)
    w = 0.43 * max(1.0 - abs(q) ** 2.6, 0.0) ** 0.625
    return w, AXIS + height_up(x) * math.sqrt(max(1.0 - (w / half_width(x)) ** 2, 0.0))


def room(x, z, gap=0.035):
    """How far the cockpit may reach to the side at this height, inside the skin."""
    h = height_up(x) if z > AXIS else height_down(x)
    return half_width(x) * math.sqrt(max(1.0 - ((z - AXIS) / h) ** 2, 0.0)) - gap


def stations(a, b, count):
    """Places along the nose, closer together towards the ends of the glass."""
    return [a + (b - a) * 0.5 * (1.0 - math.cos(math.pi * i / count)) for i in range(count + 1)]


def canopy_row(x, count, grow=0.0):
    w, low = sill(x)
    top = max(glass_top(x), low)
    return [(x, (w + grow) * math.cos(a) * (1.0 + 0.10 * math.sin(a)), low + (top - low + grow) * math.sin(a)) for a in np.linspace(0.0, math.pi, count + 1)]


def grid(rows, slot, smooth_=True):
    n = len(rows[0])
    f = [(j * n + i, j * n + i + 1, (j + 1) * n + i + 1, (j + 1) * n + i) for j in range(len(rows) - 1) for i in range(n - 1)]
    return Piece([p for row in rows for p in row], f, None, slot, smooth_, axis=(1.0, 0.0, 0.0))


def beam(path, across, thick, out, slot):
    """A flat bar along a path: 'across' wide along x, 'thick' along 'out' (a direction for each point)."""
    v = []
    for p, o in zip(path, out):
        p, o = np.asarray(p, dtype=float), np.asarray(o, dtype=float) / np.linalg.norm(o)
        v += [p + np.array([sx * 0.5 * across, 0, 0]) + o * so * 0.5 * thick for sx, so in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    f = [(4 * i + k, 4 * i + (k + 1) % 4, 4 * i + 4 + (k + 1) % 4, 4 * i + 4 + k) for i in range(len(path) - 1) for k in range(4)]
    f += [(0, 1, 2, 3), tuple(4 * (len(path) - 1) + k for k in range(4))]
    return Piece(v, f, None, slot, False)


def fighter_hull(joint=True):
    """The skin round the cockpit, from the nose's tip to the joint behind the canopy. joint: close it there."""
    m = Model()

    def ellipse(x, a):
        up = math.cos(a)
        return x, half_width(x) * math.sin(a), AXIS + (height_up(x) if up > 0.0 else height_down(x)) * up

    ahead = [[ellipse(x, a) for a in np.linspace(0.0, TAU, 65)] for x in stations(FRONT, 3.62, 24)]
    behind = [[ellipse(x, a) for a in np.linspace(0.0, TAU, 65)] for x in (-2.4, -2.2, -2.0, -1.8, -1.65, BACK)]
    middle = []
    for x in stations(BACK, FRONT, 60):
        edge = math.asin(min(sill(x)[0] / half_width(x), 1.0))
        middle.append([ellipse(x, edge + (TAU - 2.0 * edge) * t) for t in np.linspace(0.0, 1.0, 65)])
    split = next(i for i, row in enumerate(ahead) if row[0][0] > 2.75)
    # A dark strip on top, ahead of the glass, keeps the sun's glint out of the pilot's eyes.
    nose = ahead[:split + 1]
    m.add(grid([row[7:58] for row in nose], 'Skin'), grid([row[57:64] + row[:8] for row in nose], 'SkinDark'))
    m.add(grid(ahead[split:], 'SkinDark'), grid(middle, 'Skin'), grid(behind, 'Skin'))
    m.add(sweep([(3.60, 0, AXIS), (4.02, 0, AXIS), (4.05, 0, AXIS)], [0.014, 0.009, 0.004], 'Metal', 12))  # the air data boom
    for x in (1.75, 2.75, -1.75):  # joints between the panels
        m.add(sweep([np.array(ellipse(x, a)) for a in np.linspace(0.0, TAU, 73)[:-1]], 0.0022, 'CabinDark', 6, closed=True))
    if joint:
        m.add(Piece([ellipse(-2.4, a) for a in np.linspace(0.0, TAU, 65)[:-1]], [tuple(range(64))], None, 'CabinDark', False).looking((-1, 0, 0)))
    for side in (-1, 1):
        for dx in (0.0, 0.16):  # small air scoops and the ladder's lid
            a = 1.02 if side > 0 else TAU - 1.02
            p = np.array(ellipse(1.85 + dx, a))
            m.add(ellipsoid(p, (0.05, 0.016, 0.012), 'CabinDark', 16, 8))
    return to_part(m)


# --- Panels -------------------------------------------------------------------------------------------


def facing(right, up, centre, width, height, depth):
    right, up = (np.asarray(q, dtype=float) / np.linalg.norm(q) for q in (right, up))
    return Section((np.column_stack([right, up, np.cross(right, up)]), np.asarray(centre, dtype=float)), width, height, depth)


def fighter_panel():
    lean = math.radians(13.0)
    up = (math.sin(lean), 0.0, math.cos(lean))
    out = []
    # Ahead: a screen on either side, the keypad under the glass between them.
    for side, slot in ((1, 'Screen0'), (-1, 'Screen2')):
        turn = math.radians(9.0) * side
        s = facing((-math.sin(turn), -math.cos(turn), 0.0), up, (0.655, side * 0.262, -0.478), 0.262, 0.350, 0.14)
        s.screen(slot, 0.0, 0.060, 0.205)
        for i in range(5):
            s.add('button', 0.040 * (i - 2), 0.158).add('button', 0.040 * (i - 2), -0.040)
        if side > 0:  # the wheels and flaps at the left hand
            s.steep = True
            s.add('lamp', 0.061, -0.093, 'NOSE', 'LampGreen').add('lamp', 0.029, -0.139, 'LEFT', 'LampGreen').add('lamp', 0.093, -0.139, 'RIGHT', 'LampGreen')
            s.row('toggle', 'FLAPS,HOOK', -0.050, -0.135, 0.042)
        else:
            s.add('gauge', -0.075, -0.112, 'kPa', 2.1).add('gauge', 0.018, -0.112, 'FUEL', 0.8).row('toggle', 'PUMP', 0.092, -0.105, 0.04).add('button', 0.092, -0.150)
        out.append(s)
    s = facing((0, -1, 0), up, (0.675, 0.0, -0.423), 0.250, 0.240, 0.14)
    s.screen('ScreenRadio', 0.0, 0.078, 0.110, 0.042)
    for j, row in enumerate(('1,2,3', '4,5,6', '7,8,9', 'CLR,0,ENT')):
        s.row('key', row, 0.0, 0.011 - 0.034 * j, 0.044)
    s.row('button', 'COM,NAV,ILS,TCN', -0.092, 0.011, 0.034, True).row('button', 'A,B,C,D', 0.092, 0.011, 0.034, True)
    out.append(s)
    lower = math.radians(34.0)
    s = facing((0, -1, 0), (math.sin(lower), 0.0, math.cos(lower)), (0.605, 0.0, -0.674), 0.250, 0.250, 0.10)
    s.screen('Screen1', 0.0, 0.026, 0.190)
    for i in range(5):
        s.add('button', 0.040 * (i - 2), -0.084)
    out.append(s)
    # The two consoles, flat beside the seat: left for the engine, right for everything else.
    for side in (1, -1):
        front = facing((0, -1, 0), (1, 0, 0.10), (0.395, side * 0.360, -0.545), 0.190, 0.200, 0.05)
        rear = facing((0, -1, 0), (1, 0, 0), (-0.185, side * 0.360, -0.557), 0.190, 0.400, 0.05)
        if side > 0:
            front.row('toggle', 'MAIN,BOOST,ICE', 0.0, 0.050, 0.050).row('guarded', 'FIRE,DUMP', 0.0, -0.022, 0.070).row('button', 'TEST,RST', 0.0, -0.070, 0.060)
            rear.row('knob', 'TRIM,YAW', 0.0, 0.130, 0.085).row('toggle', 'OXY,SUIT,MIC', 0.0, 0.050, 0.050).row('knob', 'VOL,TONE', 0.0, -0.035, 0.085).row('button', '1,2,3,4', 0.0, -0.105, 0.040)
            rear.box(-0.085, 0.015, 0.085, 0.090)
        else:
            front.row('toggle', 'BATT,GEN L,GEN R', 0.0, 0.050, 0.050).row('knob', 'TEMP,FLOW', 0.0, -0.035, 0.085)
            rear.row('key', '1,2,3', 0.0, 0.150, 0.048).row('key', '4,5,6', 0.0, 0.112, 0.048).row('key', '7,8,9', 0.0, 0.074, 0.048).row('knob', 'FLOOD,PANEL', 0.0, -0.005, 0.085)
            rear.row('toggle', 'NAV,FORM,BCN', 0.0, -0.085, 0.050).row('toggle', 'TAXI,LAND,HUD', 0.0, -0.145, 0.050).box(-0.085, -0.180, 0.085, -0.060)
        front.flat = rear.flat = True
        out += [front, rear]
    for s in out:  # a fighter's panel is finer: rows sit closer than the names of the rest allow
        s.items = [(kind, x, y, label if kind != 'button' or len(label) < 5 else '', state) for kind, x, y, label, state in s.items]
    return out


# --- The seat -----------------------------------------------------------------------------------------


def ejection_seat(m):
    """Leans back 20 degrees, on the rails it leaves by."""
    hip, lean, tip = np.array([0.02, 0.0, -0.865]), math.radians(20.0), math.radians(9.0)
    up, ahead = np.array([-math.sin(lean), 0.0, math.cos(lean)]), np.array([math.cos(tip), 0.0, math.sin(tip)])
    front = np.array([math.cos(lean), 0.0, math.sin(lean)])  # what the back rest faces
    left = np.array([0.0, 1.0, 0.0])
    at = lambda u, f, y=0.0: hip + up * u + front * f + left * y  # noqa: E731
    back = np.column_stack([front, left, up])
    pan = np.column_stack([ahead, left, np.cross(ahead, left)])
    on = lambda a, y, h: hip + ahead * a + left * y + pan[:, 2] * h  # noqa: E731
    for y in (-0.155, 0.155):  # rails and the rockets' tubes
        m.add(kit.box(at(0.36, -0.215, y), (0.055, 0.050, 1.42), 'Metal', 0.006, back))
        m.add(cylinder(at(-0.20, -0.165, y * 0.55), at(0.98, -0.165, y * 0.55), 0.038, 'CabinDark', 20, 0.006))
    m.add(kit.box(at(0.30, -0.115, 0.0), (0.030, 0.430, 0.80), 'CockpitGrey', 0.010, back))  # the shell
    for y in (-1, 1):  # the bucket's sides
        m.add(kit.box(on(0.185, y * 0.232, 0.035), (0.50, 0.022, 0.235), 'CockpitGrey', 0.010, pan))
        m.add(kit.box(at(0.24, -0.045, y * 0.222), (0.150, 0.022, 0.42), 'CockpitGrey', 0.010, back))
        m.add(kit.box(on(0.400, y * 0.248, 0.095), (0.085, 0.020, 0.032), 'CabinYellow', 0.005, pan))  # arming levers
        for k in range(3):
            m.add(hex_bolt(on(0.02 + 0.14 * k, y * 0.243, 0.0), (0, y, 0), 0.009, 0.005))
    m.add(kit.box(on(0.19, 0.0, -0.070), (0.50, 0.44, 0.045), 'CockpitGrey', 0.010, pan))
    for k, (a0, a1) in enumerate(((-0.035, 0.205), (0.215, 0.425))):  # cushions
        m.add(cushion(on(a0, 0, -0.035), on(a1, 0, -0.035), 0.40, 0.065 + 0.012 * k, 'SeatGreen', pan[:, 2], 0.024))
    for k in range(4):
        m.add(cushion(at(0.045 + 0.150 * k, -0.100), at(0.187 + 0.150 * k, -0.100), 0.33, 0.065 + (0.014 if k == 1 else 0.0), 'SeatGreen', front, 0.022))
        for y in (-1, 1):
            m.add(cushion(at(0.045 + 0.150 * k, -0.095, y * 0.180), at(0.187 + 0.150 * k, -0.095, y * 0.180), 0.050, 0.075, 'CabinSeat2', front - left * y * 0.3, 0.016))
    # The head box: the parachute, its wings, and the horns that break the canopy.
    m.add(kit.box(at(0.865, -0.150), (0.160, 0.360, 0.270), 'CockpitGrey', 0.022, back))
    m.add(kit.box(at(0.830, -0.052), (0.055, 0.215, 0.180), 'SeatGreen', 0.022, back))
    for y in (-1, 1):
        m.add(kit.box(at(0.850, -0.085, y * 0.170), (0.130, 0.024, 0.200), 'CockpitGrey', 0.008, back))
        m.add(kit.box(at(1.030, -0.150, y * 0.135), (0.060, 0.030, 0.090), 'CabinDark', 0.008, back))
        m.add(cylinder(at(1.07, -0.150, y * 0.135), at(1.115, -0.150, y * 0.135), 0.013, 'Metal', 12, 0.0, 0.003))
        m.add(kit.box(at(0.975, -0.066, y * 0.110), (0.004, 0.070, 0.034), 'CabinYellow', 0.001, back))
    # The handle between the knees: a striped loop.
    loop = fillet([on(0.455, 0.055, -0.020), on(0.475, 0.055, 0.085), on(0.475, -0.055, 0.085), on(0.455, -0.055, -0.020)], 0.035, 6)
    length = np.concatenate([[0.0], np.cumsum([np.linalg.norm(b - a) for a, b in zip(loop, loop[1:])])])
    point = lambda s: np.array([np.interp(s, length, [p[k] for p in loop]) for k in range(3)])  # noqa: E731
    for k in range(13):
        a, b = length[-1] * k / 13, length[-1] * (k + 1) / 13
        m.add(sweep([point(a + (b - a) * t) for t in (0.0, 0.5, 1.0)], 0.0085, ('CabinYellow', 'CabinDark')[k % 2], 12))
    # Belts, lying on the seat.
    buckle = on(0.100, 0.0, 0.062)
    for y in (-1, 1):
        m.add(strap([at(0.725, -0.100, y * 0.070), at(0.690, -0.014, y * 0.085), at(0.35, -0.010, y * 0.080), at(0.135, -0.010, y * 0.045), buckle + left * y * 0.015], 0.044, (0, 1, 0)))
        m.add(kit.box(at(0.47, -0.004, y * 0.082), (0.010, 0.056, 0.046), 'Metal', 0.002, back))
        m.add(strap([on(0.02, y * 0.222, 0.02), on(0.04, y * 0.190, 0.070), on(0.08, y * 0.090, 0.056), buckle + left * y * 0.03], 0.044, ahead))
        m.add(strap([on(0.435, y * 0.120 - 0.055, 0.02), on(0.470, y * 0.120 - 0.045, 0.048), on(0.470, y * 0.120 + 0.045, 0.048), on(0.435, y * 0.120 + 0.055, 0.02)], 0.030, pan[:, 2], 'CabinBlue'))
    m.add(cylinder(buckle - pan[:, 2] * 0.006, buckle + pan[:, 2] * 0.016, 0.031, 'Metal', 24, 0.003))
    m.add(cylinder(buckle + pan[:, 2] * 0.016, buckle + pan[:, 2] * 0.021, 0.018, 'CabinRed', 20, 0.002))


# --- Hands and feet -----------------------------------------------------------------------------------


def stick(m):
    """Between the knees: a boot, a bent column, and a grip full of switches."""
    base = np.array([0.395, 0.0, -1.03])
    m.add(turned([(0.085, 0.0), (0.080, 0.018), (0.060, 0.034), (0.064, 0.050), (0.046, 0.066), (0.050, 0.082), (0.032, 0.098), (0.020, 0.112)], base, (0, 0, 1), 'Rubber', 32))
    m.add(sweep(fillet([base + np.array(p) for p in ((0, 0, 0.08), (0.02, 0, 0.26), (-0.015, 0, 0.375))], 0.10, 6), 0.0155, 'Metal', 16))
    grip = [base + np.array(p) for p in ((-0.014, 0, 0.365), (-0.016, 0, 0.385), (-0.008, 0, 0.425), (-0.004, 0, 0.465), (-0.012, 0, 0.505), (-0.018, 0, 0.535), (-0.020, 0, 0.552))]
    m.add(sweep(grip, [0.020, 0.025, 0.021, 0.020, 0.024, 0.029, 0.020], 'CabinDark', 20))
    head = grip[-1]
    m.add(kit.box(head + np.array([-0.004, 0, -0.004]), (0.056, 0.072, 0.040), 'CabinDark', 0.013))
    m.add(cylinder(head + np.array([-0.012, 0.018, 0.014]), head + np.array([-0.014, 0.018, 0.028]), 0.0095, 'Rubber', 14, 0.002))
    m.add(cylinder(head + np.array([-0.012, -0.020, 0.014]), head + np.array([-0.014, -0.020, 0.022]), 0.0075, 'CabinRed', 14, 0.001))
    m.add(kit.box(head + np.array([0.016, 0, 0.017]), (0.016, 0.018, 0.010), 'Metal', 0.003))
    m.add(kit.box(head + np.array([0.025, 0, -0.030]), (0.012, 0.014, 0.034), 'CabinRed', 0.004))  # the trigger
    m.add(kit.box(grip[1] + np.array([-0.004, 0, -0.002]), (0.060, 0.058, 0.010), 'CabinDark', 0.004))


def throttles(m):
    """Two levers side by side in their slots, on the left console."""
    o = np.array([0.135, 0.360, -0.547])
    m.add(kit.box(o + np.array([0, 0, 0.004]), (0.300, 0.185, 0.034), 'CockpitGrey', 0.010))
    for k, y in enumerate((0.030, -0.030)):
        m.add(kit.box(o + np.array([0.0, y, 0.0215]), (0.250, 0.013, 0.002), 'Rubber', 0.0005))
        foot = o + np.array([0.035, y, 0.020])
        top = foot + np.array([0.028, -0.004, 0.105])
        m.add(cylinder(foot, top, 0.0075, 'Metal', 12))
        m.add(sweep([top + np.array([0, dy, 0]) for dy in (-0.027, -0.023, 0.023, 0.027)], [0.014, 0.021, 0.021, 0.014], 'CabinDark', 18))
        m.add(cylinder(top + np.array([-0.018, 0.0, 0.006]), top + np.array([-0.027, 0.0, 0.009]), 0.0065, ('CabinRed', 'Metal')[k], 12, 0.001))
    for i in range(7):
        m.add(kit.box(o + np.array([-0.105 + 0.035 * i, 0.078, 0.0215]), (0.0025, 0.016, 0.002), 'White', 0.0005))


def pedals(m, floor):
    for side in (-1, 1):
        o = np.array([1.02, side * 0.165, -0.925])
        turn = np.column_stack([(math.cos(0.5), 0, -math.sin(0.5)), (0, 1, 0), (math.sin(0.5), 0, math.cos(0.5))])
        m.add(kit.box(o, (0.016, 0.120, 0.190), 'Metal', 0.005, turn))
        for k in range(4):
            m.add(kit.box(o + turn @ np.array([-0.011, 0, -0.066 + 0.044 * k]), (0.008, 0.105, 0.012), 'Rubber', 0.002, turn))
        for y in (-0.045, 0.045):
            m.add(cylinder(o + turn @ np.array([0.01, y, 0.05]), np.array([1.16, o[1] + y, -0.66]), 0.009, 'Metal', 12))
        m.add(kit.box((0.72, side * 0.165, floor + 0.008), (0.48, 0.125, 0.014), 'Metal', 0.004))  # where the heels rest


# --- The tub, the hood over the panel and the glass ---------------------------------------------------


def tub(m, floor):
    """Floor, side walls up to the sill, consoles, and the bulkhead behind the seat."""
    xs = [-0.95 + 0.10 * i for i in range(23)]
    m.add(grid([[(x, y, floor) for y in (-min(0.470, room(x, floor)), min(0.470, room(x, floor)))] for x in xs], 'CabinDark', False).looking((0, 0, 1)))
    for side in (-1, 1):
        rows = []
        for x in xs:
            w, high = sill(x)
            rows.append([(x, side * y, z) for y, z in ((w + 0.004, high + 0.004), (w - 0.010, high - 0.030), (min(w + 0.020, 0.462), high - 0.15), (min(w + 0.035, 0.470, room(x, -0.52)), -0.52), (min(0.470, room(x, -0.62)), -0.62), (min(0.470, room(x, -0.90)), -0.90), (min(0.470, room(x, floor)), floor))])
        wall = grid(rows, 'CockpitGrey', False)
        m.add(wall.looking((0, -side, 0)))
        for i in range(5):  # stiffeners and a cable along the wall
            x = -0.45 + 0.26 * i
            w, high = sill(x)
            m.add(kit.box((x, side * (min(w + 0.026, 0.462, room(x, -0.36)) - 0.012), -0.425), (0.022, 0.022, 0.19), 'CockpitGrey', 0.005))
        m.add(harness([(x, side * (min(sill(x)[0] + 0.030, 0.466) - 0.022), -0.480 + 0.008 * math.sin(9.0 * x)) for x in np.linspace(-0.60, 0.58, 9)], 0.009, 'Rubber'))
        m.add(kit.box((0.06, side * 0.360, -0.600 - 0.20), (1.10, 0.200, 0.37), 'CockpitGrey', 0.010))  # the console
        m.add(kit.box((0.06, side * 0.258, -0.588), (1.10, 0.012, 0.020), 'CabinDark', 0.004))
        for i in range(4):
            m.add(hex_bolt((-0.40 + 0.31 * i, side * 0.2535, -0.66), (0, -side, 0), 0.008, 0.004))
        # The rail under the glass, with its locks.
        path = [(x, side * (sill(x)[0] - 0.004), sill(x)[1] + 0.006) for x in stations(-1.46, 1.40, 48)]
        m.add(sweep([np.array(p) for p in path], 0.017, 'CabinDark', 10))
        for x in (-0.30, 0.10, 0.46):
            w, high = sill(x)
            m.add(kit.box((x, side * (w - 0.026), high - 0.004), (0.060, 0.022, 0.026), 'CockpitGrey', 0.006))
    rows = []  # the bulkhead leans back with the seat
    for u in np.linspace(0.0, 1.0, 9):
        x, z = -0.23 - 0.335 * u, floor + (sill(-0.565)[1] - 0.020 - floor) * u
        half = min(0.470, room(x, z), sill(x)[0] - 0.006 if z > -0.35 else 1.0)
        rows.append([(x, y, z) for y in np.linspace(-half, half, 7)])
    m.add(grid(rows, 'CockpitGrey', False).looking((1, 0, 0)))
    # The shelf behind the seat, under the glass.
    rows = []
    for x in stations(-1.50, -0.55, 12):
        w, high = sill(x)
        rows.append([(x, y, high - 0.020) for y in np.linspace(-w, w, 9)])
    m.add(grid(rows, 'CabinDark', False).looking((0, 0, 1)))
    for y in (-0.15, 0.12):
        m.add(kit.box((-0.98, y, sill(-0.98)[1] + 0.030), (0.30, 0.20, 0.10), 'CockpitGrey', 0.012))
        m.add([hex_bolt((-0.98 + sx * 0.125, y + sy * 0.080, sill(-0.98)[1] + 0.080), (0, 0, 1), 0.007, 0.004) for sx in (-1, 1) for sy in (-1, 1)])


HOOD = 0.565  # where the lid over the panel begins
hood_rise = smooth([(HOOD, 0.092), (0.80, 0.086), (1.05, 0.055), (1.45, 0.016)])


def hood_at(x, t):
    """A point on the lid; t from -1 (right edge) to 1 (left edge)."""
    w, high = sill(x)
    return np.array([x, w * 0.985 * t, high - 0.012 + hood_rise(x) * (1.0 - abs(t) ** 5.0)])


def hood(m):
    """The glare shield: a dark lid over the panel that runs on to the foot of the windscreen.

    Its edge stands just high enough to leave the whole of the screens in view."""
    rows = [[hood_at(x, t) for t in np.linspace(-1.0, 1.0, 33)] for x in stations(HOOD, 1.42, 18)]
    m.add(grid(rows, 'Rubber').looking((0, 0, 1)))
    lip = [np.array(p) for p in rows[0]]
    m.add(sweep([p - np.array([0, 0, 0.006]) for p in lip], 0.011, 'Rubber', 10))
    under = [[tuple(np.array(p) - (0, 0, 0.012)) for p in rows[0]], [tuple(np.array(p) * (1, 1, 0) + (0.120, 0, -0.300)) for p in rows[0]]]
    m.add(grid(under, 'CabinDark', False).looking((0, 0, -1)))


HUD_LEAN, HUD_MIDDLE, HUD_HALF = math.radians(36.0), np.array([0.585, 0.0, -0.035]), 0.0965


def hud_height(elevation):
    """Where in the HUD's picture (v, 0 the foot, 1 the top) something this high over the horizon (deg) belongs."""
    t = math.tan(math.radians(elevation))
    s = (HUD_MIDDLE[0] * t - HUD_MIDDLE[2]) / (math.cos(HUD_LEAN) + math.sin(HUD_LEAN) * t)
    return 0.5 + 0.5 * s / HUD_HALF


def head_up_display(m):
    """The projector on the hood, and the leaning glass that hangs the figures over the world outside."""
    o = np.array([0.655, 0.0, -0.205])
    m.add(kit.box(o + np.array([0.075, 0, -0.005]), (0.270, 0.165, 0.085), 'CabinDark', 0.016))
    m.add(kit.extrude_outline(rounded(0.130, 0.115, 0.030, 6), 0.0, 0.006, 'Rubber', 0.001).moved(None, o + np.array([0.02, 0, 0.037])))
    lean = HUD_LEAN
    up, across = np.array([-math.sin(lean), 0.0, math.cos(lean)]), np.array([0.0, -1.0, 0.0])
    f = np.column_stack([across, up, np.cross(across, up)])
    middle = HUD_MIDDLE
    outline = rounded(0.205, 0.215, 0.030, 6)
    m.add(kit.extrude_outline(outline, -0.003, 0.003, 'CabinGlass').moved(f, middle))
    m.add(rim(rounded(0.213, 0.223, 0.033, 6), rounded(0.204, 0.214, 0.029, 6), -0.005, 0.005, 'CabinDark', 0.002).moved(f, middle))
    for y in (-1, 1):  # its arms
        m.add(sweep([o + np.array([0.05, y * 0.085, 0.0]), o + np.array([0.0, y * 0.102, 0.055]), middle + f @ np.array([-y * 0.107, -0.05, 0.0]), middle + f @ np.array([-y * 0.107, 0.055, 0.0])], 0.0075, 'CabinDark', 10))
    w, h = 0.094, HUD_HALF
    m.add(Piece([(x, y, 0.006) for x, y in ((-w, -h), (w, -h), (w, h), (-w, h))], [(0, 1, 2, 3)], [[(0, 0), (1, 0), (1, 1), (0, 1)]], 'ScreenHud', False).looking((0, 0, 1)).moved(f, middle))


def canopy(m):
    m.add(grid([canopy_row(x, 40) for x in stations(BACK, FRONT, 60)], 'CabinGlass'))
    for x0, lean, wide, thick in ((0.50, -0.16, 0.050, 0.030), (-1.02, 0.0, 0.070, 0.030)):  # the bows
        path, out = [], []
        for a in np.linspace(0.0, math.pi, 41):
            x = x0 + lean * math.sin(a)
            w, low = sill(x)
            top = glass_top(x)
            path.append((x, (w - 0.022) * math.cos(a) * (1.0 + 0.10 * math.sin(a)), low + 0.004 + (top - low - 0.020) * math.sin(a)))
            out.append((0.0, math.cos(a) / max(w, 0.1), math.sin(a) / max(top - low, 0.1)))
        m.add(beam(path, wide, thick, out, 'CockpitGrey'))
        if x0 > 0.0:  # grips on the front one (no mirrors: they cut into the grips and the bow)
            for i in (5, 35):
                p, q = np.array(path[i]), np.array(path[i + (4 if i < 20 else -4)])
                inward = np.array([-0.055, -0.30 * p[1] / 0.4 * 0.10, 0.0])
                m.add(pipe([p, p + inward, q + inward, q], 0.0085, 'CabinDark', 0.02, 12))
    # The handle that throws the canopy off.
    w, high = sill(0.30)
    m.add(kit.box((0.30, w - 0.034, high - 0.060), (0.100, 0.024, 0.046), 'CabinYellow', 0.006))
    m.add(pipe([(0.265, w - 0.046, high - 0.060), (0.265, w - 0.078, high - 0.060), (0.335, w - 0.078, high - 0.060), (0.335, w - 0.046, high - 0.060)], 0.007, 'CabinDark', 0.014, 10))


def compass(m, o):
    """A ball in a glass: the one that works when nothing else does."""
    m.add(kit.box(o + (0.014, 0, 0), (0.040, 0.056, 0.052), 'CabinDark', 0.010))
    m.add(ring(0.021, 0.003, 0.0, 'Metal', 28, 8).moved(np.column_stack([(0, 1, 0), (0, 0, 1), (1, 0, 0)]), o - (0.006, 0, 0)))
    m.add(ellipsoid(o + (0.008, 0, 0), (0.018, 0.018, 0.018), 'CabinDark', 24, 14))
    m.add(cylinder(o + (0.008, 0, -0.0012), o + (0.008, 0, 0.0012), 0.0184, 'White', 28))


# --- All of it ----------------------------------------------------------------------------------------


def fighter_cockpit():
    m = Model()
    floor = -1.12
    tub(m, floor)
    hood(m)
    sections = fighter_panel()
    build_panel(m, sections)
    for s in sections[4:]:
        m.add(kit.box((0, 0, 0.004), (s.w + 0.010, 0.006, 0.010), 'CabinDark', 0.002).moved(s.m, s.at(0, 0.5 * s.h + 0.002)))
    for side in (-1, 1):  # lamps under the hood
        a, b = hood_at(0.600, side * 0.25), hood_at(0.600, side * 0.80)
        m.add(cylinder(a - (0, 0, 0.012), b - (0, 0, 0.012), 0.005, 'LampPanel', 10))
    for side, slot in ((1, 'LampAmber'), (-1, 'LampOff')):  # the big warning lights, beside the glass
        p = hood_at(HOOD + 0.012, side * 0.45) + (0, 0, 0.010)
        m.add(kit.box(p + (0.006, 0, 0), (0.026, 0.066, 0.034), 'CabinDark', 0.005), kit.box(p - (0.007, 0, 0), (0.004, 0.054, 0.022), slot, 0.001))
    compass(m, hood_at(HOOD + 0.035, -0.74) + (0, 0, 0.020))
    # The wheel lever, at the left screen's foot.
    s = sections[0]
    a, b = s.at(-0.090, -0.150, 0.0), s.at(-0.090, -0.100, 0.075)
    m.add(cylinder(a, b, 0.006, 'Metal', 12))
    m.add(cylinder(b - s.m[:, 0] * 0.010, b + s.m[:, 0] * 0.010, 0.020, 'Rubber', 24, 0.005))
    m.add(cylinder(b - s.m[:, 0] * 0.0115, b + s.m[:, 0] * 0.0115, 0.010, 'LampRed', 18, 0.001))
    ejection_seat(m)
    stick(m)
    throttles(m)
    pedals(m, floor)
    head_up_display(m)
    canopy(m)
    # The oxygen hose from the right console, its mask end clipped to the seat; a book of cards; a small lamp.
    a = np.array([-0.30, -0.300, -0.560])
    path = fillet([a, a + np.array([0.02, 0.01, 0.12]), np.array([-0.02, -0.215, -0.400]), np.array([-0.135, -0.150, -0.360])], 0.07, 12)
    m.add(sweep(path, [0.0165 + 0.0022 * (i % 2) for i in range(len(path))], 'CabinDark', 16))
    m.add(turned([(0.0, 0.0), (0.026, 0.0), (0.026, 0.030), (0.018, 0.038), (0.0, 0.038)], path[-1], path[-1] - path[-2], 'Metal', 20))
    m.add(turned([(0.030, 0.0), (0.030, 0.014), (0.020, 0.022)], a + np.array([0, 0, -0.004]), (0, 0, 1), 'Metal', 20))
    checklist(m, (np.column_stack([(0, -1, 0), (1, 0, 0), (0, 0, 1)]), np.array([-0.46, -0.365, -0.600])))
    w, high = sill(0.12)
    lamp = [np.array([0.06, -(w - 0.02), high - 0.060]), np.array([0.07, -(w - 0.09), high - 0.010]), np.array([0.14, -(w - 0.12), high + 0.010])]
    m.add(sweep(fillet(lamp, 0.04, 6), 0.0055, 'Rubber', 10))
    m.add(turned([(0.0, 0.0), (0.010, 0.0), (0.015, 0.018), (0.015, 0.040), (0.0, 0.040)], lamp[-1], (0.8, 0.35, -0.45), 'CabinDark', 18))
    return to_part(m)
