# Bakes the detail of the clouds near the camera (Shaders/Private/CloudGrid.ush), a tiling 128^3 RGBA8 noise:
#   Data/Raw/derived/Noise/cloud_billows.png   in 16 x 8 tiles, for T_CloudBillows (group cloudgrid of make_assets.py)
#   Intermediate/CloudLab/billows.raw          the same for the offline lab
#   R, G, B  unions of round bumps with sharp creases between them, like a cauliflower: 6, 13 and 27 across the tile
#   A        thin curling strands, for torn and icy cloud
import os
import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

N = 128
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))


def grid():
    c = (np.arange(N) + 0.5) / N
    z, y, x = np.meshgrid(c, c, c, indexing='ij')
    return np.stack([x, y, z], -1).reshape(-1, 3)


def bumps(across, seed):
    """The upper surface of spheres of mixed sizes packed into the tile, 0..1."""
    rng = np.random.default_rng(seed)
    cell = np.stack(np.meshgrid(*[np.arange(across)] * 3, indexing='ij'), -1).reshape(-1, 3)
    points = ((cell + rng.random(cell.shape)) / across) % 1.0
    size = (0.5 + 0.5 * rng.random(len(points))) / across
    d, i = cKDTree(points, boxsize=1.0).query(grid(), k=10, workers=-1)
    v = ((size[i] ** 2 - d ** 2) * across ** 2).max(-1)  # round on top, sharp creases, and the gaps carry on downwards
    v = np.where(v > 0, np.sqrt(np.clip(v, 0, None)), 0.6 * v)
    return np.clip((v - v.mean()) / (4.6 * v.std()) + 0.5, 0, 1).reshape(N, N, N)


def smooth(across, seed):
    """Gaussian noise with features of about 1/across of the tile, about -1..1."""
    rng = np.random.default_rng(seed)
    k = np.sqrt(sum(a ** 2 for a in np.meshgrid(*[np.fft.fftfreq(N) * N] * 3, indexing='ij')))
    n = np.fft.ifftn(np.fft.fftn(rng.standard_normal((N, N, N))) * np.exp(-((k - across) / (0.35 * across)) ** 2)).real
    return n / (2.2 * n.std())


def strands(seed):
    bend = np.stack([smooth(3, seed + i) for i in range(3)], -1).reshape(-1, 3) * 0.05
    at = ((grid() + bend) * N).astype(int) % N
    total = np.zeros(N ** 3)
    for across, weight, s in ((7, 0.5, 10), (15, 0.3, 20), (30, 0.2, 30)):
        n = smooth(across, seed + s).reshape(N, N, N)
        total += weight * (1.0 - np.clip(np.abs(n[at[:, 2], at[:, 1], at[:, 0]]) * 1.6, 0, 1)) ** 1.5
    return total.reshape(N, N, N)


if __name__ == '__main__':
    out = np.stack([bumps(6, 1), bumps(13, 2), bumps(27, 3), strands(50)], -1)
    print('means', out.reshape(-1, 4).mean(0).round(3), 'spread', out.reshape(-1, 4).std(0).round(3))
    out = (np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8)
    lab = os.path.join(ROOT, 'Intermediate', 'CloudLab')
    if os.path.isdir(lab):
        out.tofile(os.path.join(lab, 'billows.raw'))
    tiles = out.reshape(8, 16, N, N, 4).transpose(0, 2, 1, 3, 4).reshape(8 * N, 16 * N, 4)
    Image.fromarray(tiles, 'RGBA').save(os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Noise', 'cloud_billows.png'))
