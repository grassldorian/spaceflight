# The new clouds' prototype, offline (see gridlab.cpp).
#
#   python -I Tools/CloudLab/grid/gridlab.py view[/label][:name=value,...] ... [--set name=value,...] [--sheet name]
#
# Draws pictures to Intermediate/CloudLab/grid. render() is there for measuring (measure.py).
import argparse
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
LAB = os.path.join(ROOT, 'Intermediate', 'CloudLab')
OUT = os.path.join(LAB, 'grid')

VIEWS = {
    'storm': dict(lat=-2, lon=-62, alt=40, pitch=12, bearing=120, fov=70, sunel=40, sunaz=150),
    'cumulus': dict(lat=28.6, lon=-82.2, alt=40, pitch=16, bearing=200, fov=70, sunel=40, sunaz=150, low=0.45, depth=0.3, mid=0, high=0),
    'horizon': dict(lat=28.6, lon=-82.2, alt=40, pitch=5, bearing=100, fov=50, sunel=35, sunaz=200, low=0.4, depth=0.35, mid=0, high=0),
    'overcast': dict(lat=28.6, lon=-82.2, alt=40, pitch=16, bearing=200, fov=70, sunel=40, sunaz=150, low=0.9, depth=0.05, mid=0, high=0),
    'above': dict(lat=28.6, lon=-82.2, alt=6000, pitch=-18, bearing=120, fov=60, sunel=40, sunaz=150, low=0.45, depth=0.3, mid=0, high=0),
    'climb': dict(lat=-2, lon=-62, alt=20000, pitch=-30, bearing=90, fov=60, sunel=40, sunaz=150),
    'tower': dict(lat=28.6, lon=-81.9, alt=1500, pitch=8, bearing=60, fov=60, sunel=35, sunaz=150, low=0.5, depth=0.8, mid=0.1, high=0),
    'through': dict(lat=28.6, lon=-82.2, alt=1300, pitch=3, bearing=200, fov=60, sunel=40, sunaz=150, low=0.5, depth=0.35, mid=0, high=0),
}


def build():
    """gridlab.exe, with the objects cloudlab.py already made from the weather model."""
    exe = os.path.join(OUT, 'gridlab.exe')
    source = os.path.join(HERE, 'gridlab.cpp')
    os.makedirs(os.path.join(OUT, 'shaders'), exist_ok=True)
    sys.path.insert(0, os.path.dirname(HERE))
    import cloudlab
    newest = max(os.path.getmtime(source), os.path.getmtime(cloudlab.build()))
    if os.path.exists(exe) and os.path.getmtime(exe) > newest:
        return exe
    vswhere = os.path.join(os.environ['ProgramFiles(x86)'], 'Microsoft Visual Studio', 'Installer', 'vswhere.exe')
    vs = subprocess.check_output([vswhere, '-latest', '-products', '*', '-property', 'installationPath'], text=True).strip()
    src = os.path.join(ROOT, 'Source').replace(os.sep, '/')
    objects = [f for f in os.listdir(LAB) if f.endswith('.obj') and f not in ('cloudlab.obj',)]
    with open(os.path.join(OUT, 'build.rsp'), 'w') as f:
        f.write('\n'.join(['/nologo', '/std:c++20', '/EHsc', '/O2', '/MD', f'/I"{src}/WeatherCore/Public"', f'/I"{src}/TerrainCore/Public"',
                           f'/I"{src}/AstroCore/Public"', '/Fegridlab.exe', f'"{source}"'] + [f'"../{o}"' for o in objects]))
    with open(os.path.join(OUT, 'build.bat'), 'w') as f:
        f.write(f'@call "{vs}/VC/Auxiliary/Build/vcvars64.bat" >nul\n@cl @build.rsp\n')
    r = subprocess.run(['cmd', '/c', os.path.join(OUT, 'build.bat')], cwd=OUT, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stdout[-4000:])
    return exe


def old_shader():
    """CloudLab's marcher with the game's clouds, one jittered frame at a time like the engine's (8 patterns in turn)."""
    def read(*p):
        return open(os.path.join(ROOT, *p), encoding='utf-8', errors='replace').read()
    s = read('Tools', 'CloudLab', 'lab.hlsl')
    def put(a, b):
        nonlocal s
        assert s.count(a) == 1, a
        s = s.replace(a, b)
    put('@CLOUDS@', '\n'.join(read('Shaders', 'Public', f) for f in ('Clouds.ush', 'CloudLayer.ush', 'CloudVolume.ush')))
    put('float2 aa = frac(float2(frame * 0.7548777, frame * 0.5698403)) - 0.5;', 'float2 aa = 0.0;')
    put('5.588238 * (frame % 64)', '5.588238 * (frame % 8)')
    put('Target[pixel] = (frame == 0 ? 0.0 : Target[pixel]) + float4(result, 1.0);', 'Target[pixel] = float4(result, 1.0);')
    path = os.path.join(OUT, 'old.hlsl')
    open(path, 'w', encoding='utf-8').write(s)
    return path


def new_shader():
    """clouds.hlsl with the game's clouds in it."""
    # CLOUDLAB_GRID: another CloudGrid.ush than the game's.
    clouds = os.environ.get('CLOUDLAB_GRID') or next(p for p in (os.path.join(ROOT, 'Shaders', 'Private', 'CloudGrid.ush'), os.path.join(LAB, 'game_draft', 'CloudGrid.ush'))
                  if os.path.exists(p))
    s = open(os.path.join(HERE, 'clouds.hlsl'), encoding='utf-8').read()
    assert s.count('@CLOUDS@') == 1
    path = os.path.join(OUT, 'new.hlsl')
    # CLOUDLAB_CYCLONE="latitude,longitude,reach,eye" (degrees, km): a hurricane.
    storm = os.environ.get('CLOUDLAB_CYCLONE')
    lat, lon, reach, eye = (float(v) for v in storm.split(',')) if storm else (0.0, 0.0, 0.0, 0.0)
    lat, lon = math.radians(lat), math.radians(lon)
    s = s.replace('@CYCLONE@', 'float4(%.6f, %.6f, %.6f, %.3f)' % (reach * math.cos(lat) * math.cos(lon), reach * math.cos(lat) * math.sin(lon),
                                                                  reach * math.sin(lat), eye))
    open(path, 'w', encoding='utf-8').write(s.replace('@CLOUDS@', open(clouds, encoding='utf-8').read().replace('#pragma once', '')))
    return path


def render(view, options=None, old=False, shader=None):
    """(frames, height, width, 3) uint8 and the line of timings."""
    name, _, extra = view.partition(':')
    o = dict(width=960, height=540)
    o.update(VIEWS[name])
    o.update(options or {})
    o.update(p.split('=') for p in extra.split(',') if p)
    exe = build()
    raw = os.path.join(OUT, f'frames{os.getpid()}.rgb')
    shader = shader or (old_shader() if old else new_shader())
    r = subprocess.run([exe, shader, LAB, os.path.join(ROOT, 'Data'), 'out=' + raw, f'old={int(old)}'] + [f'{k}={v}' for k, v in o.items()],
                       capture_output=True, text=True)
    if r.returncode:
        sys.exit(f'{view}: {r.stdout}{r.stderr[:3000]}')
    data = np.fromfile(raw, np.uint8).reshape(-1, int(o['height']), int(o['width']), 3)
    os.remove(raw)
    return data, r.stdout.strip()


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--set', default='')
    a.add_argument('--sheet', default='')
    a.add_argument('--old', action='store_true')
    a.add_argument('views', nargs='+')
    args = a.parse_args()
    images = []
    for spec in args.views:
        head, _, extra = spec.partition(':')
        name, _, label = head.partition('/')
        frames, line = render(name + ':' + ','.join(x for x in (args.set, extra) if x), old=args.old or label.startswith('old'))
        print(f'{name}{label}: {line}', flush=True)
        image = Image.fromarray(frames[0])
        image.save(os.path.join(OUT, f'{name}{label}.png'))
        images.append(image)
    if args.sheet:
        w, h = images[0].size
        columns = 2 if len(images) > 1 else 1
        sheet = Image.new('RGB', (w * columns, h * ((len(images) + columns - 1) // columns)))
        for i, image in enumerate(images):
            sheet.paste(image, (i % columns * w, i // columns * h))
        sheet.save(os.path.join(OUT, args.sheet + '.png'))


if __name__ == '__main__':
    main()
