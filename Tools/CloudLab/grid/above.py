# The clouds from high up, offline (above.hlsl): the game's own maps and rays, without the game.
#
#   python -I Tools/CloudLab/grid/above.py name:alt=15000,pitch=-40[,name=value...] ... [--maps CloudMaps.ush] [--set ...] [--sheet name]
#
# Options as gridlab.py's. u0, u1, u2: the part of the view to draw (its middle, -1..1) and how many times larger;
# u3: km a pixel covers at 1 km (0: as the picture is drawn). k0=1: how much the clouds hide.
import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gridlab

OUT = os.path.join(gridlab.OUT, 'above')
# Over the sea, under the low, broken deck with cirrus of 2026-12-14 (docs/CLOUDS.md).
PLACE = dict(lat=27.8, lon=-67.1, bearing=200, fov=60, sunel=35, sunaz=120, low=0.95, depth=0.10, mid=0.03, high=0.0, base=0.4,
             width=1280, height=720, warmup=0, frames=1, alt=15000, pitch=-40)


def read(path):
    return open(path, encoding='utf-8').read().replace('#pragma once', '')


def shader(maps=None, clouds=None):
    private = os.path.join(gridlab.ROOT, 'Shaders', 'Private')
    s = read(os.path.join(HERE, 'above.hlsl'))
    making = read(os.path.join(private, 'CloudGrid.usf')).split('// --- from above ---')[1].split('// --- their shadows ---')[0]
    making = making[making.index('float3 PcMapPlace('):]  # (what it declares above.hlsl has)
    maps = maps or os.path.join(private, 'CloudMaps.ush')
    s = s.replace('@CLOUDS@', read(clouds or os.path.join(private, 'CloudGrid.ush'))).replace('@MAPS@', read(maps)).replace('@MAKING@', making)
    path = os.path.join(OUT, 'above_full_%s.hlsl' % os.path.splitext(os.path.basename(maps))[0])
    open(path, 'w', encoding='utf-8').write(s)
    return path


def render(options, maps=None):
    o = dict(PLACE)
    o.update(options)
    os.makedirs(OUT, exist_ok=True)
    raw = os.path.join(OUT, f'frames{os.getpid()}.rgb')
    r = subprocess.run([gridlab.build(), shader(maps), gridlab.LAB, os.path.join(gridlab.ROOT, 'Data'), 'out=' + raw, 'old=1', 'maps=1'] +
                       [f'{k}={v}' for k, v in o.items()], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f'{r.stdout}{r.stderr[:4000]}')
    data = np.fromfile(raw, np.uint8).reshape(-1, int(o['height']), int(o['width']), 3)
    os.remove(raw)
    return data, r.stdout.strip()


def options(text):
    return dict(p.split('=') for p in text.split(',') if p)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--maps')
    a.add_argument('--set', default='')
    a.add_argument('--sheet')
    a.add_argument('--columns', type=int, default=2)
    a.add_argument('views', nargs='+')
    args = a.parse_args()
    images = []
    for view in args.views:
        name, _, extra = view.partition(':')
        frames, line = render({**options(args.set), **options(extra)}, args.maps)
        print(f'{name}: {line}', flush=True)
        images.append(Image.fromarray(frames[0]))
        images[-1].save(os.path.join(OUT, name + '.png'))
        ImageDraw.Draw(images[-1]).text((8, 6), name, fill=(255, 255, 0))
    if args.sheet:
        w, h = images[0].size
        n = min(args.columns, len(images))
        sheet = Image.new('RGB', (w * n, h * ((len(images) + n - 1) // n)))
        for i, image in enumerate(images):
            sheet.paste(image, (i % n * w, i // n * h))
        sheet.save(os.path.join(OUT, args.sheet + '.png'))


if __name__ == '__main__':
    main()
