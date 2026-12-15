"""Builds PlanetSim's planet data from the raw downloads in Data/Raw.

    python -I Tools/Terrain/make_tiles.py [moon] [stars] [mars] [planets] [normals]
    python -I Tools/Terrain/make_tiles.py realearth [earth] [coast] [earthcolor] [climate] [lights]

With no arguments it builds the Moon, the stars, Mars, the planets and their normals. The home
planet (Earth's place in the game) comes from Tools/PlanetGen/make_planet.py; the real Earth's
steps would overwrite it, so they run only after 'realearth'. Outputs:
  Data/Terrain/<Body>/heights.r16    6 cube faces x N x N little-endian int16
  Data/Terrain/<Body>/terrain.json   resolution, height scale and offset, probe heights
  Data/Raw/derived/<Body>/*.png      colour face textures, imported into
                                     Content/PlanetSim/Bodies by Tools/ue.ps1 content
  Data/Raw/derived/<Body>/normal_f*.png  relief normal maps from the heights (normals step,
                                     needs only Data/Terrain): for terrain seen from far away
  Data/Terrain/Earth/coast.bin   distance to the coast (coast step), from the colour map
  (earthcolor: only Earth's colour faces, without the heights)
  Data/Raw/derived/Earth/lights_f*.png  city lights (lights step, from NASA Black Marble)
  Data/Weather/earth_climate.bin     Earth's climate grid for WeatherCore (climate step, needs
                                     only Data/Terrain); format in WeatherCore/Climate.h
  Data/Stars/bsc5.csv                the Yale Bright Star Catalog, J2000 equatorial

Cube faces (body-fixed: +x towards longitude 0, +z north), in order
+X, -X, +Y, -Y, +Z, -Z, each with a normal n and axes a (u) and b (v):
    direction(u, v) = normalize(n + a tan(pi/4 u) + b tan(pi/4 v)),  u, v in [-1, 1].
Heights sit on grid nodes (u = -1 + 2i/(N-1)), so neighbouring faces share
their edge samples. Textures sit on texel centres, row 0 at v = +1.
This must match Source/TerrainCore/Public/Terrain/CubeSphere.h.
"""
import gzip
import json
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
RAW = os.path.join(ROOT, 'Data', 'Raw')
DERIVED = os.path.join(RAW, 'derived')

FACES = [
    ((1, 0, 0), (0, 1, 0), (0, 0, 1)),
    ((-1, 0, 0), (0, -1, 0), (0, 0, 1)),
    ((0, 1, 0), (-1, 0, 0), (0, 0, 1)),
    ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
    ((0, 0, 1), (0, 1, 0), (-1, 0, 0)),
    ((0, 0, -1), (0, 1, 0), (1, 0, 0)),
]

HEIGHT_RESOLUTION = 1537
TEXTURE_RESOLUTION = 2048
EARTH_RESOLUTION = 4096  # the Blue Marble source carries ~5400 px per face


def face_directions(face, u, v):
    """Unit directions for arrays of face coordinates u, v (same shape)."""
    n, a, b = (np.array(x, dtype=np.float64) for x in FACES[face])
    tu = np.tan(np.pi / 4 * u)[..., None]
    tv = np.tan(np.pi / 4 * v)[..., None]
    d = n + a * tu + b * tv
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def node_grid(n):
    s = np.linspace(-1.0, 1.0, n)
    u, v = np.meshgrid(s, s)  # rows: v from -1 (row 0) to +1
    return u, v


def texel_grid(n):
    s = -1.0 + (2.0 * np.arange(n) + 1.0) / n
    u, v = np.meshgrid(s, s[::-1])  # row 0 at v = +1
    return u, v


def lat_lon(d):
    return np.arcsin(np.clip(d[..., 2], -1.0, 1.0)), np.arctan2(d[..., 1], d[..., 0])


def sample_equirect(img, lat, lon, pixel_centred=True, top_down=True):
    """Bilinear sample of an equirectangular grid (H x W [x C]) at lat/lon (radians)."""
    h, w = img.shape[0], img.shape[1]
    if pixel_centred:
        x = (lon + np.pi) / (2 * np.pi) * w - 0.5
        y = (np.pi / 2 - lat) / np.pi * h - 0.5 if top_down else (lat + np.pi / 2) / np.pi * h - 0.5
    else:  # grid registered: first and last columns are both at +-180
        x = (lon + np.pi) / (2 * np.pi) * (w - 1)
        y = (np.pi / 2 - lat) / np.pi * (h - 1) if top_down else (lat + np.pi / 2) / np.pi * (h - 1)
    x0 = np.floor(x).astype(np.int64)
    y0 = np.floor(y).astype(np.int64)
    fx = (x - x0)
    fy = (y - y0)
    if img.ndim == 3:
        fx = fx[..., None]
        fy = fy[..., None]
    x1 = x0 + 1
    if pixel_centred:
        x0 %= w
        x1 %= w
    else:
        x0 = np.clip(x0, 0, w - 1)
        x1 = np.clip(x1, 0, w - 1)
    y0c = np.clip(y0, 0, h - 1)
    y1c = np.clip(y0 + 1, 0, h - 1)
    top = img[y0c, x0] * (1 - fx) + img[y0c, x1] * fx
    bottom = img[y1c, x0] * (1 - fx) + img[y1c, x1] * fx
    return top * (1 - fy) + bottom * fy


def write_heights(body, sampler, scale, offset, probes, source):
    out = os.path.join(ROOT, 'Data', 'Terrain', body)
    os.makedirs(out, exist_ok=True)
    n = HEIGHT_RESOLUTION
    u, v = node_grid(n)
    faces = []
    lo, hi = 1e9, -1e9
    for face in range(6):
        lat, lon = lat_lon(face_directions(face, u, v))
        h = sampler(lat, lon)
        lo, hi = min(lo, float(h.min())), max(hi, float(h.max()))
        q = np.clip(np.round((h - offset) / scale), -32768, 32767).astype('<i2')
        faces.append(q)
    with open(os.path.join(out, 'heights.r16'), 'wb') as f:
        for q in faces:
            f.write(q.tobytes())
    probe_out = []
    for name, lat_deg, lon_deg in probes:
        h = float(sampler(np.array([math.radians(lat_deg)]), np.array([math.radians(lon_deg)]))[0])
        probe_out.append({'name': name, 'latitude': lat_deg, 'longitude': lon_deg, 'height': round(h, 1)})
    meta = {
        'resolution': n,
        'heightScale': scale,
        'heightOffset': offset,
        'minHeight': round(lo, 1),
        'maxHeight': round(hi, 1),
        'source': source,
        'probes': probe_out,
    }
    with open(os.path.join(out, 'terrain.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, indent=2)
    print(body, 'heights', n, 'range', round(lo), round(hi), 'probes', probe_out)


def write_faces(body, name, sampler, mode, resolution=TEXTURE_RESOLUTION, supersample=2):
    """Writes six face PNGs; sampler(lat, lon) returns values in 0-255."""
    out = os.path.join(DERIVED, body)
    os.makedirs(out, exist_ok=True)
    u, v = texel_grid(resolution)
    step = 2.0 / resolution
    for face in range(6):
        acc = None
        for sy in range(supersample):
            for sx in range(supersample):
                du = ((sx + 0.5) / supersample - 0.5) * step
                dv = ((sy + 0.5) / supersample - 0.5) * step
                lat, lon = lat_lon(face_directions(face, u + du, v + dv))
                s = sampler(lat, lon)
                acc = s if acc is None else acc + s
        img = np.clip(np.round(acc / (supersample * supersample)), 0, 255).astype(np.uint8)
        Image.fromarray(img, mode).save(os.path.join(out, f'{name}_f{face}.png'), optimize=False)
    print(body, name, 'faces written')


def box_downscale(img, factor):
    h, w = img.shape[0] // factor * factor, img.shape[1] // factor * factor
    img = img[:h, :w].astype(np.float32)
    shape = (h // factor, factor, w // factor, factor) + img.shape[2:]
    return img.reshape(shape).mean(axis=(1, 3))


# --- Moon ----------------------------------------------------------------------------

def build_moon():
    # LOLA LDEM 16 px/deg, uint16 half-metres above 1,727,400 m; the reference sphere is 1,737,400 m.
    ldem = np.array(Image.open(os.path.join(RAW, 'moon_ldem', 'ldem_16_uint.tif'))).astype(np.float32) * 0.5 - 10000.0
    probes = [('Apollo 11', 0.67408, 23.47297), ('Tycho centre', -43.31, -11.36), ('Mons Huygens', 19.92, -2.86),
              ('Copernicus floor', 9.62, -20.08), ('South pole', -89.9, 0.0)]
    write_heights('Moon', lambda lat, lon: sample_equirect(ldem, lat, lon), 0.5, 0.0, probes,
                  'NASA SVS CGI Moon Kit (LRO LOLA), ldem_16_uint.tif')
    color = np.array(Image.open(os.path.join(RAW, 'moon_color', 'lroc_color_poles_8k.tif')).convert('RGB')).astype(np.float32)
    write_faces('Moon', 'color', lambda lat, lon: sample_equirect(color, lat, lon), 'RGB')


# --- Earth ---------------------------------------------------------------------------

def read_netcdf3_variable(path, wanted):
    """Minimal NetCDF-3 classic reader: returns (dims, array) of one non-record variable."""
    data = open(path, 'rb').read()
    pos = 0

    def u32():
        nonlocal pos
        value = struct.unpack('>I', data[pos:pos + 4])[0]
        pos += 4
        return value

    def u64():
        nonlocal pos
        value = struct.unpack('>Q', data[pos:pos + 8])[0]
        pos += 8
        return value

    def name():
        nonlocal pos
        length = u32()
        text = data[pos:pos + length].decode('utf-8')
        pos += (length + 3) // 4 * 4
        return text

    sizes = {1: 1, 2: 1, 3: 2, 4: 4, 5: 4, 6: 8}
    dtypes = {1: '>i1', 2: 'S1', 3: '>i2', 4: '>i4', 5: '>f4', 6: '>f8'}

    def skip_atts():
        nonlocal pos
        tag, count = u32(), u32()
        if tag == 0:
            return
        for _ in range(count):
            name()
            kind, n = u32(), u32()
            pos += (n * sizes[kind] + 3) // 4 * 4

    assert data[:3] == b'CDF'
    version = data[3]
    pos = 4
    u32()  # numrecs
    tag, count = u32(), u32()
    dims = []
    for _ in range(count if tag else 0):
        dims.append((name(), u32()))
    skip_atts()
    tag, count = u32(), u32()
    for _ in range(count if tag else 0):
        var = name()
        ndims = u32()
        ids = [u32() for _ in range(ndims)]
        skip_atts()
        kind = u32()
        u32()  # vsize
        begin = u64() if version == 2 else u32()
        if var == wanted:
            shape = [dims[i][1] for i in ids]
            n = int(np.prod(shape))
            arr = np.frombuffer(data, dtype=dtypes[kind], count=n, offset=begin).reshape(shape)
            return [dims[i][0] for i in ids], arr
    raise KeyError(wanted)


def read_etopo():
    """ETOPO1 heights (3 arc-minutes) and a sampler for them."""
    path = os.path.join(RAW, 'earth_etopo', 'etopo1_3min.nc')
    dims, z = read_netcdf3_variable(path, 'altitude')
    _, lat_axis = read_netcdf3_variable(path, 'latitude')
    z = z.astype(np.float32)
    ascending = lat_axis[0] < lat_axis[-1]
    print('ETOPO', dims, z.shape, 'lat', float(lat_axis[0]), '->', float(lat_axis[-1]))
    return z, lambda lat, lon: sample_equirect(z, lat, lon, pixel_centred=False, top_down=not ascending)


def water_mask(color, height):
    """Open water (255) at the colour map's own resolution, 1.85 km: the height data is three
    times coarser, and calls any land below sea level sea. Water swallows red light, so it is
    the pixels with much less red than blue or green, with the height deciding how much less:
    little in deep water, a lot on high ground (lakes). Sea ice counts as land."""
    from scipy.ndimage import distance_transform_edt, label
    rows, columns = color.shape[:2]
    mask = np.empty((rows, columns), dtype=np.uint8)
    lon = np.radians((np.arange(columns) + 0.5) / columns * 360.0 - 180.0)[None, :]
    deep = np.empty((rows // 2, columns // 2), dtype=bool)
    for top in range(0, rows, 600):
        rgb = color[top:top + 600].astype(np.float32)
        lat = np.radians(90.0 - (np.arange(top, top + len(rgb)) + 0.5) / rows * 180.0)[:, None]
        h = height(np.broadcast_to(lat, rgb.shape[:2]), np.broadcast_to(lon, rgb.shape[:2])).astype(np.float32)
        r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
        most = np.maximum(g, b)
        limit = np.interp(h, [-200, -30, 10, 60, 300], [0.93, 0.86, 0.72, 0.6, 0.5]).astype(np.float32)
        score = (limit - (r + 1.0) / (most + 1.0)) / 0.08 + 0.3 * np.clip((24.0 - most) / 16.0, 0.0, 1.0) * (h < 200)
        score = np.where((b < r * 1.02) & (h > -30), -1.0, score)  # plants and soil
        mask[top:top + 600] = np.clip((score * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
        muddy = (h < -2) & (score < 0) & (g < r * 1.05) & ~((r > 130) & (b > r * 0.9))  # brown (not green: polders), not ice
        deep[top // 2:(top + 600) // 2] = muddy[::2, ::2]
    # Muddy river mouths look like land. Real islands that big are in the height data.
    half_lat = np.radians(90.0 - (np.arange(rows // 2) + 0.5) / (rows // 2) * 180.0)[:, None]
    half_lon = np.radians((np.arange(columns // 2) + 0.5) / (columns // 2) * 360.0 - 180.0)[None, :]
    below = np.vstack([height(np.broadcast_to(half_lat[k:k + 300], (len(half_lat[k:k + 300]), columns // 2)),
                              np.broadcast_to(half_lon, (len(half_lat[k:k + 300]), columns // 2))) < 0 for k in range(0, rows // 2, 300)])
    seas, _ = label(below)
    sizes = np.bincount(seas.ravel())
    ocean = np.isin(seas, np.flatnonzero(sizes > 2.0e6)) & below & (seas > 0)  # joined to the world ocean
    parts, count = label(deep & ocean)
    areas = np.bincount(parts.ravel())
    big = np.isin(parts, np.flatnonzero(areas > 150)) & (parts > 0)
    fix = np.repeat(np.repeat(big & (distance_transform_edt(below) > 1.5), 2, axis=0), 2, axis=1)
    mask[fix] = 255
    print('water covers %.1f%% of the sphere; muddy sea fixed: %d px' %
          (100.0 * np.average(mask.mean(axis=1) / 255.0, weights=np.cos(np.radians(90.0 - (np.arange(rows) + 0.5) / rows * 180.0))), fix.sum()))
    return mask


def earth_color_and_water(height):
    color = np.array(Image.open(os.path.join(RAW, 'earth_color', 'world.200412.3x21600x10800.jpg')).convert('RGB'))
    return color, water_mask(color, height)


def smooth_sea(color, water):
    """Blurs the sea (and only the sea) by about 6 km: the JPEG's 8-pixel blocks and the seams
    between satellite passes are plain to see in dark water. Land pixels don't bleed in."""
    from scipy.ndimage import gaussian_filter
    sea = (water > 200).astype(np.float32)
    weight = gaussian_filter(sea, 3.5, mode=('nearest', 'wrap')) + 1e-4
    for channel in range(3):
        blurred = gaussian_filter(color[..., channel] * sea, 3.5, mode=('nearest', 'wrap')) / weight
        color[..., channel] = np.where(water > 200, np.round(blurred), color[..., channel]).astype(np.uint8)


def build_earth_color():
    """Colour (Blue Marble NG, December) with the water mask in alpha."""
    _, height = read_etopo()
    color, water = earth_color_and_water(height)
    smooth_sea(color, water)

    def rgba(lat, lon):
        return np.concatenate([sample_equirect(color, lat, lon), sample_equirect(water, lat, lon)[..., None]], axis=-1)

    write_faces('Earth', 'color', rgba, 'RGBA', resolution=EARTH_RESOLUTION)


def build_earth():
    probes = [('Cape Canaveral', 28.5729, -80.649), ('Mount Everest', 27.9881, 86.925), ('Challenger Deep', 11.35, 142.2),
              ('Dead Sea', 31.5, 35.5), ('Kilimanjaro', -3.0674, 37.3556)]
    _, height = read_etopo()
    write_heights('Earth', height, 1.0, 0.0, probes, 'NOAA ETOPO1 ice surface, 3 arc-minute subset (ERDDAP etopo180)')
    build_earth_color()


COAST_TILES = 128       # per face side
COAST_CELLS = 32        # per tile side; nodes are shared with the next tile
COAST_UNIT = 100.0      # metres per step of the stored int8


def build_coast():
    """Distance to the nearest coast (m, positive on land) as sparse tiles: Data/Terrain/Earth/coast.bin,
    read by terrain::CoastMap. Gives the terrain the colour map's coastline, three times finer than the
    height data. Lakes above 30 m are left out: the game's only water surface is sea level."""
    from scipy.ndimage import distance_transform_edt, gaussian_filter
    _, height = read_etopo()
    _, water = earth_color_and_water(height)
    nodes = COAST_TILES * COAST_CELLS  # cells per face side
    fine = nodes * 2
    margin = 24
    s = -1.0 + 2.0 * np.arange(-margin, fine + margin + 1) / fine
    directory = np.empty((6, COAST_TILES, COAST_TILES), dtype='<i4')
    tiles = []
    for face in range(6):
        sea = np.empty((len(s), len(s)), dtype=bool)
        for top in range(0, len(s), 512):
            u, v = np.meshgrid(s, s[top:top + 512])  # rows: v from -1, as the height grid
            lat, lon = lat_lon(face_directions(face, u, v))
            sea[top:top + 512] = (sample_equirect(water, lat, lon) > 127.5) & (height(lat, lon) < 30.0)
        distance = distance_transform_edt(~sea).astype(np.float32) - distance_transform_edt(sea).astype(np.float32)
        distance -= 0.5 * np.sign(distance)
        distance = gaussian_filter(distance, 1.2)
        # Metres per cell: the square root of the cell's area, near enough over 13 km.
        tu, tv = np.meshgrid(np.tan(np.pi / 4 * s), np.tan(np.pi / 4 * s))
        area = (1 + tu * tu) * (1 + tv * tv) / (1 + tu * tu + tv * tv) ** 1.5
        metres = distance * BODY_RADIUS['Earth'] * (np.pi / 4) * (2.0 / fine) * np.sqrt(area)
        steps = np.clip(np.round(metres / COAST_UNIT), -127, 127).astype(np.int8)
        steps = steps[margin:len(s) - margin:2, margin:len(s) - margin:2]
        for y in range(COAST_TILES):
            for x in range(COAST_TILES):
                tile = steps[y * COAST_CELLS:(y + 1) * COAST_CELLS + 1, x * COAST_CELLS:(x + 1) * COAST_CELLS + 1]
                if tile.min() == 127:
                    directory[face, y, x] = -1
                elif tile.max() == -127:
                    directory[face, y, x] = -2
                else:
                    directory[face, y, x] = len(tiles)
                    tiles.append(tile.tobytes())
        print('coast face', face, 'sea %.1f%%' % (100.0 * sea.mean()), 'tiles so far', len(tiles))
    path = os.path.join(ROOT, 'Data', 'Terrain', 'Earth', 'coast.bin')
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sIIIfI', b'PSCO', 1, COAST_TILES, COAST_CELLS, COAST_UNIT, len(tiles)))
        f.write(directory.tobytes())
        f.write(b''.join(tiles))
    print('coast.bin %.1f MB' % (os.path.getsize(path) / 1e6))


def build_lights():
    # City lights (NASA Black Marble 2016, grayscale, 13500 x 6750, about 3 km per pixel).
    image = Image.open(os.path.join(RAW, 'earth_lights', 'BlackMarble_2016_3km_gray_geo.tif'))
    lights = np.asarray(image.convert('L'))
    write_faces('Earth', 'lights', lambda lat, lon: sample_equirect(lights, lat, lon), 'L', resolution=EARTH_RESOLUTION)


# --- Mars ----------------------------------------------------------------------------

def build_mars():
    # MOLA MEGDR 16 px/deg: big-endian int16 metres, columns from 0 E; roll so the left edge is 180 W.
    mola = np.fromfile(os.path.join(RAW, 'mars_mola', 'megt90n000eb.img'), dtype='>i2').reshape(2880, 5760)
    mola = np.roll(mola, -2880, axis=1).astype(np.float32)
    probes = [('Olympus Mons', 18.65, -133.8), ('Hellas floor', -42.4, 70.5), ('Gale crater', -5.4, 137.8),
              ('Jezero crater', 18.38, 77.58), ('Utopia Planitia', 47.7, 134.0)]
    write_heights('Mars', lambda lat, lon: sample_equirect(mola, lat, lon), 1.0, 0.0, probes,
                  'MGS MOLA MEGDR 16 px/deg (megt90n000eb), PDS Geosciences')
    # Viking global colour mosaic, 925 m/px, left edge 180 W: reduce to about 7700 x 3800.
    image = Image.open(os.path.join(RAW, 'mars_viking', 'Mars_Viking_ClrMosaic_global_925m.tif'))
    color = np.asarray(image.reduce(3).convert('RGB'), dtype=np.float32)
    write_faces('Mars', 'color', lambda lat, lon: sample_equirect(color, lat, lon), 'RGB')


# --- Relief normal maps ---------------------------------------------------------------
#
# From far away the terrain mesh is too coarse to show craters and ridges; these maps
# carry the relief of the full height data instead. Each texel stores the surface
# normal's deviation from the radial direction, n - r, in Unreal axes (x, -y, z),
# as rgb = ((n - r) * 255 + 128) / 255, so flat ground is exactly 128: slopes up to
# about 30 degrees, twice the precision of a plain object-space normal.

BODY_RADIUS = {'Moon': 1737400.0, 'Earth': 6371000.0, 'Mars': 3389500.0}  # the bodies' own: the data are real
NORMAL_RESOLUTION = {'Moon': 2048, 'Earth': 1024, 'Mars': 2048}


def read_heights(body):
    folder = os.path.join(ROOT, 'Data', 'Terrain', body)
    with open(os.path.join(folder, 'terrain.json'), encoding='utf-8') as f:
        meta = json.load(f)
    n = meta['resolution']
    raw = np.fromfile(os.path.join(folder, 'heights.r16'), dtype='<i2').astype(np.float64)
    heights = raw.reshape(6, n, n) * meta['heightScale'] + meta['heightOffset']
    return heights, n


def sample_face(grid, u, v):
    """Bilinear height at face coordinates (grid rows: v from -1 to +1, nodes)."""
    n = grid.shape[0]
    x = np.clip((u + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
    y = np.clip((v + 1.0) * 0.5 * (n - 1), 0.0, n - 1.000001)
    i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = x - i, y - j
    top = grid[j, i] * (1 - fx) + grid[j, i + 1] * fx
    bottom = grid[j + 1, i] * (1 - fx) + grid[j + 1, i + 1] * fx
    return top * (1 - fy) + bottom * fy


def build_normals():
    for body, radius in BODY_RADIUS.items():
        if body == 'Earth' and not REAL_EARTH:
            continue  # the home planet's are from Tools/PlanetGen/make_planet.py
        if not os.path.exists(os.path.join(ROOT, 'Data', 'Terrain', body, 'heights.r16')):
            print('no heights for', body)
            continue
        heights, _ = read_heights(body)
        ocean = body == 'Earth'
        resolution = NORMAL_RESOLUTION[body]
        u, v = texel_grid(resolution)
        step = 2.0 / resolution
        out = os.path.join(DERIVED, body)
        os.makedirs(out, exist_ok=True)

        def point(face, uu, vv):
            h = sample_face(heights[face], uu, vv)
            if ocean:
                h = np.maximum(h, 0.0)  # the sea is flat
            return face_directions(face, uu, vv) * (radius + h)[..., None]

        for face in range(6):
            du = point(face, u + step, v) - point(face, u - step, v)
            dv = point(face, u, v + step) - point(face, u, v - step)
            normal = np.cross(du, dv)
            normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
            radial = face_directions(face, u, v)
            normal *= np.sign(np.sum(normal * radial, axis=-1, keepdims=True))
            deviation = normal - radial
            deviation[..., 1] *= -1.0  # Unreal axes
            rgb = np.clip(np.round(deviation * 255.0 + 128.0), 0, 255).astype(np.uint8)
            Image.fromarray(rgb, 'RGB').save(os.path.join(out, f'normal_f{face}.png'))
        print(body, 'relief normals', resolution)


# --- Climate grid ---------------------------------------------------------------------
#
# What the weather model needs to know about the ground, on a 1 degree grid (row 0
# at latitude +89.5, column 0 at longitude -179.5):
#   land       fraction of the cell above sea level
#   elevation  mean height of the land, m
#   coast      distance to the coast, km: positive over the sea, negative over land
#   landbelt   land fraction smoothed over about 6 degrees (continents heat up in
#              summer and pull the rain belt with them)
#   upwelling  0..1: cool water off subtropical west coasts, where marine
#              stratocumulus decks form

CLIMATE_MAGIC = b'PSWC'
CLIMATE_VERSION = 1


def build_climate():
    heights, n = read_heights('Earth')
    w, h = 360, 180
    land_sum = np.zeros(w * h)
    elev_sum = np.zeros(w * h)
    count = np.zeros(w * h)
    u, v = node_grid(n)
    for face in range(6):
        lat, lon = lat_lon(face_directions(face, u, v))
        row = np.clip(np.floor((90.0 - np.degrees(lat))).astype(np.int64), 0, h - 1)
        col = np.clip(np.floor(np.degrees(lon) + 180.0).astype(np.int64), 0, w - 1)
        index = (row * w + col).ravel()
        height = heights[face].ravel()
        land_sum += np.bincount(index, weights=(height > 0.0).astype(np.float64), minlength=w * h)
        elev_sum += np.bincount(index, weights=np.maximum(height, 0.0), minlength=w * h)
        count += np.bincount(index, minlength=w * h)
    count = np.maximum(count, 1.0)
    land = (land_sum / count).reshape(h, w)
    # Mean height of the land samples (sea samples add nothing to the sum).
    elevation = (elev_sum / np.maximum(land_sum, 1e-3)).reshape(h, w) * (land > 0.0)
    write_climate(land, elevation)


def write_climate(land, elevation):
    """The climate file from land fraction and mean land height on the 1 degree grid (row 0 at
    latitude +89.5). Distances are measured on an Earth-size globe, as WeatherCore expects."""
    import scipy.ndimage as ndimage
    import scipy.spatial as spatial

    h, w = land.shape

    # Distance to the coast: nearest cell of the other kind, along great circles.
    lats = np.radians(89.5 - np.arange(h))
    lons = np.radians(-179.5 + np.arange(w))
    lon_grid, lat_grid = np.meshgrid(lons, lats)
    xyz = np.stack([np.cos(lat_grid) * np.cos(lon_grid), np.cos(lat_grid) * np.sin(lon_grid), np.sin(lat_grid)], axis=-1).reshape(-1, 3)
    is_land = land.ravel() >= 0.5
    coast = np.zeros(w * h)
    for kind in (True, False):
        others = xyz[is_land != kind]
        mine = np.where(is_land == kind)[0]
        if len(others) == 0 or len(mine) == 0:
            continue
        chord, _ = spatial.cKDTree(others).query(xyz[mine])
        km = 2.0 * np.arcsin(np.clip(chord / 2.0, 0.0, 1.0)) * 6371.0
        coast[mine] = -km if kind else km
    coast = coast.reshape(h, w)

    landbelt = ndimage.gaussian_filter(land, sigma=6.0, mode=('nearest', 'wrap'))

    # Cool eastern oceans: sea within a few thousand km west of land in the subtropics.
    upwelling = np.zeros((h, w))
    km_per_degree = 111.2 * np.cos(lats)
    for r in range(h):
        lat_deg = 89.5 - r
        band = np.exp(-((abs(lat_deg) - 22.0) / 10.0) ** 2)
        if band < 0.05:
            continue
        row_land = land[r] >= 0.5
        for c in range(w):
            if row_land[c]:
                continue
            # Open ocean to the west (not an enclosed sea)...
            if any(row_land[(c - k) % w] for k in range(1, 16)):
                continue
            for step in range(1, 40):
                if row_land[(c + step) % w]:
                    # ...and a continent to the east, not an island.
                    if sum(row_land[(c + step + k) % w] for k in range(8)) >= 6:
                        upwelling[r, c] = band * np.exp(-step * km_per_degree[r] / 1600.0)
                    break

    out = os.path.join(ROOT, 'Data', 'Weather')
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'earth_climate.bin'), 'wb') as f:
        f.write(CLIMATE_MAGIC)
        f.write(struct.pack('<iii', CLIMATE_VERSION, w, h))
        for field in (land, elevation, coast, landbelt, upwelling):
            f.write(np.asarray(field, dtype='<f4').tobytes())
    print('climate', w, h, 'land fraction', round(float(land.mean()), 3), 'max elevation', round(float(elevation.max())),
          'upwelling cells', int((upwelling > 0.3).sum()))


# --- Other planets (colour only) ----------------------------------------------------

def build_planets():
    for body in ('Venus', 'Jupiter', 'Saturn', 'Neptune'):
        path = os.path.join(RAW, 'planet_' + body.lower(), body + '.jpg')
        if not os.path.exists(path):
            print('no', path)
            continue
        color = np.asarray(Image.open(path).convert('RGB'), dtype=np.float32)
        write_faces(body, 'color', lambda lat, lon, c=color: sample_equirect(c, lat, lon), 'RGB', resolution=1024)


# --- Stars ---------------------------------------------------------------------------

def build_stars():
    out = os.path.join(ROOT, 'Data', 'Stars')
    os.makedirs(out, exist_ok=True)
    rows = []
    with gzip.open(os.path.join(RAW, 'stars_bsc5', 'bsc5.dat.gz'), 'rt', encoding='latin-1') as f:
        for line in f:
            line = line.rstrip('\n').ljust(197)
            ra, dec, vmag, bv = line[75:83], line[83:90], line[102:107], line[109:114]
            if not ra.strip() or not vmag.strip():
                continue  # a few entries (novae, non-stellar) have no position or magnitude
            ra_deg = 15.0 * (int(ra[0:2]) + int(ra[2:4]) / 60.0 + float(ra[4:8]) / 3600.0)
            sign = -1.0 if dec[0] == '-' else 1.0
            dec_deg = sign * (int(dec[1:3]) + int(dec[3:5]) / 60.0 + int(dec[5:7]) / 3600.0)
            colour = float(bv) if bv.strip() else 0.6
            rows.append((int(line[0:4]), ra_deg, dec_deg, float(vmag), colour))
    with open(os.path.join(out, 'bsc5.csv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Yale Bright Star Catalog, 5th revised edition (Hoffleit & Warren 1991), via tdc-www.harvard.edu\n')
        f.write('# hr,ra_deg_j2000,dec_deg_j2000,vmag,b_minus_v\n')
        for hr, ra_deg, dec_deg, vmag, colour in rows:
            f.write(f'{hr},{ra_deg:.5f},{dec_deg:.5f},{vmag:.2f},{colour:.2f}\n')
    print('stars', len(rows), 'brightest', min(r[3] for r in rows))


REAL_EARTH = False

if __name__ == '__main__':
    steps = {'moon': build_moon, 'stars': build_stars, 'mars': build_mars, 'planets': build_planets, 'normals': build_normals}
    earth_steps = {'earth': build_earth, 'coast': build_coast, 'earthcolor': build_earth_color, 'climate': build_climate, 'lights': build_lights}
    keys = sys.argv[1:]
    if keys[:1] == ['realearth']:
        REAL_EARTH = True
        steps.update(earth_steps)
        keys = keys[1:]
    for key in keys or list(steps):
        if key not in steps:
            sys.exit(key + (": the real Earth's step; it would overwrite the home planet, so it needs 'realearth' first"
                            if key in earth_steps else ': no such step'))
        steps[key]()
