# The Milky Way for the night sky, from NASA SVS's Deep Star Maps 2020 (the layer without the
# single stars: those come from the Yale catalogue). Run once, with OpenCV:
#
#   python Tools/Content/make_milkyway.py
#
# Input:  Data/Raw/milky_way/milkyway_2020_8k.exr (celestial J2000, 0h RA in the middle, RA
#         growing to the left). Credit: NASA/Goddard Space Flight Center Scientific Visualization
#         Studio; Gaia DR2: ESA/Gaia/DPAC.
# Output: Data/Raw/derived/Sky/milky_way.png, 8 bits a channel, square root of the brightness.

import os

os.environ['OPENCV_IO_ENABLE_OPENEXR'] = '1'

import cv2  # noqa: E402  (reads the variable above when it loads)
import numpy as np  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SOURCE = os.path.join(ROOT, 'Data', 'Raw', 'milky_way', 'milkyway_2020_8k.exr')
TARGET = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Sky', 'milky_way.png')
WIDTH = 8192
BRIGHTEST = 0.16  # what white stands for


def blur(image, sigma, bands=256):
    """Gaussian that wraps around in right ascension and is round on the sky: towards the poles it
    is wider across the map."""
    height, width = image.shape[:2]
    rows = cv2.GaussianBlur(image, (1, 2 * int(3 * sigma) + 1), 0.001, sigmaY=sigma, borderType=cv2.BORDER_REFLECT).reshape(image.shape)
    out = np.empty_like(rows)
    for top in range(0, height, max(height // bands, 1)):
        part = rows[top:top + max(height // bands, 1)]
        across = sigma / max(np.cos((0.5 - (top + 0.5 * len(part)) / height) * np.pi), 0.05)
        pad = min(int(3 * across) + 1, width // 2 - 1)
        wide = np.concatenate([part[:, -pad:], part, part[:, :pad]], axis=1)
        out[top:top + len(part)] = cv2.GaussianBlur(wide, (2 * pad + 1, 1), across, sigmaY=0.001, borderType=cv2.BORDER_REFLECT).reshape(wide.shape)[:, pad:pad + width]
    return out


def main():
    sky = cv2.imread(SOURCE, cv2.IMREAD_UNCHANGED)[..., :3].astype(np.float32)
    if sky.shape[1] != WIDTH:
        sky = cv2.resize(sky, (WIDTH, WIDTH // 2), interpolation=cv2.INTER_AREA)
    # A few bright clusters and leftover stars are single texels: no brighter than 4 times what is around them.
    around = blur(sky, 6.0)
    sky = np.minimum(sky, 4.0 * around)
    # Away from the band it is faint counts per pixel, so grain: the fainter, the smoother. (By how
    # bright it is for degrees around, so that the dark lanes within the band stay sharp.)
    sky = 0.35 * sky + 0.65 * blur(sky, 1.2)
    smooth = blur(sky, 14.0)
    small = cv2.resize(sky, (WIDTH // 8, WIDTH // 16), interpolation=cv2.INTER_AREA)
    level = cv2.resize(blur(small, 12.0), (WIDTH, WIDTH // 2), interpolation=cv2.INTER_LINEAR).mean(axis=2, keepdims=True)
    level = np.maximum(level, blur(sky, 8.0).mean(axis=2, keepdims=True))  # (and small bright things: the Magellanic Clouds)
    sky = sky + (smooth - sky) * np.clip((0.012 - level) / 0.008, 0.0, 1.0)
    # The darkest sky isn't a grey veil.
    floor = np.percentile(smooth, 5, axis=(0, 1))
    sky = np.maximum(sky - floor, 0.0) / BRIGHTEST
    sky = sky / (1.0 + np.maximum(sky - 0.6, 0.0))  # a soft shoulder
    noise = np.random.default_rng(1).random(sky.shape, dtype=np.float32) - 0.5
    out = np.clip(np.sqrt(np.clip(sky, 0.0, 1.0)) * 255.0 + noise, 0, 255).round().astype(np.uint8)
    cv2.imwrite(TARGET, out)
    print('%s: %.1f MB, floor %s' % (TARGET, os.path.getsize(TARGET) / 1e6, floor))


main()
