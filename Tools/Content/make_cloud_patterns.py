# Bakes the patterns the cloud layer (Shaders/Public/CloudLayer.ush) draws single clouds and
# their organisation from, as tiled 2D images that make_assets.py turns into a volume texture:
#
#   Data/Raw/derived/Noise/cloud_patterns.png   128^3 in 16 x 8 tiles (2048 x 1024) RGBA:
#       R popcorn: cumulus of many sizes (soft domes summed, two octaves), clustered, with a
#         faint smooth floor between them, so a rising cover fills the gaps along it
#       G closed cells: a honeycomb of bright cells with dark lanes (stratocumulus decks)
#       B open cells: rings of cloud round clear centres, the rings made of puffs
#       A billows: smooth fractal noise (decks, veils, the breakup of edges)
#
# Every channel is equalised to an even spread over 0..1, so the share of the volume above
# 1 - c is c: a cover from the weather maps is a threshold, with no table.
# Everything tiles in all three axes. Our own code (numpy); nothing downloaded.
#
#   python Tools/Content/make_cloud_patterns.py

import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_noise import OUT, perlin_fbm, tile, to_byte  # noqa: E402


def cells(n, count, seed, warp=None):
    """Tileable Worley cells: distances (in cells) to the nearest and second feature point, and
    the nearest point's two random numbers. warp: (3, n, n, n) offsets in cells, for wobbly walls."""
    rng = np.random.default_rng(seed)
    points = rng.random((count, count, count, 3))
    extra = rng.random((count, count, count, 2))
    coords = (np.arange(n) + 0.5) / n * count
    x, y, z = np.meshgrid(coords, coords, coords, indexing='ij')
    if warp is not None:
        x, y, z = x + warp[0], y + warp[1], z + warp[2]
    ix, iy, iz = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32), np.floor(z).astype(np.int32)
    f1 = np.full(x.shape, 9.0)
    f2 = np.full(x.shape, 9.0)
    a1 = np.zeros(x.shape + (2,))
    for ox in (-1, 0, 1):
        for oy in (-1, 0, 1):
            for oz in (-1, 0, 1):
                cx, cy, cz = (ix + ox) % count, (iy + oy) % count, (iz + oz) % count
                p = points[cx, cy, cz]
                dx = ix + ox + p[..., 0] - x
                dy = iy + oy + p[..., 1] - y
                dz = iz + oz + p[..., 2] - z
                d = np.sqrt(dx * dx + dy * dy + dz * dz)
                nearer = d < f1
                f2 = np.where(nearer, f1, np.minimum(f2, d))
                a1 = np.where(nearer[..., None], extra[cx, cy, cz], a1)
                f1 = np.where(nearer, d, f1)
    return f1, f2, a1


def puffs(n, count, seed):
    """Soft domes, one per cell, of random size and height, summed where they touch."""
    rng = np.random.default_rng(seed)
    points = rng.random((count, count, count, 3))
    radius = 0.45 + 0.6 * rng.random((count, count, count)) ** 1.5
    height = 0.55 + 0.45 * rng.random((count, count, count))
    coords = (np.arange(n) + 0.5) / n * count
    x, y, z = np.meshgrid(coords, coords, coords, indexing='ij')
    ix, iy, iz = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32), np.floor(z).astype(np.int32)
    total = np.zeros(x.shape)
    for ox in (-1, 0, 1):
        for oy in (-1, 0, 1):
            for oz in (-1, 0, 1):
                cx, cy, cz = (ix + ox) % count, (iy + oy) % count, (iz + oz) % count
                p = points[cx, cy, cz]
                d2 = (ix + ox + p[..., 0] - x) ** 2 + (iy + oy + p[..., 1] - y) ** 2 + (iz + oz + p[..., 2] - z) ** 2
                k = np.clip(1.0 - d2 / radius[cx, cy, cz] ** 2, 0.0, None)
                total += height[cx, cy, cz] * k * k
    return total


def equalise(v):
    """An even spread over 0..1, keeping the order of the values."""
    flat = v.ravel()
    ranks = np.empty(flat.size)
    ranks[np.argsort(flat, kind='stable')] = (np.arange(flat.size) + 0.5) / flat.size
    return ranks.reshape(v.shape)


def main():
    os.makedirs(OUT, exist_ok=True)
    n = 128
    smooth = perlin_fbm(n, 4, 3, 41) * 0.5 + 0.5          # broad: clusters and gaps
    billows = perlin_fbm(n, 4, 5, 51) * 0.5 + 0.5         # A
    fine = perlin_fbm(n, 16, 2, 61) * 0.5 + 0.5           # the breakup of rims and lanes

    # Popcorn: big cumulus few, small ones many; gathered where the broad field is high.
    pop = puffs(n, 12, 71) + 0.55 * puffs(n, 24, 72)
    # Between the big puffs, small ones (a bumpy carpet where the cover is full, never a flat film).
    pop = pop * (0.3 + 1.4 * smooth) + 0.35 * puffs(n, 32, 17) / 1.5 * (0.5 + smooth) + 0.04 * smooth + 0.03 * fine

    # Real cells have no straight walls: the coordinates are bent by smooth noise first.
    bend = np.stack([perlin_fbm(n, 4, 3, 100 + i) for i in range(3)]) * 0.55

    # Closed cells: the lanes between cells are where the second-nearest point is about as
    # near as the nearest one. Six cells a tile, each its own brightness; bumpy tops.
    f1, f2, a = cells(n, 6, 81, bend)
    lane = f2 - f1
    closed = np.clip(lane / 0.35, 0.0, 1.0) ** 0.6 * (0.7 + 0.3 * a[..., 0]) + 0.3 * (fine - 0.5) + 0.25 * puffs(n, 24, 82) / 1.5

    # Open cells: rings on the lanes, torn into puffs, thicker in some places than others.
    f1, f2, a = cells(n, 6, 91, bend[::-1] * 1.2)
    rim = 1.0 - np.clip((f2 - f1) / 0.32, 0.0, 1.0)
    ring_puffs = puffs(n, 24, 92) / 1.5
    opened = rim * rim * (0.35 + 0.9 * ring_puffs) * (0.6 + 0.4 * a[..., 1]) + 0.1 * (fine - 0.5)

    volume = np.stack([equalise(pop), equalise(closed), equalise(opened), equalise(billows)], axis=-1)
    image = tile(to_byte(volume), 16, 8)
    path = os.path.join(OUT, 'cloud_patterns.png')
    Image.fromarray(image, 'RGBA').save(path)
    print(path, image.shape)


if __name__ == '__main__':
    main()
