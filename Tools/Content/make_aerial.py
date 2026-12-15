# Bakes the two textures the home planet's ground is drawn with from the air, where single trees and
# tussocks are a few pixels wide. Photos of grass or leaves blown up to that size read as fur.
#
#   Data/Raw/derived/Aerial/canopy.png  1024 x 1024 RGBA, 256 m across (0.25 m a pixel):
#       a closed forest from above: some 500 crowns of 4 to 24 m, each with its own height, lumps
#       and tone. R G normal (x, y; 0.5 is flat), B how much sky a spot sees (dark gaps), A the
#       tree's tone (0.5 is the mean)
#   Data/Raw/derived/Aerial/open.png    1024 x 1024 RGBA, 512 m across (0.5 m a pixel):
#       open country: R G normal of hummocks and tussocks, B the soil's and the grass's tone (0.5 is
#       the mean), A shrubs (0 none, 1 the middle of one)
#
# Both tile. The terrain material gives every patch of ground its own offset and quarter turn of
# them, so they never line up into a grid. Our own work, no photos.
#
#   python -I Tools/Content/make_aerial.py
import os

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Aerial')


def fractal(n, first, last, slope, rng):
    """Noise that tiles: random waves from first to last cycles across the tile, amplitude f^-slope; spread 1."""
    f = np.hypot(*np.meshgrid(np.fft.fftfreq(n, 1.0 / n), np.fft.fftfreq(n, 1.0 / n)))
    amplitude = np.where((f >= first) & (f <= last), np.maximum(f, 1.0) ** -slope, 0.0)
    v = np.fft.ifft2(np.fft.fft2(rng.normal(size=(n, n))) * amplitude).real
    return (v - v.mean()) / v.std()


def scatter(n, count, spacing, rng, density=None, tries=30):
    """Points that keep their distance (spacing in pixels, one a point), wrapped; density 0..1 thins them."""
    cell = max(float(np.max(spacing)), 1.0)
    grid = {}
    size = max(int(n // cell), 1)
    points = []
    for i in range(count):
        for _ in range(tries):
            p = rng.random(2) * n
            if density is not None and rng.random() > density[int(p[1]) % n, int(p[0]) % n]:
                continue
            gx, gy = int(p[0] / n * size), int(p[1] / n * size)
            near = [q for ox in (-1, 0, 1) for oy in (-1, 0, 1) for q in grid.get(((gx + ox) % size, (gy + oy) % size), ())]
            ok = True
            for x, y, s in near:
                dx, dy = abs(x - p[0]), abs(y - p[1])
                dx, dy = min(dx, n - dx), min(dy, n - dy)
                if dx * dx + dy * dy < (0.5 * (s + spacing[i])) ** 2:
                    ok = False
                    break
            if ok:
                grid.setdefault((gx, gy), []).append((p[0], p[1], spacing[i]))
                points.append((p[0], p[1], i))
                break
    return points


def normal_of(height, metres):
    """x and y of the surface normal of a tiling height field (both in metres a pixel), 0..1 with 0.5 flat."""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2.0 * metres)
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2.0 * metres)
    length = np.sqrt(1.0 + dx * dx + dy * dy)
    return 0.5 - 0.5 * dx / length, 0.5 - 0.5 * dy / length


def save(name, channels):
    os.makedirs(OUT, exist_ok=True)
    image = np.clip(np.round(np.stack(channels, axis=-1) * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(image, 'RGBA').save(os.path.join(OUT, name))
    print(name, image.shape, 'means', [round(float(c.mean()), 3) for c in channels], 'spreads', [round(float(c.std()), 3) for c in channels])


def canopy(n=1024, across=256.0, seed=11):
    rng = np.random.default_rng(seed)
    metres = across / n
    # Few big trees, many small ones; big ones first, so that the small fill the gaps.
    count = 2600
    diameter = np.sort(np.clip(rng.lognormal(np.log(8.5), 0.38, count), 4.5, 24.0))[::-1]
    points = scatter(n, count, diameter * 0.88 / metres, rng)
    height = np.full((n, n), 2.0)
    tone = np.full((n, n), 0.35)
    # Boughs (2 to 6 m) and the sprays of leaves on them (under 1.5 m); their edge is ragged by both.
    boughs, leaves = fractal(n, 40, 130, 0.6, rng), fractal(n, 170, 420, 0.3, rng)
    warp_x = 0.8 * fractal(n, 30, 130, 0.7, rng) + 0.45 * fractal(n, 130, 400, 0.3, rng)
    warp_y = 0.8 * fractal(n, 30, 130, 0.7, rng) + 0.45 * fractal(n, 130, 400, 0.3, rng)
    stand = fractal(n, 1, 6, 1.0, rng)
    for x, y, i in points:
        radius = 0.5 * diameter[i]
        reach = int(np.ceil(radius * 1.35 / metres))
        ix, iy = np.arange(int(x) - reach, int(x) + reach + 1), np.arange(int(y) - reach, int(y) + reach + 1)
        gx, gy = np.meshgrid(ix, iy)
        wx, wy = gx % n, gy % n
        stretch, turn = rng.uniform(0.85, 1.18), rng.uniform(0, np.pi)
        dx = (gx - x) * metres + (0.10 * radius + 0.25) * warp_x[wy, wx]
        dy = (gy - y) * metres + (0.10 * radius + 0.25) * warp_y[wy, wx]
        u = (dx * np.cos(turn) + dy * np.sin(turn)) * stretch
        v = (-dx * np.sin(turn) + dy * np.cos(turn)) / stretch
        d = np.sqrt(u * u + v * v) / radius
        top = 9.0 + 0.75 * diameter[i] + rng.normal(0.0, 2.2) + 1.2 * stand[int(y) % n, int(x) % n]
        dome = top - radius * rng.uniform(0.55, 1.1) * d ** rng.uniform(1.7, 3.0) + (0.035 * radius + 0.12) * boughs[wy, wx] + 0.10 * leaves[wy, wx]
        inside = (d < 1.06) & (dome > height[wy, wx])
        own = 0.5 + rng.normal(0.0, 0.13) + 0.05 * stand[int(y) % n, int(x) % n]
        if rng.random() < 0.05:
            own += rng.choice([-0.22, 0.26])  # a few kinds that stand out
        height[wy[inside], wx[inside]] = dome[inside]
        tone[wy[inside], wx[inside]] = own
    height = gaussian_filter(height, 0.6, mode='wrap')
    # The sky a spot sees: lower than what stands round it, darker.
    sky = np.ones((n, n))
    for radius, share in ((0.7, 0.30), (2.0, 0.45), (5.0, 0.40)):
        below = gaussian_filter(height, radius / metres, mode='wrap') - height
        sky -= share * np.clip(below / (1.6 * radius), -0.35, 1.0)
    sky = np.clip(0.12 + 0.7 * sky, 0.02, 1.0)
    tone = np.clip(gaussian_filter(tone, 0.6, mode='wrap') + 0.03 * boughs + 0.045 * leaves, 0.0, 1.0)
    tone += 0.5 - tone.mean()
    # Leaves scatter the light: a crown is never shaded as hard as a solid of its shape.
    nx, ny = normal_of(0.30 * height + 0.30 * gaussian_filter(height, 1.0 / metres, mode='wrap'), metres)
    save('canopy.png', [nx, ny, sky, tone])
    print('  crowns', len(points))


def open_country(n=1024, across=512.0, seed=23):
    rng = np.random.default_rng(seed)
    metres = across / n
    patches = fractal(n, 2, 24, 1.1, rng)
    fine = fractal(n, 24, 300, 0.75, rng)
    ground = 0.35 * fractal(n, 6, 60, 1.6, rng) + 0.10 * fractal(n, 60, 400, 0.9, rng)  # hummocks, metres
    # Shrubs stand in loose groups, few of them large.
    density = np.clip(0.28 + 0.34 * fractal(n, 3, 40, 1.0, rng), 0.02, 1.0)
    count = 9000
    diameter = np.sort(np.clip(rng.lognormal(np.log(2.0), 0.55, count), 0.9, 9.0))[::-1]
    points = scatter(n, count, diameter * 1.15 / metres, rng, density, tries=6)
    shrub = np.zeros((n, n))
    ragged_x, ragged_y = fractal(n, 60, 480, 0.5, rng), fractal(n, 60, 480, 0.5, rng)
    for x, y, i in points:
        radius = 0.5 * diameter[i]
        reach = int(np.ceil(radius * 1.6 / metres)) + 1
        gx, gy = np.meshgrid(np.arange(int(x) - reach, int(x) + reach + 1), np.arange(int(y) - reach, int(y) + reach + 1))
        wx, wy = gx % n, gy % n
        stretch, turn = rng.uniform(0.75, 1.33), rng.uniform(0, np.pi)
        dx = (gx - x) * metres + (0.20 * radius + 0.15) * ragged_x[wy, wx]
        dy = (gy - y) * metres + (0.20 * radius + 0.15) * ragged_y[wy, wx]
        d = np.hypot((dx * np.cos(turn) + dy * np.sin(turn)) * stretch, (-dx * np.sin(turn) + dy * np.cos(turn)) / stretch) / radius
        one = np.clip(1.25 - d, 0.0, 1.0) * rng.uniform(0.6, 1.0)
        shrub[wy, wx] = np.maximum(shrub[wy, wx], one)
        ground[wy, wx] += np.sqrt(np.clip(1.0 - d * d, 0.0, 1.0)) * radius * 0.3
    tone = 0.5 + 0.10 * patches + 0.07 * fine
    tone += 0.5 - tone.mean()
    nx, ny = normal_of(ground, metres)
    save('open.png', [nx, ny, np.clip(tone, 0, 1), np.clip(shrub, 0, 1)])
    print('  shrubs', len(points))


if __name__ == '__main__':
    canopy()
    open_country()
