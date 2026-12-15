# The planet's clouds as a satellite sees them (satellite.hlsl), and how much of it they cover.
#
#   python -I Tools/CloudLab/grid/satellite.py [--maps file] [--hours h] [--sheet name] [--cover] name=lat,lon,km ...
#
# A view is a place and how many km the picture is wide (0: the whole planet). --maps: weather maps made elsewhere
# (a .npz with a and b, uint8, height x width x 4) instead of the game's own.
import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gridlab


def shader():
    def read(*p):
        return open(os.path.join(gridlab.ROOT, *p), encoding='utf-8').read().replace('#pragma once', '')
    s = read('Tools', 'CloudLab', 'grid', 'satellite.hlsl')
    s = s.replace('@CLOUDS@', read('Shaders', 'Private', 'CloudGrid.ush')).replace('@MAPS@', read('Shaders', 'Private', 'CloudMaps.ush'))
    path = os.path.join(gridlab.OUT, 'satellite_full.hlsl')
    open(path, 'w', encoding='utf-8').write(s)
    return path


def render(lat, lon, km, width=960, height=540, mode=0, hours=0, maps=None, sunel=45, sunaz=140, extra=()):
    exe = gridlab.build()
    raw = os.path.join(gridlab.OUT, f'sat{os.getpid()}.rgb')
    options = dict(lat=lat, lon=lon, alt=1000, pitch=-90, bearing=0, width=width, height=height, u0=km, u1=mode, warmup=0, hours=hours, old=1)
    if sunel is not None:
        options.update(sunel=sunel, sunaz=sunaz)
    args = [f'{k}={v}' for k, v in options.items()] + list(extra)
    if maps:
        m = np.load(maps)
        for name in 'ab':
            m[name].tofile(os.path.join(gridlab.OUT, f'map_{name}.raw'))
            args.append(f'map{name}=' + os.path.join(gridlab.OUT, f'map_{name}.raw'))
        args.append(f'mapw={m["a"].shape[1]}')
    r = subprocess.run([exe, shader(), gridlab.LAB, os.path.join(gridlab.ROOT, 'Data'), 'out=' + raw] + args, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f'{r.stdout}{r.stderr[:3000]}')
    data = np.fromfile(raw, np.uint8).reshape(height, width, 3)
    os.remove(raw)
    return data


def film(v):  # gridlab.cpp's curve
    v = v * 0.6
    return np.round(np.clip(v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14), 0, 1) ** (1 / 2.2) * 255)


LINEAR = np.linspace(0, 2, 4001)


def seen(lat, lon, km, width=960, height=540, fine=4, **k):
    """The picture a pixel's average makes: small clouds and the gaps between them run together, as they do for a real satellite."""
    d = render(lat, lon, km, width * fine, height * fine, **k).astype(float)
    light = np.interp(d, film(LINEAR), LINEAR).reshape(height, fine, width, fine, 3).mean((1, 3))
    return film(light).astype(np.uint8)


def cover(hours=0, maps=None):
    """By latitude: how much the clouds below hide, and all of them (share of places more than a third hidden)."""
    out = []
    for mode in (1, 2):
        d = render(0, 0, 0, 1440, 720, mode, hours, maps, None)[..., 0].astype(float)
        out.append((d > film(np.array(0.33))).mean(1))
    lat = 90 - (np.arange(720) + 0.5) / 4
    return lat, out[0], out[1]


def blurred(hours=0, maps=None):
    """The share of 10 km pixels that look cloudy (a sixth hidden), and that look white (a third). NASA's picture of a day has 0.68 and 0.57."""
    fine, w = 6, 800
    d = render(0, 0, 0, w * fine, w // 2 * fine, 2, hours, maps, None)[..., 0].astype(float)
    hidden = np.interp(d, film(LINEAR), LINEAR).reshape(w // 2, fine, w, fine).mean((1, 3))
    area = np.cos(np.radians(90 - (np.arange(w // 2) + 0.5) * 360 / w))
    return tuple(np.average((hidden > t).mean(1), weights=area) for t in (0.17, 0.3))


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--maps')
    a.add_argument('--hours', type=float, default=0)
    a.add_argument('--sheet', default='satellite')
    a.add_argument('--cover', action='store_true')
    a.add_argument('--size', default='960x540')
    a.add_argument('--columns', type=int, default=2)
    a.add_argument('--fine', type=int, default=4, help='pictures drawn so much larger, then averaged')
    a.add_argument('views', nargs='*')
    args = a.parse_args()
    w, h = (int(x) for x in args.size.split('x'))
    if args.cover:
        lat, low, every = cover(args.hours, args.maps)
        area = np.cos(np.radians(lat))
        print(f'cover: {np.average(low, weights=area):.2f} below, {np.average(every, weights=area):.2f} with cirrus')
        print('as a satellite sees it (pixels of 10 km): thin %.2f, bright %.2f' % blurred(args.hours, args.maps))
        for a0 in range(75, -90, -15):
            band = (lat < a0 + 7.5) & (lat > a0 - 7.5)
            print(f'  {a0:4d}: {low[band].mean():.2f} {every[band].mean():.2f}')
    images = []
    for view in args.views:
        name, _, at = view.partition('=')
        lat, lon, km = (float(x) for x in at.split(','))
        picture = seen(lat, lon, km, w, h, args.fine, hours=args.hours, maps=args.maps)
        image = Image.fromarray(picture)
        print(f'{name}: ' + ', '.join('%.2f over %d' % ((picture.min(-1) > t).mean(), t) for t in (100, 130)))
        ImageDraw.Draw(image).text((8, 6), f'{name}  {km:.0f} km' if km else name, fill=(255, 255, 0))
        images.append(image)
    if images:
        n = min(args.columns, len(images))
        sheet = Image.new('RGB', (w * n, h * ((len(images) + n - 1) // n)))
        for i, image in enumerate(images):
            sheet.paste(image, (i % n * w, i // n * h))
        path = os.path.join(gridlab.OUT, args.sheet + '.png')
        sheet.save(path)
        print(path)


if __name__ == '__main__':
    main()
