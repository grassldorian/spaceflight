# Bakes the Sun's glare: what a camera lens with a seven-bladed (fourteen rays) aperture makes of a point of
# light far brighter than the rest of the picture. Writes
# Data/Raw/derived/Sky/sun_glare.png (1024 x 1024 RGB), used by M_SunGlare.
#
#   python -I Tools/Content/make_glare.py
#
# The far-field diffraction pattern is the squared Fourier transform of the aperture; it
# scales with wavelength, so red spreads further than blue (the faint colour in the rays).
import os

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Sky')


def aperture(n, radius, blades=7, seed=5):
    """Seven slightly uneven, slightly curved blades (uneven blades make uneven rays), and dust."""
    s = np.arange(n) - n / 2
    x, y = np.meshgrid(s, s)
    rng = np.random.default_rng(seed)
    mask = np.ones((n, n))
    for blade in range(blades):
        angle = 2 * np.pi * (blade + rng.uniform(-0.035, 0.035)) / blades + 0.2
        bend = radius * rng.uniform(9.0, 40.0)  # the blade's edge is an arc of this radius
        edge = radius * rng.uniform(0.88, 0.93)
        away = np.hypot(x - (edge - bend) * np.cos(angle), y - (edge - bend) * np.sin(angle)) - bend
        mask *= np.clip(0.5 - away / 1.5, 0.0, 1.0)
    for _ in range(40):
        cx, cy, r = rng.uniform(-radius, radius), rng.uniform(-radius, radius), rng.uniform(1.5, 5.0)
        mask *= 1.0 - 0.5 * np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / (r * r))
    return mask


def spectrum():
    """Wavelengths (nm) and roughly what each adds to red, green and blue."""
    nm = np.linspace(400.0, 700.0, 61)
    weights = np.stack([np.exp(-((nm - 610.0) / 45.0) ** 2), np.exp(-((nm - 545.0) / 42.0) ** 2), np.exp(-((nm - 455.0) / 32.0) ** 2)], axis=1)
    return nm, weights / weights.sum(axis=0)


def main():
    os.makedirs(OUT, exist_ok=True)
    n = 2048
    power = np.abs(np.fft.fftshift(np.fft.fft2(np.fft.ifftshift(aperture(n, 170.0))))) ** 2
    power /= power.max()
    power = gaussian_filter(power, 0.8)
    size = 1024
    s = (np.arange(size) + 0.5) / size * 2.0 - 1.0
    x, y = np.meshgrid(s, s)
    r = np.hypot(x, y)
    rgb = np.zeros((size, size, 3))
    # Every wavelength has its own scale, so over the whole spectrum the rings smear into rays.
    for nm, weight in zip(*spectrum()):
        scale = 400.0 / nm
        layer = map_coordinates(power, [n / 2 + y * n * 0.49 * scale, n / 2 + x * n * 0.49 * scale], order=1)
        rgb += layer[..., None] * weight
    rgb /= rgb.max(axis=(0, 1))
    rays = np.log1p(rgb * 1.0e8) / np.log1p(1.0e8)           # the huge range, as a film would show it
    # Thin, faint rays that die away close to the Sun: a clean modern lens. (They were thick and
    # reached across a quarter of the screen: a star filter.)
    rays = np.clip((rays - 0.34) / 0.66, 0.0, 1.0) ** 3.2 * np.exp(-r * 6.0)[..., None]
    # What scatters in the glass: a soft glow close to the disc, without an edge.
    halo = np.exp(-r * 6.0) * 0.022 + np.exp(-r * 18.0) * 0.10 + np.exp(-r * 60.0) * 0.5
    glare = 0.55 * rays + halo[..., None] * np.array([1.0, 0.975, 0.94])
    fade = np.clip((1.0 - r) / 0.4, 0.0, 1.0)                # nothing at the quad's edge
    glare *= (fade * fade * (3 - 2 * fade))[..., None]
    # Square root, so the faint outer glow doesn't band in 8 bits; the material squares it.
    glare = np.sqrt(np.clip(glare, 0, 1))
    rng = np.random.default_rng(1)
    Image.fromarray(np.clip(glare * 255 + rng.uniform(0, 1, glare.shape) * (glare > 0.002), 0, 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, 'sun_glare.png'))
    print('sun glare', glare.shape, 'mean %.4f' % glare.mean())


if __name__ == '__main__':
    main()
