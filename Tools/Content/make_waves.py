# Bakes the sea's wave map: a tileable patch of wind waves, used at three sizes by M_Terrain.
# Writes Data/Raw/derived/Sea/T_SeaWaves.png (512 x 512 RGBA, linear):
#   R, G  surface slope along u and v:  slope = (value - 128/255) * 8, in units of the rms slope
#   B     the slope squared:            (sx^2 + sy^2) / 2 = value * 16
#   A     how folded the crest is (whitecaps), ranked 0-1, so foam > 1 - W covers a part W
#
#   python -I Tools/Content/make_waves.py
#
# Averaging R and G over a pixel (mip levels) flattens the waves; averaging B keeps how steep
# they were. The difference is what the pixel can't show and becomes roughness, so the sea
# glitters the same from a boat and from orbit.
import os

import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Sea')


def waves(n, longest, shortest, choppiness, seed):
    """Random-phase waves between two wavelengths (fractions of the tile). Wind along +u."""
    rng = np.random.default_rng(seed)
    f = np.fft.fftfreq(n) * n
    fx, fy = np.meshgrid(f, f)
    k = np.hypot(fx, fy)
    lo, hi = 1.0 / longest, 1.0 / shortest
    with np.errstate(divide='ignore', invalid='ignore'):
        # Equal slope variance per octave (the equilibrium range of wind waves): height ~ k^-2.
        amplitude = np.where(k > 0, k ** -2.0, 0.0)
        spread = np.where(k > 0, 0.12 + (fx / np.maximum(k, 1e-9)) ** 2, 0.0)
    amplitude *= spread
    amplitude *= np.clip((k - lo * 0.7) / (lo * 0.5), 0, 1) * np.clip((hi * 1.3 - k) / (hi * 0.6), 0, 1)
    spectrum = amplitude * (rng.normal(size=(n, n)) + 1j * rng.normal(size=(n, n)))
    height = np.real(np.fft.ifft2(spectrum))
    # The same phases as the height, so crests and displacement line up.
    spectrum = np.fft.fft2(height)
    unit_x = np.where(k > 0, fx / np.maximum(k, 1e-9), 0.0)
    unit_y = np.where(k > 0, fy / np.maximum(k, 1e-9), 0.0)
    slope_x = np.real(np.fft.ifft2(2j * np.pi * fx * spectrum))  # per tile
    slope_y = np.real(np.fft.ifft2(2j * np.pi * fy * spectrum))
    rms = np.sqrt(0.5 * np.mean(slope_x ** 2 + slope_y ** 2))
    height, spectrum = height / rms, spectrum / rms
    dx = np.real(np.fft.ifft2(-1j * unit_x * spectrum))
    dy = np.real(np.fft.ifft2(-1j * unit_y * spectrum))
    # Water moves in circles, which narrows the crests and widens the troughs: every point
    # shifts sideways by (dx, dy). Find which point lands on each texel.
    s = np.arange(n) / n
    u, v = np.meshgrid(s, s)
    pu, pv = u.copy(), v.copy()
    look = lambda field, a, b: map_coordinates(field, [b * n, a * n], order=3, mode='grid-wrap')
    for _ in range(25):
        pu = u + choppiness * look(dx, pu, pv)
        pv = v + choppiness * look(dy, pu, pv)
    sharp = look(height, pu, pv)
    gx = (np.roll(sharp, -1, 1) - np.roll(sharp, 1, 1)) * n / 2
    gy = (np.roll(sharp, -1, 0) - np.roll(sharp, 1, 0)) * n / 2
    # Where the surface is squeezed most, crests break.
    squeeze = (np.roll(pu - u, -1, 1) - np.roll(pu - u, 1, 1) + np.roll(pv - v, -1, 0) - np.roll(pv - v, 1, 0)) * n / 2
    bend = np.roll(sharp, 1, 0) + np.roll(sharp, -1, 0) + np.roll(sharp, 1, 1) + np.roll(sharp, -1, 1) - 4 * sharp
    print('crests %.1f times sharper than troughs' % (-np.percentile(bend, 0.1) / np.percentile(bend, 99.9)))
    return gx, gy, squeeze


def main():
    os.makedirs(OUT, exist_ok=True)
    n = 512
    gx, gy, squeeze = waves(n, 1.0 / 6.0, 1.0 / 48.0, 0.2, 11)
    gx, gy = gx - gx.mean(), gy - gy.mean()
    rms = np.sqrt(0.5 * np.mean(gx ** 2 + gy ** 2))
    gx, gy = np.clip(gx / rms, -3.95, 3.95), np.clip(gy / rms, -3.95, 3.95)
    rank = np.empty(n * n)
    rank[np.argsort(squeeze.ravel())] = (np.arange(n * n) + 0.5) / (n * n)
    image = np.stack([gx / 8.0 + 128 / 255, gy / 8.0 + 128 / 255, (gx ** 2 + gy ** 2) / 32.0, rank.reshape(n, n)], axis=-1)
    Image.fromarray((np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(os.path.join(OUT, 'T_SeaWaves.png'))
    print('waves: rms slopes %.3f %.3f, steepest %.2f, rank-slope corr %.2f' % (gx.std(), gy.std(), np.abs(gx).max(), np.corrcoef(squeeze.ravel(), gx.ravel())[0, 1]))


if __name__ == '__main__':
    main()
