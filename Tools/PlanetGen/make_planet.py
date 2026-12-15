"""Turns planetgen's output into what the game reads for the home planet.

    python -I Tools/PlanetGen/make_planet.py <planetgen output folder> [heights] [water] [colour] [lights] [normals] [climate] [surface]

With no steps it does them all, in that order (water, normals and climate need the heights).
planetgen writes float32 cube faces of cell centres (rows of increasing v), and sea.u8 (1 where the
cell is sea; without it, ground below zero counts as sea); this writes:
  Data/Terrain/Earth/heights.r16 + terrain.json  heights on the nodes between the cells (C + 1 a
                                     side), int16, lake beds included
  Data/Terrain/Earth/coast.bin       the water map (version 2): distance to the shore and the level
                                     of the water there, for the sea and every lake; format below
  Data/Raw/derived/Earth/color_f*.png   colour, alpha = water (sea and lakes)
  Data/Raw/derived/Earth/lights_f*.png  towns at night (at most LIGHTS_MAX px a side)
  Data/Raw/derived/Earth/normal_f*.png  relief normals for terrain seen from far away
  Data/Weather/earth_climate.bin     the climate grid for WeatherCore (Tools/Terrain/make_tiles.py)
  Data/Terrain/Earth/surface.bin     what grows there and what the ground is (terrain::SurfaceMap):
                                     header <4sII> 'PSSU', 1, px a face side; then 6 faces of rows of
                                     increasing v, RGBA8 a px: tree cover, warmth (-20 to 30 C),
                                     moisture (0 to 2), loose sand
  Data/Raw/derived/Earth/surface_f*.png the same for the ground material (row 0 at v = +1)
Faces and their axes are those of Source/TerrainCore/Public/Terrain/CubeSphere.h.

Water map, version 2 (read by terrain::CoastMap):
  header <4sIIIfI>: 'PSCO', 2, tiles per face side, cells per tile side, metres per step, tile count
  directory: int32 per tile (6 x tiles x tiles): -1 land far from water, -2 sea far from the shore,
             -3 - k the k-th lake of the table far from its shore, else the index of a tile record
  lake table: uint32 count, then float32 levels (m)
  tile records: float32 palette[4] (water levels), int8 distance[(cells + 1)^2] (steps, positive on
             land), uint8 palette index[(cells + 1)^2] (the water nearest to each node)
"""
import gc
import json
import math
import os
import struct
import sys
import time

import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TERRAIN = os.path.join(ROOT, 'Data', 'Terrain', 'Earth')
DERIVED = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Earth')
sys.path.insert(0, os.path.join(ROOT, 'Tools', 'Terrain'))

FACES = [
    ((1, 0, 0), (0, 1, 0), (0, 0, 1)),
    ((-1, 0, 0), (0, -1, 0), (0, 0, 1)),
    ((0, 1, 0), (-1, 0, 0), (0, 0, 1)),
    ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
    ((0, 0, 1), (0, 1, 0), (-1, 0, 0)),
    ((0, 0, -1), (0, 1, 0), (1, 0, 0)),
]
AXES = np.array(FACES, dtype=np.float64)  # [face, n/a/b, xyz]

RADIUS = 1274200.0      # m: Earth's 6,371 km at 1/5 (Astro/Constants.h)
NO_LAKE = -1.0e4        # planetgen's lake value where there is none
TILE_CELLS = 32         # water map: cells per tile side (128 tiles a face side at 4096 cells)
UNIT = 50.0             # metres per step of the water map's distances
LIGHTS_MAX = 4096       # px a face side for the towns at night: finer would show nothing more
SURFACE_PX = 2048       # px a face side of the surface map: about 1 km
PROBES = [('Launch site', 28.5729, -80.649), ('Ring Sea', 38.0, -111.0), ('Great Lake', 52.0, -90.0), ('Deep Lake', 57.0, 92.0)]


def say(*args):
    print(time.strftime('%H:%M:%S'), *args, flush=True)


# --- The cube sphere -------------------------------------------------------------------

def face_directions(face, u, v):
    n, a, b = AXES[face]
    d = n + a * np.tan(np.pi / 4 * u)[..., None] + b * np.tan(np.pi / 4 * v)[..., None]
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def to_face(d):
    """Face, u and v of directions (the inverse of face_directions)."""
    ax, ay, az = np.abs(d[..., 0]), np.abs(d[..., 1]), np.abs(d[..., 2])
    face = np.where((ax >= ay) & (ax >= az), np.where(d[..., 0] >= 0, 0, 1),
                    np.where(ay >= az, np.where(d[..., 1] >= 0, 2, 3), np.where(d[..., 2] >= 0, 4, 5)))
    n, a, b = AXES[face, 0], AXES[face, 1], AXES[face, 2]
    along = np.sum(d * n, axis=-1)
    u = np.arctan(np.sum(d * a, axis=-1) / along) / (np.pi / 4)
    v = np.arctan(np.sum(d * b, axis=-1) / along) / (np.pi / 4)
    return face, u, v


def lat_lon(d):
    return np.arcsin(np.clip(d[..., 2], -1.0, 1.0)), np.arctan2(d[..., 1], d[..., 0])


def lat_lon_direction(lat_deg, lon_deg):
    lat, lon = math.radians(lat_deg), math.radians(lon_deg)
    return np.array([math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat)])


def cell_lookup(faces, d, cells):
    """Values of the cells (nearest) that directions fall in; faces: [6, C, C]."""
    f, u, v = to_face(d)
    i = np.clip(np.floor((u + 1.0) * 0.5 * cells).astype(np.int64), 0, cells - 1)
    j = np.clip(np.floor((v + 1.0) * 0.5 * cells).astype(np.int64), 0, cells - 1)
    return faces[f, j, i]


def node_lookup(faces, d):
    """Bilinear values of node grids (faces: [6, N, N]) at directions."""
    n = faces.shape[-1]
    f, u, v = to_face(d)
    x = np.clip((u + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
    y = np.clip((v + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
    i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = x - i, y - j
    top = faces[f, j, i] * (1 - fx) + faces[f, j, i + 1] * fx
    bottom = faces[f, j + 1, i] * (1 - fx) + faces[f, j + 1, i + 1] * fx
    return top * (1 - fy) + bottom * fy


def extend(faces, face, margin, nodes):
    """One face with a border of `margin` samples taken from its neighbours.
    nodes: the grid holds nodes (u = -1 + 2i/(N-1)), else cell centres (u = -1 + (2i+1)/C)."""
    size = faces.shape[-1]
    out = np.empty((size + 2 * margin, size + 2 * margin), dtype=faces.dtype)
    out[margin:margin + size, margin:margin + size] = faces[face]
    index = np.arange(-margin, size + margin)
    s = -1.0 + 2.0 * index / (size - 1) if nodes else -1.0 + (2.0 * index + 1.0) / size
    whole = slice(0, size + 2 * margin)
    strips = [(slice(0, margin), whole), (slice(size + margin, size + 2 * margin), whole),
              (slice(margin, size + margin), slice(0, margin)), (slice(margin, size + margin), slice(size + margin, size + 2 * margin))]
    for rows, cols in strips:
        u, v = np.meshgrid(s[cols], s[rows])
        d = face_directions(face, u, v)
        out[rows, cols] = node_lookup(faces, d) if nodes else cell_lookup(faces, d, size)
    return out


def metres_per_unit_u(u, v):
    """Metres on the ground per unit of face coordinate, near enough (the cell's mean size)."""
    tu, tv = np.tan(np.pi / 4 * u), np.tan(np.pi / 4 * v)
    area = (1 + tu * tu) * (1 + tv * tv) / (1 + tu * tu + tv * tv) ** 1.5
    return RADIUS * (np.pi / 4) * np.sqrt(area)


# --- Inputs ------------------------------------------------------------------------------

class Planet:
    def __init__(self, folder):
        self.folder = folder
        size = os.path.getsize(os.path.join(folder, 'height.f32'))
        self.cells = int(round(math.sqrt(size / 24)))
        c = self.cells
        self.height = np.memmap(os.path.join(folder, 'height.f32'), dtype='<f4', mode='r', shape=(6, c, c))
        self.lake = np.memmap(os.path.join(folder, 'lake.f32'), dtype='<f4', mode='r', shape=(6, c, c))
        # Which cells are sea; older outputs have no mask, and there ground below zero is sea.
        sea = os.path.join(folder, 'sea.u8')
        self.sea = np.memmap(sea, dtype='u1', mode='r', shape=(6, c, c)) if os.path.exists(sea) else None
        self._nodes = None
        self._levels = None
        self._touch = None
        self._water = None
        self._scratch = []
        say('planet', folder, c, 'cells a face side')

    def scratch(self, name, dtype, shape):
        """A field of the whole planet in a file next to planetgen's output (so it needn't fit in memory)."""
        path = os.path.join(self.folder, name)
        self._scratch.append(path)
        return np.memmap(path, dtype=dtype, mode='w+', shape=shape)

    def close(self):
        """Lets go of the fields and deletes the scratch files."""
        self._nodes = self._levels = self._touch = self._water = None
        gc.collect()
        for path in self._scratch:
            if os.path.exists(path):
                os.remove(path)
        self._scratch = []

    def water_level(self):
        """Per cell: the level of its water (sea 0, a lake its own), NaN on land."""
        if self._water is None:
            c = self.cells
            out = self.scratch('water.f32', np.float32, (6, c, c))
            for f in range(6):
                lake = np.asarray(self.lake[f])
                out[f] = np.where(lake > NO_LAKE * 0.5, lake, np.where(self.is_sea(f), 0.0, np.nan))
            self._water = out
        return self._water

    def is_sea(self, face, rows=slice(None)):
        """Per cell of a face (or some of its rows): whether it is sea. The floor of a dry basin is
        below zero but land."""
        if self.sea is not None:
            return np.asarray(self.sea[face, rows]) > 0
        return np.asarray(self.height[face, rows]) < 0.0

    def node_heights(self):
        """Heights on the nodes between cells: cubic through the four cells either way."""
        if self._nodes is None:
            c = self.cells
            w = np.array([-1.0, 9.0, 9.0, -1.0], dtype=np.float32) / 16.0
            out = self.scratch('nodes.f32', np.float32, (6, c + 1, c + 1))
            for f in range(6):
                e = extend(self.height, f, 2, nodes=False)  # cell k sits at e[k + 2]
                rows = sum(w[k] * e[k:k + c + 1, :] for k in range(4))
                out[f] = sum(w[k] * rows[:, k:k + c + 1] for k in range(4))
            self._nodes = out
        return self._nodes

    def node_levels(self):
        """Per node: the level of the nearest water (the sea or a lake). A node whose cells are all
        land is land: where the nearest water lies higher up in another basin (a lake on a plateau
        over the country at its foot), its level is the sea's, so that nothing lifts it."""
        if self._levels is None:
            c = self.cells
            margin = 40
            level = self.water_level()
            nodes = self.node_heights()
            out = self.scratch('levels.f32', np.float32, (6, c + 1, c + 1))
            self._touch = self.scratch('touch.u8', np.bool_, (6, c + 1, c + 1))
            for f in range(6):
                e = extend(level, f, margin, nodes=False)
                water = ~np.isnan(e)
                if not water.any():
                    out[f] = 0.0
                    self._touch[f] = False
                    continue
                distance, (iy, ix) = distance_transform_edt(~water, return_indices=True)
                distance = distance.astype(np.float32)
                nearest = e[iy, ix]
                del iy, ix, e, water
                # Node (i, j) touches cells i-1..i, j-1..j: take the one nearest to water (the first of equals).
                best_d = best_l = None
                for dj in (0, 1):
                    for di in (0, 1):
                        d = distance[margin - 1 + dj:margin + c + dj, margin - 1 + di:margin + c + di]
                        lv = nearest[margin - 1 + dj:margin + c + dj, margin - 1 + di:margin + c + di]
                        if best_d is None:
                            best_d, best_l = d.copy(), lv.copy()
                        else:
                            closer = d < best_d
                            best_d = np.where(closer, d, best_d)
                            best_l = np.where(closer, lv, best_l)
                del distance, nearest
                touch = best_d == 0.0
                self._touch[f] = touch
                under = ~touch & (nodes[f] < best_l)
                out[f] = np.where(under, np.minimum(best_l, 0.0), best_l)
                say('levels face', f, '(%d land nodes below the level of water elsewhere)' % int(under.sum()))
            self._levels = out
        return self._levels

    def node_touches_water(self):
        """Per node: whether one of the four cells round it is water."""
        self.node_levels()
        return self._touch


# --- Heights -----------------------------------------------------------------------------

def write_heights(planet):
    nodes = planet.node_heights()
    n = nodes.shape[-1]
    lo = min(float(np.asarray(nodes[f]).min()) for f in range(6))
    hi = max(float(np.asarray(nodes[f]).max()) for f in range(6))
    scale = math.ceil(max(abs(lo), abs(hi)) / 32000.0 / 0.05) * 0.05
    os.makedirs(TERRAIN, exist_ok=True)
    with open(os.path.join(TERRAIN, 'heights.r16'), 'wb') as f:
        for face in range(6):
            f.write(np.clip(np.round(np.asarray(nodes[face]) / scale), -32768, 32767).astype('<i2').tobytes())
    probes = []
    for name, lat, lon in PROBES:
        h = float(node_lookup(nodes, lat_lon_direction(lat, lon)[None])[0])
        probes.append({'name': name, 'latitude': lat, 'longitude': lon, 'height': round(h, 1)})
    meta = {'resolution': n, 'heightScale': scale, 'heightOffset': 0.0, 'minHeight': round(lo, 1), 'maxHeight': round(hi, 1),
            'source': 'Tools/PlanetGen (Data/Planet/home.txt)', 'probes': probes}
    with open(os.path.join(TERRAIN, 'terrain.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, indent=2)
    say('heights', n, 'nodes, scale', scale, 'range', round(lo), round(hi), probes)


# --- Water map ---------------------------------------------------------------------------

def signed_distance_steps(planet, relative):
    """Steps of UNIT metres to the nearest shore at every node of every face, positive on land,
    from the heights over the nearest water's level (relative, [6, N, N]) at twice the resolution."""
    n = relative.shape[-1]
    margin = 40  # nodes: past the farthest distance stored (127 steps) where cells are smallest
    block = 512
    out = np.empty((6, n, n), dtype=np.int8)
    for face in range(6):
        e = extend(relative, face, margin, nodes=True)
        for top in range(0, n, block):
            bottom = min(top + block, n)
            r = e[top:bottom + 2 * margin, :]  # node row j is row j + margin of e
            rows, cols = r.shape
            fine = np.empty((2 * rows - 1, 2 * cols - 1), dtype=np.float32)
            fine[0::2, 0::2] = r
            fine[1::2, 0::2] = 0.5 * (r[:-1] + r[1:])
            fine[0::2, 1::2] = 0.5 * (r[:, :-1] + r[:, 1:])
            fine[1::2, 1::2] = 0.25 * (r[:-1, :-1] + r[1:, :-1] + r[:-1, 1:] + r[1:, 1:])
            water = fine < 0.0
            if water.all():
                distance = np.full(fine.shape, -1e9, dtype=np.float32)
            elif not water.any():
                distance = np.full(fine.shape, 1e9, dtype=np.float32)
            else:
                distance = distance_transform_edt(~water).astype(np.float32) - distance_transform_edt(water).astype(np.float32)
                distance -= 0.5 * np.sign(distance)
                distance = gaussian_filter(distance, 1.2)
            node_d = distance[2 * margin:2 * margin + 2 * (bottom - top):2, 2 * margin:2 * margin + 2 * n:2]
            j = np.arange(top, bottom)
            u, v = np.meshgrid(-1.0 + 2.0 * np.arange(n) / (n - 1), -1.0 + 2.0 * j / (n - 1))
            # One fine step is half a node spacing: 1 / (n - 1) in u.
            metres = node_d * metres_per_unit_u(u, v) / (n - 1)
            out[face, top:bottom] = np.clip(np.round(metres / UNIT), -127, 127).astype(np.int8)
        say('water face', face, 'water %.1f%%' % (100.0 * (out[face] < 0).mean()))
    return out


def write_water(planet):
    heights = planet.node_heights()
    levels = planet.node_levels()
    touch = planet.node_touches_water()
    n = heights.shape[-1]
    relative = planet.scratch('relative.f32', np.float32, (6, n, n))
    for face in range(6):
        # Water only where it touches water cells: the shore runs between them and the land round.
        relative[face] = np.maximum(np.asarray(heights[face]) - np.asarray(levels[face]), np.where(np.asarray(touch[face]), -np.inf, 1.0).astype(np.float32))
    steps = signed_distance_steps(planet, relative)
    del relative
    os.remove(os.path.join(planet.folder, 'relative.f32'))
    cells = TILE_CELLS
    tiles = (n - 1) // cells
    assert cells * tiles == n - 1
    found = set()
    for face in range(6):
        lv = np.asarray(levels[face])
        found.update(np.unique(lv[lv != 0.0]).tolist())
    lakes = sorted(found)
    lake_index = {level: k for k, level in enumerate(lakes)}
    directory = np.empty((6, tiles, tiles), dtype='<i4')
    records = []
    crowded = 0
    for face in range(6):
        for ty in range(tiles):
            for tx in range(tiles):
                s = steps[face, ty * cells:(ty + 1) * cells + 1, tx * cells:(tx + 1) * cells + 1]
                window = (face, slice(ty * cells, (ty + 1) * cells + 1), slice(tx * cells, (tx + 1) * cells + 1))
                lv = np.asarray(levels[window])
                if s.min() == 127:
                    directory[face, ty, tx] = -1
                    continue
                first = float(lv.flat[0])
                if s.max() == -127 and np.all(lv == first):
                    directory[face, ty, tx] = -2 if first == 0.0 else -3 - lake_index[first]
                    continue
                every = np.unique(lv)
                if len(every) <= 4:
                    palette = every
                else:
                    # The waters most of the shore here belongs to, and the lowest level for the land
                    # beyond them.
                    near = np.abs(s.astype(np.int32)) < 127
                    values, counts = np.unique(lv[near] if near.any() else lv, return_counts=True)
                    ranked = values[np.argsort(-counts)]
                    low = every[0]
                    palette = np.unique(np.concatenate([ranked[ranked != low][:3], [low]]))
                    crowded += 1
                # Land never takes a level above itself: it would be lifted onto a plateau at the level
                # of a lake it does not touch (in the tile, but beyond a ridge or below its outlet).
                hv = np.asarray(heights[window])
                land = ~np.asarray(touch[window])
                above = land[..., None] & (palette[None, None, :] > np.maximum(hv, lv)[..., None])
                cost = np.abs(lv[..., None] - palette[None, None, :]) + np.where(above, 1e9, 0.0)
                index = np.argmin(cost, axis=-1).astype(np.uint8)
                padded = np.zeros(4, dtype='<f4')
                padded[:len(palette)] = palette
                padded[len(palette):] = palette[0]
                directory[face, ty, tx] = len(records)
                records.append(padded.tobytes() + s.astype(np.int8).tobytes() + index.tobytes())
        say('water tiles face', face, 'records so far', len(records))
    path = os.path.join(TERRAIN, 'coast.bin')
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sIIIfI', b'PSCO', 2, tiles, cells, UNIT, len(records)))
        f.write(directory.tobytes())
        f.write(struct.pack('<I', len(lakes)))
        f.write(np.asarray(lakes, dtype='<f4').tobytes())
        f.write(b''.join(records))
    say('coast.bin %.1f MB: %d tiles, %d lake levels, %d tiles with more than four waters' %
        (os.path.getsize(path) / 1e6, len(records), len(lakes), crowded))


# --- Textures ----------------------------------------------------------------------------

def write_colour(planet):
    c = planet.cells
    colour = np.memmap(os.path.join(planet.folder, 'colour.rgb8'), dtype=np.uint8, mode='r', shape=(6, c, c, 3))
    level = planet.water_level()
    os.makedirs(DERIVED, exist_ok=True)
    for face in range(6):
        water = np.where(np.isnan(level[face]), 0, 255).astype(np.uint8)
        rgba = np.concatenate([np.asarray(colour[face]), water[..., None]], axis=-1)[::-1]  # row 0 at v = +1
        Image.fromarray(np.ascontiguousarray(rgba), 'RGBA').save(os.path.join(DERIVED, f'color_f{face}.png'))
        say('colour face', face)


def write_surface(planet):
    c = planet.cells
    surface = np.memmap(os.path.join(planet.folder, 'surface.rgba8'), dtype=np.uint8, mode='r', shape=(6, c, c, 4))
    px = min(SURFACE_PX, c)
    k = c // px
    os.makedirs(DERIVED, exist_ok=True)
    with open(os.path.join(TERRAIN, 'surface.bin'), 'wb') as out:
        out.write(struct.pack('<4sII', b'PSSU', 1, px))
        for face in range(6):
            image = np.asarray(surface[face])
            if k > 1:
                image = np.round(image.reshape(px, k, px, k, 4).mean(axis=(1, 3), dtype=np.float32)).astype(np.uint8)
            out.write(np.ascontiguousarray(image).tobytes())
            Image.fromarray(np.ascontiguousarray(image[::-1]), 'RGBA').save(os.path.join(DERIVED, f'surface_f{face}.png'))
    say('surface faces', px)


def write_lights(planet):
    c = planet.cells
    lights = np.memmap(os.path.join(planet.folder, 'lights.u8'), dtype=np.uint8, mode='r', shape=(6, c, c))
    k = max(1, c // LIGHTS_MAX)  # cells to a pixel either way
    os.makedirs(DERIVED, exist_ok=True)
    for face in range(6):
        image = np.asarray(lights[face])
        if k > 1:
            image = np.round(image.reshape(c // k, k, c // k, k).mean(axis=(1, 3), dtype=np.float32)).astype(np.uint8)
        Image.fromarray(np.ascontiguousarray(image[::-1]), 'L').save(os.path.join(DERIVED, f'lights_f{face}.png'))
    say('lights faces', c // k)


def write_normals(planet):
    """Relief normals (deviation from the radial direction, Unreal's axes) of the solid or
    liquid surface, as Tools/Terrain/make_tiles.py writes them for the other bodies."""
    nodes, levels = planet.node_heights(), planet.node_levels()
    res = planet.cells // 2
    s = -1.0 + (2.0 * np.arange(res) + 1.0) / res
    step = 2.0 / res
    n = nodes.shape[-1]

    def point(g, face, uu, vv):
        x = np.clip((uu + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
        y = np.clip((vv + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
        i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
        fx, fy = x - i, y - j
        h = (g[j, i] * (1 - fx) + g[j, i + 1] * fx) * (1 - fy) + (g[j + 1, i] * (1 - fx) + g[j + 1, i + 1] * fx) * fy
        return face_directions(face, uu, vv) * (RADIUS + h)[..., None]

    os.makedirs(DERIVED, exist_ok=True)
    band = 512
    for face in range(6):
        g = np.maximum(np.asarray(nodes[face]), np.asarray(levels[face]))
        rgb = np.empty((res, res, 3), dtype=np.uint8)
        for top in range(0, res, band):
            u, v = np.meshgrid(s, s[::-1][top:top + band])
            du = point(g, face, u + step, v) - point(g, face, u - step, v)
            dv = point(g, face, u, v + step) - point(g, face, u, v - step)
            normal = np.cross(du, dv)
            normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
            radial = face_directions(face, u, v)
            normal *= np.sign(np.sum(normal * radial, axis=-1, keepdims=True))
            deviation = normal - radial
            deviation[..., 1] *= -1.0  # Unreal axes
            rgb[top:top + band] = np.clip(np.round(deviation * 255.0 + 128.0), 0, 255).astype(np.uint8)
        Image.fromarray(rgb, 'RGB').save(os.path.join(DERIVED, f'normal_f{face}.png'))
    say('relief normals', res)


# --- Climate -----------------------------------------------------------------------------

def write_climate(planet):
    import make_tiles
    c = planet.cells
    w, h = 360, 180
    land_sum = np.zeros(w * h)
    elev_sum = np.zeros(w * h)
    count = np.zeros(w * h)
    s = -1.0 + (2.0 * np.arange(c) + 1.0) / c
    for face in range(6):
        for top in range(0, c, 1024):
            u, v = np.meshgrid(s, s[top:top + 1024])
            lat, lon = lat_lon(face_directions(face, u, v))
            row = np.clip(np.floor(90.0 - np.degrees(lat)).astype(np.int64), 0, h - 1)
            col = np.clip(np.floor(np.degrees(lon) + 180.0).astype(np.int64), 0, w - 1)
            index = (row * w + col).ravel()
            height = np.asarray(planet.height[face, top:top + 1024]).ravel()
            land = ~planet.is_sea(face, slice(top, top + 1024)).ravel()  # lakes count as land for the weather
            land_sum += np.bincount(index, weights=land.astype(np.float64), minlength=w * h)
            elev_sum += np.bincount(index, weights=np.where(land, np.maximum(height, 0.0), 0.0), minlength=w * h)
            count += np.bincount(index, minlength=w * h)
    count = np.maximum(count, 1.0)
    land = (land_sum / count).reshape(h, w)
    elevation = (elev_sum / np.maximum(land_sum, 1e-3)).reshape(h, w) * (land > 0.0)
    make_tiles.write_climate(land, elevation)


STEPS = {'heights': write_heights, 'water': write_water, 'colour': write_colour, 'lights': write_lights,
         'normals': write_normals, 'climate': write_climate, 'surface': write_surface}

if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    planet = Planet(sys.argv[1])
    for key in sys.argv[2:] or list(STEPS):
        STEPS[key](planet)
    planet.close()
