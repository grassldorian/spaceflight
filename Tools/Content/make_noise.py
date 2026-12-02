# Bakes the 3D noise the volumetric clouds are carved from, as tiled 2D images that
# Tools/Content/make_assets.py turns into volume textures:
#
#   Data/Raw/derived/Noise/cloud_shape.png   128^3 in 16 x 8 tiles (2048 x 1024) RGBA:
#       R Perlin-Worley (billowy base shapes), G B A Worley fBm at 4, 8 and 16 cells
#       (every channel normalised to mean 0.5, spread ~0.2, so shapes carve cleanly)
#   Data/Raw/derived/Noise/cloud_detail.png  32^3 in 8 x 4 tiles (256 x 128) RGB:
#       Worley fBm at 2, 4 and 8 cells (erodes the edges into wisps)
#
# Everything tiles in all three axes. Written from scratch after the Perlin-Worley
# idea in Schneider's "The real-time volumetric cloudscapes of Horizon Zero Dawn"
# (SIGGRAPH 2015).
#
#   python -I Tools/Content/make_noise.py

import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Noise')


def worley(n, cells, seed):
    """Tileable 3D Worley noise (1 - F1 distance), n^3 voxels, cells^3 feature points."""
    rng = np.random.default_rng(seed)
    points = rng.random((cells, cells, cells, 3))  # feature point inside each cell, 0..1
    coords = (np.arange(n) + 0.5) / n * cells
    x, y, z = np.meshgrid(coords, coords, coords, indexing='ij')
    cx, cy, cz = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32), np.floor(z).astype(np.int32)
    best = np.full(x.shape, 1e9, dtype=np.float32)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                ix, iy, iz = cx + dx, cy + dy, cz + dz
                p = points[ix % cells, iy % cells, iz % cells]
                d = (ix + p[..., 0] - x) ** 2 + (iy + p[..., 1] - y) ** 2 + (iz + p[..., 2] - z) ** 2
                np.minimum(best, d, out=best)
    return 1.0 - np.clip(np.sqrt(best), 0.0, 1.0)


def worley_fbm(n, cells, seed):
    return 0.625 * worley(n, cells, seed) + 0.25 * worley(n, cells * 2, seed + 1) + 0.125 * worley(n, cells * 4, seed + 2)


def perlin(n, period, seed):
    """Tileable 3D gradient noise in about -1..1, period lattice cells across the volume."""
    rng = np.random.default_rng(seed)
    g = rng.normal(size=(period, period, period, 3))
    g /= np.linalg.norm(g, axis=-1, keepdims=True)
    coords = (np.arange(n) + 0.5) / n * period
    x, y, z = np.meshgrid(coords, coords, coords, indexing='ij')
    ix, iy, iz = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32), np.floor(z).astype(np.int32)
    fx, fy, fz = x - ix, y - iy, z - iz

    def fade(t):
        return t * t * t * (t * (t * 6 - 15) + 10)

    total = np.zeros(x.shape)
    for ox in (0, 1):
        for oy in (0, 1):
            for oz in (0, 1):
                grad = g[(ix + ox) % period, (iy + oy) % period, (iz + oz) % period]
                dot = grad[..., 0] * (fx - ox) + grad[..., 1] * (fy - oy) + grad[..., 2] * (fz - oz)
                wx = fade(fx) if ox else 1 - fade(fx)
                wy = fade(fy) if oy else 1 - fade(fy)
                wz = fade(fz) if oz else 1 - fade(fz)
                total += wx * wy * wz * dot
    return total * 1.6


def perlin_fbm(n, period, octaves, seed):
    total, amplitude, norm = 0.0, 1.0, 0.0
    for o in range(octaves):
        total = total + amplitude * perlin(n, period * (2 ** o), seed + o)
        norm += amplitude
        amplitude *= 0.5
    return total / norm


def tile(volume, tiles_x, tiles_y):
    """n^3 (x, y, z) -> a 2D image of z slices, row-major tiles."""
    n = volume.shape[0]
    channels = volume.shape[3]
    image = np.zeros((tiles_y * n, tiles_x * n, channels), dtype=np.uint8)
    for z in range(n):
        tx, ty = z % tiles_x, z // tiles_x
        # Image rows are y, columns x.
        image[ty * n:(ty + 1) * n, tx * n:(tx + 1) * n] = np.transpose(volume[:, :, z], (1, 0, 2))
    return image


def normalize(v, spread):
    """Mean 0.5 and the given standard deviation, clipped to 0..1. The raw noise bunches
    up (Perlin-Worley sat at 0.69 +- 0.10): carving cloud edges out of a field that
    barely varies picks up every small wiggle of the finer octaves, and the clouds turn
    to grain."""
    return np.clip(0.5 + (v - v.mean()) / max(float(v.std()), 1e-6) * spread, 0.0, 1.0)


def to_byte(v):
    return np.clip(np.round(v * 255.0), 0, 255).astype(np.uint8)


def main():
    os.makedirs(OUT, exist_ok=True)
    n = 128
    p = perlin_fbm(n, 4, 4, 1) * 0.5 + 0.5
    w = worley_fbm(n, 4, 10)
    perlin_worley = normalize((p + 1.0 - w) / (2.0 - w), 0.2)  # billows
    shape = np.stack([perlin_worley, normalize(worley_fbm(n, 4, 20), 0.18), normalize(worley_fbm(n, 8, 30), 0.18),
                      normalize(worley_fbm(n, 16, 40), 0.18)], axis=-1)
    Image.fromarray(tile(to_byte(shape), 16, 8), 'RGBA').save(os.path.join(OUT, 'cloud_shape.png'))
    print('shape', shape.shape, [round(float(shape[..., c].mean()), 3) for c in range(4)])

    n = 32
    detail = np.stack([normalize(worley_fbm(n, 2, 50), 0.18), normalize(worley_fbm(n, 4, 60), 0.18),
                       normalize(worley_fbm(n, 8, 70), 0.18)], axis=-1)
    Image.fromarray(tile(to_byte(detail), 8, 4), 'RGB').save(os.path.join(OUT, 'cloud_detail.png'))
    print('detail', detail.shape, [round(float(detail[..., c].mean()), 3) for c in range(3)])
    return 0


if __name__ == '__main__':
    sys.exit(main())
