"""Builds PlanetSim's planet data from the raw downloads in Data/Raw.

    python -I Tools/Terrain/make_tiles.py [moon] [earth] [clouds] [stars] [mars] [planets]

With no arguments it builds everything. Outputs:
  Data/Terrain/<Body>/heights.r16    6 cube faces x N x N little-endian int16
  Data/Terrain/<Body>/terrain.json   resolution, height scale and offset, probe heights
  Data/Raw/derived/<Body>/*.png      colour and cloud face textures, imported into
                                     Content/PlanetSim/Bodies by Tools/ue.ps1 content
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


def build_earth():
    dims, z = read_netcdf3_variable(os.path.join(RAW, 'earth_etopo', 'etopo1_3min.nc'), 'altitude')
    _, lat_axis = read_netcdf3_variable(os.path.join(RAW, 'earth_etopo', 'etopo1_3min.nc'), 'latitude')
    z = z.astype(np.float32)
    ascending = lat_axis[0] < lat_axis[-1]
    print('ETOPO', dims, z.shape, 'lat', float(lat_axis[0]), '->', float(lat_axis[-1]))
    probes = [('Cape Canaveral', 28.5729, -80.649), ('Mount Everest', 27.9881, 86.925), ('Challenger Deep', 11.35, 142.2),
              ('Dead Sea', 31.5, 35.5), ('Kilimanjaro', -3.0674, 37.3556)]
    height = lambda lat, lon: sample_equirect(z, lat, lon, pixel_centred=False, top_down=not ascending)
    write_heights('Earth', height, 1.0, 0.0, probes, 'NOAA ETOPO1 ice surface, 3 arc-minute subset (ERDDAP etopo180)')

    # Colour (Blue Marble NG, December) with a water mask in alpha.
    color = np.array(Image.open(os.path.join(RAW, 'earth_color', 'world.200412.3x21600x10800.jpg')).convert('RGB'))
    color = box_downscale(color, 2)  # 10800 x 5400, about 3.7 km per pixel

    def rgba(lat, lon):
        rgb = sample_equirect(color, lat, lon)
        water = (height(lat, lon) <= 0.0).astype(np.float32) * 255.0
        return np.concatenate([rgb, water[..., None]], axis=-1)

    write_faces('Earth', 'color', rgba, 'RGBA')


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


# --- Other planets (colour only) ----------------------------------------------------

def build_planets():
    for body in ('Venus', 'Jupiter', 'Saturn', 'Neptune'):
        path = os.path.join(RAW, 'planet_' + body.lower(), body + '.jpg')
        if not os.path.exists(path):
            print('no', path)
            continue
        color = np.asarray(Image.open(path).convert('RGB'), dtype=np.float32)
        write_faces(body, 'color', lambda lat, lon, c=color: sample_equirect(c, lat, lon), 'RGB', resolution=1024)


# --- Clouds (procedural) -------------------------------------------------------------

def _perlin3(p, seed):
    """Vectorised 3D gradient noise in about [-1, 1]; p has shape (..., 3)."""
    rng = np.random.default_rng(seed)
    perm = np.concatenate([rng.permutation(256)] * 2)
    grads = rng.normal(size=(256, 3))
    grads /= np.linalg.norm(grads, axis=1, keepdims=True)
    pi = np.floor(p).astype(np.int64)
    pf = p - pi
    pi &= 255
    w = pf * pf * pf * (pf * (pf * 6 - 15) + 10)
    result = 0.0
    for dz in (0, 1):
        for dy in (0, 1):
            for dx in (0, 1):
                h = perm[perm[perm[pi[..., 0] + dx] + pi[..., 1] + dy] + pi[..., 2] + dz]
                g = grads[h]
                d = pf - np.array([dx, dy, dz])
                dot = (g * d).sum(axis=-1)
                wx = w[..., 0] if dx else 1 - w[..., 0]
                wy = w[..., 1] if dy else 1 - w[..., 1]
                wz = w[..., 2] if dz else 1 - w[..., 2]
                result = result + dot * wx * wy * wz
    return result * 1.6


def _fbm(p, octaves, seed, lacunarity=2.03, gain=0.5):
    total, amp, norm = 0.0, 1.0, 0.0
    for i in range(octaves):
        total = total + _perlin3(p * lacunarity ** i, seed + i) * amp
        norm += amp
        amp *= gain
    return total / norm


def build_clouds():
    """Cloud cover for Earth: domain-warped noise shaped by the climate belts."""
    resolution = 2048

    def coverage(d, lat):
        # Domain-warped noise gives swirls; a finer layer breaks up the edges.
        warp = np.stack([_fbm(d * 1.6 + o, 4, 11 + i * 7) for i, o in enumerate((0.0, 5.2, 9.7))], axis=-1)
        q = d * 2.5 + warp * 1.2
        n = 0.8 * (_fbm(q, 8, 101) * 0.5 + 0.5) + 0.2 * (_fbm(q * 6.0 + 7.1, 4, 303) * 0.5 + 0.5)
        lat_deg = np.degrees(lat)
        a = np.abs(lat_deg)
        # Typical cloud fraction by latitude: wet tropics, dry subtropics, stormy
        # mid-latitudes, drier polar caps. About a third of the tropics is cloud.
        belt = (0.42 + 0.22 * np.exp(-((lat_deg - 6.0) / 8.0) ** 2) - 0.18 * np.exp(-((a - 24.0) / 9.0) ** 2)
                + 0.15 * np.exp(-((a - 58.0) / 12.0) ** 2) - 0.15 * np.clip((a - 70.0) / 18.0, 0.0, 1.0))
        c = np.clip((n - (1.0 - belt) + 0.11) / 0.12, 0.0, 1.0)
        return c * c * (3 - 2 * c)

    out = os.path.join(DERIVED, 'Earth')
    os.makedirs(out, exist_ok=True)
    u, v = texel_grid(resolution)
    for face in range(6):
        d = face_directions(face, u, v)
        lat, _ = lat_lon(d)
        c = coverage(d, lat)
        Image.fromarray(np.round(c * 255).astype(np.uint8), 'L').save(os.path.join(out, f'clouds_f{face}.png'))
        print('clouds face', face, 'mean cover', round(float(c.mean()), 3))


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


if __name__ == '__main__':
    steps = {'moon': build_moon, 'earth': build_earth, 'clouds': build_clouds, 'stars': build_stars, 'mars': build_mars,
             'planets': build_planets}
    for key in (sys.argv[1:] or list(steps)):
        steps[key]()
