# Bakes the feathers of the high, icy clouds (PcHighClouds in Shaders/Private/CloudGrid.ush), a tiling 2048^2 RGB8 picture:
#   Data/Raw/derived/Noise/cloud_feathers.png  for T_CloudFeathers (group cloudgrid of make_assets.py)
#   Intermediate/CloudLab/feathers.raw         the same with its mips (RGBA8) for the offline lab
#   R  mares' tails: tufts whose ice falls out in fine threads, all combed one way, hooked at the head and fading at the end
#   G  other ones: smaller, more curled
#   B  long threads side by side, for where they close to a sheet
# The wind blows along +x. The threads are drawn one by one: each starts at the head of its tuft and drifts with the air,
# so those of one tuft bend and curl together, as real ones do. Square roots are stored, for the thin ends.
import os
import sys
import numpy as np
from PIL import Image

QUICK = 'quick' in sys.argv     # a rough one, to look at
N = 2048 if QUICK else 4096    # drawn at this size
OUT = 2048                     # kept at this one
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))


def stream(rng, across, size=1024):
    """Air that turns in eddies of about 1/across of the tile: its speed on a grid, about 1 strong."""
    k = np.fft.fftfreq(size) * size
    kx, ky = np.meshgrid(k, k)
    r = np.hypot(kx, ky)
    f = np.fft.fft2(rng.standard_normal((size, size))) * np.exp(-((r - across) / (0.45 * across)) ** 2)
    u, v = np.fft.ifft2(1j * ky * f).real, np.fft.ifft2(-1j * kx * f).real
    s = np.sqrt((u * u + v * v).mean())
    return np.stack([u, v], -1).astype(np.float32) / s


def read(grid, p):
    """grid at p (0..1, going round), between its points."""
    n = len(grid)
    q = p * n - 0.5
    i = np.floor(q).astype(np.int32)
    f = (q - i).astype(np.float32)
    x0, y0 = i[:, 0] % n, i[:, 1] % n
    x1, y1 = (x0 + 1) % n, (y0 + 1) % n
    fx, fy = f[:, :1], f[:, 1:]
    return (grid[y0, x0] * (1 - fx) + grid[y0, x1] * fx) * (1 - fy) + (grid[y1, x0] * (1 - fx) + grid[y1, x1] * fx) * fy


class Sheet:
    """What has been drawn. The points are gathered and added up in large lots: that is what takes the time."""
    def __init__(self):
        self.total, self.at, self.w, self.n = np.zeros(N * N, np.float64), [], [], 0

    def draw(self, p, w):
        q = p * N - 0.5
        i = np.floor(q).astype(np.int32)
        f = (q - i).astype(np.float32)
        x, y = i[:, 0] % N, i[:, 1] % N
        right, under = (x + 1) % N, (y + 1) % N
        fx, fy = f[:, 0], f[:, 1]
        self.at += [y * N + x, y * N + right, under * N + x, under * N + right]
        self.w += [w * (1 - fx) * (1 - fy), w * fx * (1 - fy), w * (1 - fx) * fy, w * fx * fy]
        self.n += 4 * len(p)
        if self.n > 40e6:
            self.add()

    def add(self):
        if self.n:
            self.total += np.bincount(np.concatenate(self.at), np.concatenate(self.w), N * N)
        self.at, self.w, self.n = [], [], 0
        return self.total.reshape(N, N)


def threads(p, heading, turn, length, weight, astray, air, rise):
    """Draws them all at once, a texel at a time. heading: which way each sets out (radians); turn: how quickly it comes
    round into the wind; astray: how far it leaves the others' way (radians); air: (speed grid, strength) pairs that bend them; rise: the share of its length until it is full."""
    sheet = Sheet()
    stride, parts = 5.0 / N, 5
    p, heading, turn, length, weight, astray = (a.astype(np.float32) for a in (p, heading, turn, length, weight, astray))
    gone = 0.0
    while len(p):
        a = heading * np.exp(-gone / turn) + astray
        v = np.stack([np.cos(a), np.sin(a)], -1)
        for grid, strength in air:
            v = v + strength * read(grid, p % 1.0)
        v *= stride / np.linalg.norm(v, axis=1, keepdims=True)
        for j in range(parts):
            s = np.minimum((gone + stride * j / parts) / length, 1.0)
            sheet.draw(p + v * (j / parts), weight * np.minimum(s / rise, 1.0) * (1 - s) ** 1.6)
        p = p + v
        gone += stride
        alive = gone < length
        p, heading, turn, length, weight, astray = (a[alive] for a in (p, heading, turn, length, weight, astray))
    return sheet.add()


def tails(seed, tufts, small, large, each, curl):
    """Mares' tails. tufts: how many; small, large: how long (of the tile); each: threads in a tuft; curl: how they twist."""
    rng = np.random.default_rng(seed)
    air = [(stream(rng, 4), 0.30 * curl), (stream(rng, 11), 0.22 * curl), (stream(rng, 24), 0.07 * curl)]
    P, H, T, L, W, A = [], [], [], [], [], []
    side = int(np.ceil(np.sqrt(tufts)))
    cells = rng.permutation(side * side)[:tufts]
    for c in cells:
        middle = (np.array([c % side, c // side]) + rng.random(2)) / side
        size = small * (large / small) ** (rng.random() ** 1.6)
        n = int(each * (size / large) ** 1.2) + 400
        lean = rng.choice([-1, 1]) * rng.uniform(0.35, 1.25)      # the head lies across the wind, more or less
        bow = rng.uniform(-1.2, 1.2)
        # The head: a bowed line; the ice leaves it in bundles.
        bundles = rng.integers(7, 22)
        at = rng.random(bundles)
        wide = 0.012 + 0.07 * rng.random(bundles) ** 2
        strong = np.exp(0.8 * rng.standard_normal(bundles)) * wide ** 0.5
        pick = rng.choice(bundles, n, p=strong / strong.sum())
        u = at[pick] + wide[pick] * rng.standard_normal(n)
        keep = rng.random(n) < np.exp(-((u - 0.5) / 0.42) ** 4)
        u, pick = u[keep], pick[keep]
        n = len(u)
        angle = lean + bow * (u - 0.5)
        head = 0.55 * size * np.stack([(u - 0.5) * np.cos(angle), (u - 0.5) * np.sin(angle)], -1)
        head += 0.012 * size * rng.standard_normal((n, 2))
        P.append(middle + head)
        # They set out along the head and swing round into the wind: the hook.
        own = rng.normal(0, 0.12, bundles)[pick]
        H.append(np.full(n, lean * rng.uniform(0.7, 1.5)) + own)
        T.append(np.full(n, size * rng.uniform(0.10, 0.35)) * np.exp(0.15 * rng.standard_normal(n)))
        L.append(size * np.clip(np.exp(0.45 * rng.standard_normal(n)) * 0.75 * np.exp(0.35 * rng.standard_normal(bundles))[pick], 0.12, 2.2))
        A.append(0.075 * rng.standard_normal(n))
        W.append(np.exp(0.5 * rng.standard_normal(n)) * rng.uniform(0.5, 1.3) * np.sqrt(size / large))
    P, H, T, L, W, A = (np.concatenate(a) for a in (P, H, T, L, W, A))
    print(f'{len(P)} threads, {L.sum() * N / 1e6:.0f} M texels', flush=True)
    return threads(P, H, T, L, W, A, air, 0.12)


def sheet(seed, count):
    """Long threads side by side, in bundles."""
    rng = np.random.default_rng(seed)
    air = [(stream(rng, 3), 0.16), (stream(rng, 9), 0.12), (stream(rng, 30), 0.05)]
    bundles = 420
    middle = rng.random((bundles, 2))
    wide = 0.002 + 0.022 * rng.random(bundles) ** 2
    strong = np.exp(0.7 * rng.standard_normal(bundles)) * wide
    pick = rng.choice(bundles, count, p=strong / strong.sum())
    P = middle[pick] + np.stack([0.10 * rng.standard_normal(count), wide[pick] * rng.standard_normal(count)], -1)
    L = np.clip(0.30 * np.exp(0.5 * rng.standard_normal(count)), 0.05, 0.9)
    return threads(P, 0.12 * rng.standard_normal(bundles)[pick], np.full(count, 0.2), L, np.exp(0.6 * rng.standard_normal(count)),
                   0.03 * rng.standard_normal(count), air, 0.35)


def finish(total, full):
    """full: this share of it is as dense as it gets."""
    v = total.reshape(OUT, N // OUT, OUT, N // OUT).mean((1, 3))
    v = v / np.quantile(v, 1 - full)
    v = 1.07 * v / (v + 0.45)                                    # (no hard end at the top)
    return np.sqrt(np.clip(v, 0, 1))


if __name__ == '__main__':
    quick = 0.25 if QUICK else 1.0
    r = finish(tails(11, 46, 0.10, 0.42, int(26000 * quick), 1.0), 0.02)
    g = finish(tails(29, 110, 0.05, 0.20, int(9000 * quick), 1.5), 0.02)
    b = finish(sheet(5, int(170000 * quick)), 0.04)
    out = (np.stack([r, g, b], -1) * 255 + 0.5).astype(np.uint8)
    print('means', (out / 255.0).reshape(-1, 3).mean(0).round(3), 'empty', (out < 8).reshape(-1, 3).mean(0).round(3))
    lab = os.path.join(ROOT, 'Intermediate', 'CloudLab')
    if os.path.isdir(lab):
        with open(os.path.join(lab, 'feathers.raw'), 'wb') as f:
            mip = out.astype(np.float32)
            while True:
                f.write(np.concatenate([mip + 0.5, np.full(mip.shape[:2] + (1,), 255.0)], -1).astype(np.uint8).tobytes())
                if len(mip) == 1:
                    break
                mip = 0.25 * (mip[::2, ::2] + mip[1::2, ::2] + mip[::2, 1::2] + mip[1::2, 1::2])
    Image.fromarray(out, 'RGB').save(os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Noise', 'cloud_feathers.png'))
