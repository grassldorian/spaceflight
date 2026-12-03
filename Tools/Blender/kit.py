# Building blocks for the part models (run inside Blender by build_parts.py).
#
# Everything is in part space: metres, z along the part's axis, right-handed. A Model collects
# pieces (vertices, faces, a material slot, texture coordinates in metres) and becomes one mesh:
# smooth where the surface is, sharp at edges, with vertex colours
#   R  ambient occlusion (traced)
#   G  edge wear (convex edges)
#   B  where soot and heat collect (a function of the position the part gives)
# Textures tile in metres (see M_Part), so no part needs textures of its own.

import hashlib
import math

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

TAU = 2.0 * math.pi


def rotation(axis_from, axis_to):
    """3x3 rotation taking one direction to another."""
    return np.array(Vector(axis_from).rotation_difference(Vector(axis_to)).to_matrix())


def rot_z(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])


def polar(radius, angle, z):
    return np.array([radius * math.cos(angle), radius * math.sin(angle), z])


class Piece:
    def __init__(self, vertices, faces, uvs, slot, smooth=True, inside=False, facing=None, axis=(0.0, 0.0, 1.0)):
        self.v = np.asarray(vertices, dtype=float).reshape(-1, 3)
        self.f = [tuple(f) for f in faces]
        self.uv = uvs  # per face, per corner; None: projected from the nearest axis
        self.slot = slot
        self.smooth = smooth
        self.inside = inside  # a surface round its axis that is seen from there
        self.facing = facing  # which way an open, flattish surface looks (None: away from its axis)
        self.axis = axis
        self.swings = False  # it turns with the gimbal; None: stands where the game puts another copy (shades only)

    def moved(self, matrix=None, offset=(0.0, 0.0, 0.0)):
        v = self.v if matrix is None else self.v @ np.asarray(matrix).T
        turn = np.eye(3) if matrix is None else np.asarray(matrix)
        facing = None if self.facing is None else turn @ np.asarray(self.facing, dtype=float)
        piece = Piece(v + np.asarray(offset), self.f, self.uv, self.slot, self.smooth, self.inside, facing, turn @ np.asarray(self.axis, dtype=float))
        piece.swings = self.swings
        return piece

    def looking(self, direction):
        self.facing = np.asarray(direction, dtype=float)
        return self


class Model:
    def __init__(self):
        self.pieces = []

    def add(self, *pieces):
        for p in pieces:
            if isinstance(p, (list, tuple)):
                self.add(*p)
            elif isinstance(p, Model):
                self.add(*p.pieces)
            else:
                self.pieces.append(p)
        return self

    def swing(self, *pieces, how=True):
        """Adds pieces that turn with the gimbal."""
        before = len(self.pieces)
        self.add(*pieces)
        for p in self.pieces[before:]:
            p.swings = how
        return self

    def only(self, swings):
        m = Model()
        m.pieces = [p for p in self.pieces if p.swings is swings]
        return m

    def moved(self, matrix=None, offset=(0.0, 0.0, 0.0)):
        m = Model()
        m.pieces = [p.moved(matrix, offset) for p in self.pieces]
        return m

    def around(self, count, phase=0.0):
        """Copies of it around the axis."""
        m = Model()
        for i in range(count):
            m.add(self.moved(rot_z(phase + TAU * i / count)))
        return m


# --- Pieces -----------------------------------------------------------------------------


def chamfered(points, size, skip_ends=True):
    """A profile with its corners cut by so much."""
    points = [np.asarray(p, dtype=float) for p in points]
    out = []
    for i, p in enumerate(points):
        if (i == 0 or i == len(points) - 1) and skip_ends:
            out.append(p)
            continue
        a, b = points[i - 1] - p, points[(i + 1) % len(points)] - p
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        if la < 1e-9 or lb < 1e-9:
            continue
        if np.dot(a, b) / (la * lb) < -0.93:  # nearly straight
            out.append(p)
            continue
        cut = min(size, 0.4 * la, 0.4 * lb)
        out.append(p + a / la * cut)
        out.append(p + b / lb * cut)
    return out


def with_ends(points, near, longest=0.35):
    """Extra points near both ends of long pieces, so that what darkens an end stays there."""
    out = [points[0]]
    for a, b in zip(points, points[1:]):
        a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
        length = np.linalg.norm(b - a)
        if length > max(longest, 5.0 * near):
            out += [tuple(a + (b - a) * t) for t in (near / length, 2.5 * near / length, 1.0 - 2.5 * near / length, 1.0 - near / length)]
        out.append(tuple(b))
    return out


def lathe(profile, slot, segments=64, start=0.0, arc=TAU, caps=False):
    """A surface of revolution from (radius, z) points. Outside is on the left going up... the
    normals are put right at the end anyway."""
    profile = with_ends([(max(float(r), 0.0), float(z)) for r, z in profile], 0.06)
    closed = abs(arc - TAU) < 1e-6
    columns = segments if closed else segments + 1
    vertices, faces, uvs = [], [], []
    for r, z in profile:
        for i in range(columns):
            a = start + arc * i / segments
            vertices.append((r * math.cos(a), r * math.sin(a), z))
    along = [0.0]
    for (r0, z0), (r1, z1) in zip(profile, profile[1:]):
        along.append(along[-1] + math.hypot(r1 - r0, z1 - z0))
    wide = max(r for r, _ in profile)
    wrap = max(1.0, 2.0 * round(wide * arc / 2.0)) if wide > 0.5 else wide * arc
    for j in range(len(profile) - 1):
        for i in range(segments):
            i1 = (i + 1) % columns if closed else i + 1
            quad = [j * columns + i, j * columns + i1, (j + 1) * columns + i1, (j + 1) * columns + i]
            u0, u1 = wrap * i / segments, wrap * (i + 1) / segments
            uv = [(u0, along[j]), (u1, along[j]), (u1, along[j + 1]), (u0, along[j + 1])]
            if profile[j][0] == 0.0:
                quad, uv = quad[1:], uv[1:]
                quad = [j * columns, quad[1], quad[2]]
            elif profile[j + 1][0] == 0.0:
                quad, uv = quad[:3], uv[:3]
                quad[2] = (j + 1) * columns
            faces.append(quad)
            uvs.append(uv)
    if caps:
        for j in (0, len(profile) - 1):
            ring = [j * columns + i for i in range(columns)]
            faces.append(ring)
            uvs.append([(vertices[k][0], vertices[k][1]) for k in ring])
    return Piece(vertices, faces, uvs, slot)


def fillet(points, radius, steps=6):
    """A polyline with its corners rounded: the way pipes are bent."""
    points = [np.asarray(p, dtype=float) for p in points]
    out = [points[0]]
    for i in range(1, len(points) - 1):
        p = points[i]
        a, b = points[i - 1] - p, points[i + 1] - p
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        a, b = a / la, b / lb
        half = 0.5 * math.acos(max(-1.0, min(1.0, float(np.dot(a, b)))))
        if half > 1.55:
            out.append(p)
            continue
        back = min(radius / math.tan(half), 0.45 * la, 0.45 * lb)
        r = back * math.tan(half)
        bisector = (a + b) / np.linalg.norm(a + b)
        centre = p + bisector * (r / math.sin(half))
        u = (p + a * back - centre) / r
        w = (p + b * back - centre) / r
        angle = math.acos(max(-1.0, min(1.0, float(np.dot(u, w)))))
        for k in range(steps + 1):
            t = k / steps
            out.append(centre + r * (math.sin((1 - t) * angle) * u + math.sin(t * angle) * w) / math.sin(angle))
    out.append(points[-1])
    return out


def sweep(path, radius, slot, sides=12, caps=True, closed=False):
    """A pipe along a path; the radius may change along it."""
    if np.isscalar(radius) and not closed:
        path = with_ends(path, 2.0 * radius, 0.2)
    path = [np.asarray(p, dtype=float) for p in path]
    n = len(path)
    radii = np.full(n, float(radius)) if np.isscalar(radius) else np.asarray(radius, dtype=float)
    tangents = []
    for i in range(n):
        a = path[(i - 1) % n] if closed or i > 0 else path[i]
        b = path[(i + 1) % n] if closed or i < n - 1 else path[i]
        t = b - a
        tangents.append(t / np.linalg.norm(t))
    side = np.cross(tangents[0], (0.0, 0.0, 1.0))
    if np.linalg.norm(side) < 0.1:
        side = np.cross(tangents[0], (1.0, 0.0, 0.0))
    side /= np.linalg.norm(side)
    vertices, along, length = [], [], 0.0
    for i in range(n):
        if i:
            length += np.linalg.norm(path[i] - path[i - 1])
        along.append(length)
        side = side - tangents[i] * np.dot(side, tangents[i])
        side /= np.linalg.norm(side)
        up = np.cross(tangents[i], side)
        for k in range(sides):
            a = TAU * k / sides
            vertices.append(path[i] + radii[i] * (math.cos(a) * side + math.sin(a) * up))
    faces, uvs = [], []
    girth = TAU * float(radii.max())
    for i in range(n if closed else n - 1):
        i1 = (i + 1) % n
        v1 = along[i1] if i1 else length + np.linalg.norm(path[0] - path[-1])
        for k in range(sides):
            k1 = (k + 1) % sides
            faces.append((i * sides + k, i * sides + k1, i1 * sides + k1, i1 * sides + k))
            uvs.append([(girth * k / sides, along[i]), (girth * (k + 1) / sides, along[i]), (girth * (k + 1) / sides, v1), (girth * k / sides, v1)])
    if caps and not closed:
        for i in (0, n - 1):
            faces.append([i * sides + k for k in range(sides)])
            uvs.append([(radii[i] * math.cos(TAU * k / sides), radii[i] * math.sin(TAU * k / sides)) for k in range(sides)])
    return Piece(vertices, faces, uvs, slot)


def pipe(points, radius, slot, bend=None, sides=12):
    return sweep(fillet(points, bend or 3.0 * radius), radius, slot, sides)


def cylinder(a, b, radius, slot, segments=24, bevel=0.0, radius2=None):
    """A closed cylinder (or cone) between two points."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    length = np.linalg.norm(b - a)
    r2 = radius if radius2 is None else radius2
    profile = [(0.0, 0.0), (radius, 0.0), (r2, length), (0.0, length)]
    if bevel > 0.0:
        profile = chamfered(profile, bevel)
    return lathe(profile, slot, segments).moved(rotation((0, 0, 1), (b - a) / length), a)


def turned(profile, a, direction, slot, segments=32):
    """A lathe of (radius, distance) points about an axis starting at a."""
    direction = np.asarray(direction, dtype=float)
    return lathe(profile, slot, segments).moved(rotation((0, 0, 1), direction / np.linalg.norm(direction)), a)


def ring(radius, tube, z, slot, segments=64, sides=12, start=0.0, arc=TAU, tube2=None):
    """A torus about the z axis (tube2: its radius at the other end, as in a volute)."""
    closed = abs(arc - TAU) < 1e-6
    n = segments if closed else segments + 1
    path = [polar(radius, start + arc * i / segments, z) for i in range(n)]
    radii = tube if tube2 is None else [tube + (tube2 - tube) * i / (n - 1) for i in range(n)]
    return sweep(path, radii, slot, sides, closed=closed and tube2 is None)


def ellipsoid(centre, radii, slot, segments=24, rings=12):
    profile = [(math.sin(math.pi * i / rings) if 0 < i < rings else 0.0, -math.cos(math.pi * i / rings)) for i in range(rings + 1)]
    p = lathe(profile, slot, segments)
    p.v = p.v * np.asarray(radii) + np.asarray(centre)
    size = float(np.max(radii))
    p.uv = [[(u * size, v * size) for u, v in corner] for corner in p.uv]
    return p


def box(centre, size, slot, bevel=0.005, matrix=None, steps=2):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
    if bevel > 0.0:
        bmesh.ops.bevel(bm, geom=bm.edges[:] + bm.verts[:], offset=min(bevel, 0.4 * min(size)), segments=steps, affect='EDGES', profile=0.5)
    bm.verts.index_update()
    v = [tuple(x.co) for x in bm.verts]
    f = [tuple(x.index for x in face.verts) for face in bm.faces]
    bm.free()
    return Piece(v, f, None, slot).moved(matrix, centre)


def hex_bolt(centre, direction, radius, height, slot='Metal'):
    p = lathe([(0.0, height), (0.8 * radius, height), (radius, 0.75 * height), (radius, 0.0)], slot, 6)
    p.smooth = False
    return p.moved(rotation((0, 0, 1), direction), centre)


def bolt_ring(centre, direction, radius, count, size, slot='Metal', phase=0.0):
    """Bolts in a circle about an axis, heads towards the direction."""
    direction = np.asarray(direction, dtype=float)
    direction /= np.linalg.norm(direction)
    turn = rotation((0, 0, 1), direction)
    out = []
    for i in range(count):
        out.append(hex_bolt(np.asarray(centre) + turn @ polar(radius, phase + TAU * i / count, 0.0), direction, size, 0.8 * size, slot))
    return out


def flange(centre, direction, radius, thickness, slot='Metal', bolts=8, bolt=None, hub=0.0):
    """A bolted pipe joint: two discs and their bolts."""
    centre, direction = np.asarray(centre, dtype=float), np.asarray(direction, dtype=float)
    direction = direction / np.linalg.norm(direction)
    t = 0.5 * thickness
    g = 0.06 * thickness
    profile = [(0.0, -t), (radius, -t), (radius, -g), (0.97 * radius, -g), (0.97 * radius, g), (radius, g), (radius, t), (0.0, t)]
    out = [turned(chamfered(profile, 0.12 * thickness), centre, direction, slot, 32)]
    size = bolt or 0.11 * radius
    out += bolt_ring(centre + direction * t, direction, radius - 1.5 * size, bolts, size, slot)
    out += bolt_ring(centre - direction * t, -direction, radius - 1.5 * size, bolts, size, slot)
    return out


def harness(points, radius=0.008, slot='Rubber', ties=True):
    """A cable bundle with ties."""
    path = fillet(points, 6.0 * radius, 5)
    out = [sweep(path, radius, slot, 8)]
    if ties:
        length = 0.0
        for a, b in zip(path, path[1:]):
            step = np.linalg.norm(b - a)
            length += step
            if length > 14.0 * radius and step > 2.0 * radius:
                length = 0.0
                middle, d = 0.5 * (a + b), (b - a) / step
                out.append(cylinder(middle - d * 0.5 * radius, middle + d * 0.5 * radius, 1.25 * radius, 'Metal', 10))
    return out


def extrude_outline(outline, z0, z1, slot, bevel=0.0):
    """A flat outline (x, y points, counter-clockwise) pulled up from z0 to z1."""
    n = len(outline)
    bm = bmesh.new()
    low = [bm.verts.new((x, y, z0)) for x, y in outline]
    high = [bm.verts.new((x, y, z1)) for x, y in outline]
    bm.faces.new(list(reversed(low)))
    bm.faces.new(high)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((low[i], low[j], high[j], high[i]))
    if bevel > 0.0:
        bmesh.ops.bevel(bm, geom=bm.edges[:] + bm.verts[:], offset=bevel, segments=2, affect='EDGES', profile=0.5)
    bm.verts.index_update()
    p = Piece([tuple(v.co) for v in bm.verts], [tuple(v.index for v in f.verts) for f in bm.faces], None, slot)
    bm.free()
    return p


def rounded(width, height, radius, steps=5):
    """A rectangle with round corners, counter-clockwise about the origin."""
    out = []
    for cx, cy, a0 in ((1, 1, 0.0), (-1, 1, 0.5 * math.pi), (-1, -1, math.pi), (1, -1, 1.5 * math.pi)):
        for i in range(steps + 1):
            a = a0 + 0.5 * math.pi * i / steps
            out.append((cx * (0.5 * width - radius) + radius * math.cos(a), cy * (0.5 * height - radius) + radius * math.sin(a)))
    return out


def loft(sections, slot, smooth=True):
    """A closed skin over outlines with the same number of points: (outline, scale, z) each."""
    n = len(sections[0][0])
    v = [(x * k, y * k, z) for outline, k, z in sections for x, y in outline]
    f = [(r * n + i, r * n + (i + 1) % n, (r + 1) * n + (i + 1) % n, (r + 1) * n + i) for r in range(len(sections) - 1) for i in range(n)]
    f += [tuple(range(n)), tuple(range((len(sections) - 1) * n, len(sections) * n))]
    return Piece(v, f, None, slot, smooth)


def rim(outer, inner, z0, z1, slot, bevel=0.004):
    """A frame between two outlines with the same number of points."""
    n = len(outer)
    outer, inner = np.asarray(outer, dtype=float), np.asarray(inner, dtype=float)
    step = (inner - outer) / np.maximum(np.linalg.norm(inner - outer, axis=1, keepdims=True), 1e-9) * bevel
    rows = [(outer, z0), (outer, z1 - bevel), (outer + step, z1), (inner - step, z1), (inner, z1 - bevel), (inner, z0)]
    v = [(x, y, z) for o, z in rows for x, y in o]
    f = [(r * n + i, r * n + (i + 1) % n, (r + 1) % 6 * n + (i + 1) % n, (r + 1) % 6 * n + i) for r in range(6) for i in range(n)]
    return Piece(v, f, None, slot)


class Curve:
    """A profile as a curve along its length, for putting things on the surface it makes."""

    def __init__(self, profile):
        self.p = np.asarray(profile, dtype=float)
        self.s = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(self.p, axis=0), axis=1))])
        self.length = self.s[-1]

    def at(self, s):
        return np.array([np.interp(s, self.s, self.p[:, 0]), np.interp(s, self.s, self.p[:, 1])])

    def normal(self, s):
        """Outwards, for a profile that runs so that outside is on its right."""
        e = 0.004 * self.length
        d = self.at(min(s + e, self.length)) - self.at(max(s - e, 0.0))
        d /= np.linalg.norm(d)
        return np.array([d[1], -d[0]])

    def s_at_z(self, z):
        order = np.argsort(self.p[:, 1])
        return float(np.interp(z, self.p[order, 1], self.s[order]))

    def s_at_r(self, r):
        order = np.argsort(self.p[:, 0])
        return float(np.interp(r, self.p[order, 0], self.s[order]))

    def frame(self, s, angle, lift=0.0):
        """(matrix, position) there: x round the body, y along the profile, z outwards."""
        r, z = self.at(s)
        n = self.normal(s)
        out = np.array([n[0] * math.cos(angle), n[0] * math.sin(angle), n[1]])
        x = np.array([-math.sin(angle), math.cos(angle), 0.0])
        y = np.cross(out, x)
        return np.column_stack([x, y, out]), polar(r, angle, z) + out * lift


def panel(curve, s0, s1, a0, a1, lift, slot, bevel=0.004, step=0.12, rows=None):
    """A raised plate on a surface of revolution, with bevelled edges (open towards the surface)."""
    count = max(int(math.ceil((s1 - s0) / max(step * 3.0, 1e-6))), 1) if rows is None else rows
    inner = [s0 + bevel + (s1 - s0 - 2.0 * bevel) * i / count for i in range(count + 1)]
    inner += [s for s in curve.s if s0 + 2.0 * bevel < s < s1 - 2.0 * bevel]
    along = [(s0, 0.0), (s0, lift - bevel)] + [(s, lift) for s in sorted(inner)] + [(s1, lift - bevel), (s1, 0.0)]
    r = max(curve.at(0.5 * (s0 + s1))[0], 0.05)
    count = max(int(math.ceil((a1 - a0) * r / step)), 1)
    b = bevel / r
    around = [(a0, 0.0), (a0, lift - bevel)] + [(a0 + b + (a1 - a0 - 2.0 * b) * i / count, lift) for i in range(count + 1)] + [(a1, lift - bevel), (a1, 0.0)]
    v, uv = [], []
    for s, up in along:
        r0, z0 = curve.at(s)
        n = curve.normal(s)
        for a, side in around:
            h = min(up, side)
            v.append(polar(r0 + n[0] * h, a, z0 + n[1] * h))
            uv.append((a * r, s))
    w = len(around)
    f = [(i * w + j, i * w + j + 1, (i + 1) * w + j + 1, (i + 1) * w + j) for i in range(len(along) - 1) for j in range(w - 1)]
    n, a = curve.normal(0.5 * (s0 + s1)), 0.5 * (a0 + a1)
    return Piece(v, f, [[uv[k] for k in q] for q in f], slot).looking((n[0] * math.cos(a), n[0] * math.sin(a), n[1]))


def fluted(profile, count, depth, slot, sides=4):
    """A nozzle wall made of tubes side by side: a lathe whose radius swells with every tube."""
    columns = count * sides
    v, uv = [], []
    for r, z in profile:
        d = min(depth, 0.5 * TAU * r / count)
        for j in range(columns):
            t = (j % sides) / sides
            v.append(polar(r + d * (math.sqrt(max(1.0 - (2.0 * t - 1.0) ** 2, 0.0)) - 0.0), TAU * j / columns, z))
    length = 0.0
    lengths = [0.0]
    for (r0, z0), (r1, z1) in zip(profile, profile[1:]):
        length += math.hypot(r1 - r0, z1 - z0)
        lengths.append(length)
    f, uvs = [], []
    for i in range(len(profile) - 1):
        for j in range(columns):
            k = (j + 1) % columns
            f.append((i * columns + j, i * columns + k, (i + 1) * columns + k, (i + 1) * columns + j))
            r = 0.5 * (profile[i][0] + profile[i + 1][0])
            uvs.append([(TAU * j / columns * r, lengths[i]), (TAU * (j + 1) / columns * r, lengths[i]), (TAU * (j + 1) / columns * r, lengths[i + 1]), (TAU * j / columns * r, lengths[i + 1])])
    return Piece(v, f, uvs, slot)


def foil(matrix, centre, width, height, slot='Gold', crease=0.014, step=0.014, seed=1, puff=0.014):
    """A blanket of crinkled foil: x and y of the matrix across it, z outwards."""
    nx, ny = max(int(width / step), 4), max(int(height / step), 4)
    random = np.random.default_rng(seed)
    # Folds: a few facets, each the highest of some random planes.
    planes = [(random.uniform(-0.5, 0.5) * width, random.uniform(-0.5, 0.5) * height, random.uniform(-0.4, 0.4), random.uniform(-0.4, 0.4)) for _ in range(int(20 + 900 * width * height))]
    v, uv = [], []
    for i in range(ny + 1):
        for j in range(nx + 1):
            x, y = width * (j / nx - 0.5), height * (i / ny - 0.5)
            edge = min(1.0, 6.0 * min(j / nx, 1.0 - j / nx)) * min(1.0, 6.0 * min(i / ny, 1.0 - i / ny))
            near = sorted((math.hypot(x - px, y - py), a, b, px, py) for px, py, a, b in planes)[:2]
            d0, a, b, px, py = near[0]
            fold = crease * min((near[1][0] - d0) / 0.06, 1.0) + (a * (x - px) + b * (y - py))
            v.append((x, y, edge * (puff + fold)))
            uv.append((x, y))
    w = nx + 1
    f = [(i * w + j, i * w + j + 1, (i + 1) * w + j + 1, (i + 1) * w + j) for i in range(ny) for j in range(nx)]
    return Piece(v, f, [[uv[k] for k in q] for q in f], slot, False).looking((0, 0, 1)).moved(matrix, centre)


def rao_bell(throat, exit_radius, length, entry_angle=38.0, exit_angle=10.0, points=28):
    """A bell nozzle's inner contour, (radius, distance below the throat): an arc of 0.382 throat
    radii out of the throat, then a parabola (as a Bezier curve) to the exit."""
    tn, te = math.radians(entry_angle), math.radians(exit_angle)
    contour = []
    for i in range(7):
        a = tn * i / 6
        contour.append((throat + 0.382 * throat * (1.0 - math.cos(a)), 0.382 * throat * math.sin(a)))
    (rn, xn), (re, xe) = contour[-1], (exit_radius, length)
    m1, m2 = math.tan(tn), math.tan(te)
    xq = ((re - m2 * xe) - (rn - m1 * xn)) / (m1 - m2)
    rq = rn + m1 * (xq - xn)
    for i in range(1, points + 1):
        t = i / points
        contour.append(((1 - t) ** 2 * rn + 2 * (1 - t) * t * rq + t * t * re, (1 - t) ** 2 * xn + 2 * (1 - t) * t * xq + t * t * xe))
    return contour


def at_distance(contour, x):
    """The contour's radius a distance below the throat."""
    for (r0, x0), (r1, x1) in zip(contour, contour[1:]):
        if x0 <= x <= x1:
            return r0 + (r1 - r0) * (x - x0) / max(x1 - x0, 1e-9)
    return contour[-1][0]


# --- To a mesh --------------------------------------------------------------------------


def _hemisphere(count):
    """Cosine-weighted directions about +z."""
    out = []
    for i in range(count):
        u, a = (i + 0.5) / count, TAU * 0.6180339887 * i
        r = math.sqrt(u)
        out.append(Vector((r * math.cos(a), r * math.sin(a), math.sqrt(1.0 - u))))
    return out


def surroundings(model):
    """What shades a part of the model that is built by itself."""
    vertices, faces = [], []
    for p in model.pieces:
        faces += [tuple(len(vertices) + i for i in f) for f in p.f if len(set(f)) > 2]
        vertices += [tuple(v) for v in p.v]
    return BVHTree.FromPolygons(vertices, faces)


def build(model, name, soot=None, sharp=32.0, reach=0.6, rays=40, inset=0.0, around=None, inner=0.0):
    """One Blender object from all pieces. reach: how far away things darken a point (m).
    around: surroundings() of the whole, where this is only a part of it.
    inner: the darkest that surfaces seen from inside get (nozzles: light gets everywhere in them).
    inset: trace from this far in from each face's corners towards its middle, not from the corners (a
    long member's corners all sit in its joints, and would darken the whole of it)."""
    slots = []
    vertices, faces, uvs, indices, smooth, owner = [], [], [], [], [], []
    base = 0
    for number, p in enumerate(model.pieces):
        if p.slot not in slots:
            slots.append(p.slot)
        slot = slots.index(p.slot)
        vertices.append(p.v)
        for k, f in enumerate(p.f):
            f = list(f)
            if len(set(f)) < 3:
                continue
            faces.append([base + i for i in f])
            indices.append(slot)
            smooth.append(p.smooth)
            owner.append(number)
            if p.uv is not None:
                uvs.append(p.uv[k])
            else:
                pts = p.v[f]
                normal = np.cross(pts[1] - pts[0], pts[2] - pts[0]) if len(f) == 3 else np.cross(pts[2] - pts[0], pts[3 % len(f)] - pts[1])
                axis = int(np.argmax(np.abs(normal)))
                a, b = [(1, 2), (0, 2), (0, 1)][axis]
                uvs.append([(q[a], q[b]) for q in pts])
        base += len(p.v)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(v) for v in np.concatenate(vertices)], [], faces)
    for slot in slots:
        mesh.materials.append(bpy.data.materials.get(slot) or bpy.data.materials.new(slot))
    mesh.polygons.foreach_set('material_index', indices)
    mesh.polygons.foreach_set('use_smooth', smooth)
    layer = mesh.uv_layers.new(name='Metres')
    layer.data.foreach_set('uv', np.array([c for face in uvs for c in face], dtype=np.float32).ravel())
    # Outward normals, piece by piece (each is a closed or at least consistent shell).
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.faces.ensure_lookup_table()
    start = 0
    while start < len(owner):
        piece = model.pieces[owner[start]]
        end = start
        while end < len(owner) and owner[end] == owner[start]:
            end += 1
        members = [bm.faces[i] for i in range(start, end)]
        start = end
        areas = np.array([f.calc_area() for f in members])
        normals = np.array([tuple(f.normal) for f in members])
        if piece.facing is not None:
            turned_round = float(np.sum(areas * (normals @ piece.facing))) < 0.0
        else:
            centres = np.array([tuple(f.calc_center_median()) for f in members]) - 0.5 * (piece.v.min(axis=0) + piece.v.max(axis=0))
            axis = np.asarray(piece.axis, dtype=float)
            away = centres - np.outer(centres @ axis, axis)
            away /= np.maximum(np.linalg.norm(away, axis=1, keepdims=True), 1e-9)
            outward = float(np.sum(areas * np.sum(normals * away, axis=1)))
            turned_round = outward < -0.02 * areas.sum() if not piece.inside else outward > 0.0
        if turned_round:
            for f in members:
                f.normal_flip()
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    mesh.set_sharp_from_angle(angle=math.radians(sharp))
    modifier = obj.modifiers.new('Normals', 'WEIGHTED_NORMAL')
    modifier.keep_sharp = True
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.modifier_apply(modifier='Normals')
    _colour(mesh, soot, reach, rays, inset, around, np.concatenate([np.full(len(p.v), inner if p.inside else 0.0) for p in model.pieces]))
    return obj


def _colour(mesh, soot, reach, rays, inset, tree, least):
    n = len(mesh.vertices)
    tree = tree or BVHTree.FromPolygons([v.co for v in mesh.vertices], [tuple(p.vertices) for p in mesh.polygons])
    directions = _hemisphere(rays)
    # Convexity: how far the neighbours lie below the vertex's plane.
    flat = np.zeros(3 * n, dtype=np.float32)
    mesh.vertices.foreach_get('normal', flat)
    normals = flat.reshape(-1, 3).astype(float)
    mesh.vertices.foreach_get('co', flat)
    positions = flat.reshape(-1, 3).astype(float)
    bend, count = np.zeros(n), np.zeros(n)
    for e in mesh.edges:
        a, b = e.vertices
        d = positions[b] - positions[a]
        length = np.linalg.norm(d)
        if length < 1e-7:
            continue
        bend[a] -= np.dot(normals[a], d) / length
        bend[b] += np.dot(normals[b], d) / length
        count[a] += 1
        count[b] += 1
    wear = np.clip((bend / np.maximum(count, 1) - 0.12) * 3.0, 0.0, 1.0)

    def seen(position, normal):
        turn = Vector((0, 0, 1)).rotation_difference(normal).to_matrix()
        origin = Vector(position) + normal * 2e-3
        blocked = 0.0
        for d in directions:
            hit = tree.ray_cast(origin, turn @ d, reach)
            if hit[0] is not None:
                blocked += 1.0 - hit[3] / reach
        return 1.0 - blocked / len(directions)

    dirt = np.array([soot(p) for p in positions]) if soot else np.zeros(n)
    if inset > 0.0:
        corners = np.array([tuple(c.vector) for c in mesh.corner_normals])
        shared = {}
        for p in mesh.polygons:
            middle = np.array(tuple(p.center))
            for loop, v in zip(p.loop_indices, p.vertices):
                # Corners that share a smooth edge share the shade.
                key = (v, *np.round(corners[loop], 2))
                shared.setdefault(key, []).append((loop, seen(positions[v] + inset * (middle - positions[v]), p.normal)))
        colours = np.ones((len(mesh.loops), 4), dtype=np.float32)
        for (v, *_), values in shared.items():
            shade = sum(value for _, value in values) / len(values)
            for loop, _ in values:
                colours[loop, :3] = shade, wear[v], min(max(dirt[v], 0.0), 1.0)
        attribute = mesh.color_attributes.new('Shade', 'FLOAT_COLOR', 'CORNER')
        attribute.data.foreach_set('color', colours.ravel())
        mesh.color_attributes.active_color = attribute
        mesh.color_attributes.render_color_index = 0
        return
    occlusion = np.array([seen(positions[i], Vector(normals[i])) if np.linalg.norm(normals[i]) > 0.5 else 1.0 for i in range(n)])
    colours = np.ones((n, 4), dtype=np.float32)
    colours[:, 0] = np.maximum(occlusion, least)
    colours[:, 1] = wear
    colours[:, 2] = np.clip(dirt, 0.0, 1.0)
    attribute = mesh.color_attributes.new('Shade', 'FLOAT_COLOR', 'POINT')
    attribute.data.foreach_set('color', colours.ravel())
    mesh.color_attributes.active_color = attribute
    mesh.color_attributes.render_color_index = 0


def export(obj, path):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={'MESH'}, mesh_smooth_type='FACE', use_tspace=False,
                             colors_type='LINEAR', apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE', bake_anim=False, use_mesh_modifiers=True)


def fingerprint(obj):
    """A hash of everything the game sees of it."""
    mesh = obj.data
    digest = hashlib.md5(' '.join(m.name for m in mesh.materials).encode())
    for things, name, kind, width in ((mesh.vertices, 'co', np.float32, 3), (mesh.loops, 'vertex_index', np.int32, 1), (mesh.polygons, 'material_index', np.int32, 1),
                                      (mesh.uv_layers.active.data, 'uv', np.float32, 2), (mesh.color_attributes.active_color.data, 'color', np.float32, 4)):
        values = np.zeros(len(things) * width, dtype=kind)
        things.foreach_get(name, values)
        digest.update(np.round(values, 5).tobytes())
    return digest.hexdigest()


# --- Previews ---------------------------------------------------------------------------

LOOKS = {  # slot: colour, metal, roughness (the game's finishes, roughly)
    'Paint': ((0.8, 0.8, 0.8), 0.0, 0.45), 'Metal': ((0.55, 0.55, 0.57), 1.0, 0.35), 'Dark': ((0.06, 0.06, 0.065), 0.2, 0.5),
    'Nozzle': ((0.32, 0.29, 0.27), 1.0, 0.38), 'Copper': ((0.75, 0.38, 0.22), 1.0, 0.35), 'Gold': ((0.9, 0.62, 0.2), 1.0, 0.3),
    'Rubber': ((0.03, 0.03, 0.03), 0.0, 0.7), 'Glass': ((0.02, 0.025, 0.03), 0.0, 0.06), 'Ablator': ((0.2, 0.12, 0.08), 0.0, 0.9),
    'Tiles': ((0.07, 0.07, 0.075), 0.0, 0.75), 'Foam': ((0.7, 0.4, 0.2), 0.0, 0.9), 'Blanket': ((0.75, 0.75, 0.72), 0.0, 0.8),
    'White': ((0.85, 0.85, 0.85), 0.0, 0.5), 'Red': ((0.5, 0.03, 0.02), 0.0, 0.5), 'Fabric': ((0.8, 0.35, 0.1), 0.0, 0.8),
}


def use_cycles(scene, samples):
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    try:
        preferences = bpy.context.preferences.addons['cycles'].preferences
        preferences.compute_device_type = 'CUDA'
        preferences.get_devices()
        for device in preferences.devices:
            device.use = device.type == 'CUDA'
        scene.cycles.device = 'GPU'
    except Exception as error:
        print('previews on the CPU:', error)


def shade_materials(materials):
    for material in materials:
        colour, metal, rough = LOOKS.get(material.name, ((0.5, 0.0, 0.5), 0.0, 0.5))
        material.use_nodes = True
        tree = material.node_tree
        shader = tree.nodes['Principled BSDF']
        shader.inputs['Metallic'].default_value = metal
        shader.inputs['Roughness'].default_value = rough
        shade = tree.nodes.new('ShaderNodeVertexColor')
        shade.layer_name = 'Shade'
        split = tree.nodes.new('ShaderNodeSeparateColor')
        tree.links.new(shade.outputs['Color'], split.inputs['Color'])
        mix = tree.nodes.new('ShaderNodeMix')
        mix.data_type = 'RGBA'
        mix.blend_type = 'MULTIPLY'
        mix.inputs[0].default_value = 0.8
        mix.inputs[6].default_value = (*colour, 1.0)
        tree.links.new(split.outputs['Red'], mix.inputs[7])
        tree.links.new(mix.outputs[2], shader.inputs['Base Color'])


def preview(obj, path, direction=(1.0, -1.35, 0.35), focus=None, reach=None, size=(1000, 1000), samples=48):
    """A quick Cycles picture (focus, reach: what to look at and how much round it)."""
    scene = bpy.context.scene
    use_cycles(scene, samples)
    shade_materials([m for m in bpy.data.materials if m.name in LOOKS and not m.use_nodes])
    box = [Vector(c) for c in obj.bound_box]
    centre = sum(box, Vector()) / 8.0
    radius = max((c - centre).length for c in box)
    for o in [o for o in scene.objects if o.type in ('LIGHT', 'CAMERA')]:
        bpy.data.objects.remove(o)
    d = Vector(direction).normalized()
    camera = bpy.data.objects.new('Camera', bpy.data.cameras.new('Camera'))
    camera.data.lens = 70
    camera.location = (centre if focus is None else Vector(focus)) + d * (radius if reach is None else reach) * 3.6
    camera.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
    scene.collection.objects.link(camera)
    scene.camera = camera
    for where, energy, wide in (((1.5, -0.6, 1.4), 900, 1.0), ((-1.6, -1.0, 0.3), 300, 1.5), ((-0.3, 1.6, 1.0), 600, 1.0)):
        light = bpy.data.objects.new('Light', bpy.data.lights.new('Light', 'AREA'))
        light.data.energy = energy * radius * radius / 4.0
        light.data.size = wide * radius
        light.location = centre + Vector(where) * radius * 2.2
        light.rotation_euler = (centre - light.location).to_track_quat('-Z', 'Y').to_euler()
        scene.collection.objects.link(light)
    world = scene.world or bpy.data.worlds.new('World')
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes['Background'].inputs[0].default_value = (0.25, 0.28, 0.33, 1.0)
    world.node_tree.nodes['Background'].inputs[1].default_value = 0.8
    scene.view_settings.view_transform = 'AgX'
    scene.render.resolution_x, scene.render.resolution_y = size
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
