# Draws the game's cloud shader outside Unreal (see cloudlab.cpp), for shaping clouds in
# seconds instead of one 10-20 minute shader compile per try.
#
#   python -I Tools/CloudLab/cloudlab.py [--clouds file.ush] [--noise folder] view[:name=value,...] ...
#
# Views are below; name=value overrides any of cloudlab.cpp's options (or a whole run with
# --set name=value). Pictures go to Intermediate/CloudLab/<tag><view>.png.

import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(ROOT, 'Intermediate', 'CloudLab')
NOISE = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Noise')

VIEWS = {
    'ground': dict(alt=40, pitch=12, bearing=120, fov=70),
    'cumulus': dict(alt=1500, pitch=2, bearing=120, fov=60),
    'above': dict(alt=6000, pitch=-18, bearing=120, fov=60),
    'air': dict(alt=12000, pitch=-35, bearing=120, fov=50),
    'orbit': dict(alt=250000, pitch=-50, bearing=60, fov=50, trace=300),
    'limb': dict(alt=250000, pitch=-20, bearing=60, fov=60, trace=300),
    'sunset': dict(alt=200000, pitch=-28, bearing=250, fov=60, trace=300, sunel=4, sunaz=250),
    'globe': dict(alt=2500000, pitch=-90, bearing=0, fov=75, trace=3000, distmax=20, emptystep=1),
    'storm': dict(alt=9000, pitch=-4, bearing=120, fov=70),
    'aurora': dict(lat=66, lon=-18, alt=200, pitch=22, bearing=10, fov=75, sunel=-35, sunaz=200, u0=0.5),
    'auroraorbit': dict(lat=54, lon=-40, alt=400000, pitch=-16, bearing=20, fov=60, sunel=-45, sunaz=200, u0=0.5),
    # lat and lon: from the centre of the strongest tropical cyclone
    'hurricane': dict(cyclone=1, lat=-6.5, lon=0, alt=700000, pitch=-45, bearing=0, fov=50, trace=1500, sunel=40, sunaz=70),
    'eye': dict(cyclone=1, lat=-1.6, lon=0, alt=120000, pitch=-32, bearing=0, fov=55, trace=600, sunel=40, sunaz=70),
    'plume': dict(u0=0.3, u2=8, exposure=0.7),
    'cirrus': dict(alt=40, pitch=40, bearing=200, fov=80),
}

# The cloud layer (--lab layer.hlsl, CloudLayer.ush) on the home planet, at 1/5 scale.
HOME = dict(radius=1274.2, frames=4)
LAYER_VIEWS = {
    'low': dict(lat=-2, lon=-62, alt=150000, pitch=-40, bearing=90, fov=60, sunel=40, sunaz=150),   # low orbit, horizon (reference 1)
    'nadir': dict(lat=-2, lon=-62, alt=150000, pitch=-80, bearing=90, fov=60, sunel=40, sunaz=150),
    'high': dict(lat=-25, lon=0, alt=900000, pitch=-62, bearing=0, fov=55, sunel=30, sunaz=250),   # higher up (reference 2)
    'terminator': dict(lat=-25, lon=0, alt=900000, pitch=-62, bearing=0, fov=55, sunel=6, sunaz=260),
    'dusk': dict(lat=-2, lon=-62, alt=150000, pitch=-36, bearing=250, fov=60, sunel=6, sunaz=250),
    'globe': dict(lat=-10, lon=-30, alt=4000000, pitch=-90, bearing=0, fov=40, sunel=50, sunaz=200),
    'climb': dict(lat=28.6, lon=-80.6, alt=30000, pitch=-10, bearing=90, fov=60, sunel=35, sunaz=150),
    'storms': dict(cyclone=1, lat=-6, lon=0, alt=500000, pitch=-45, bearing=0, fov=55, sunel=40, sunaz=70),
    # The volumetric clouds on the same field (--lab lab.hlsl with CloudVolume.ush after CloudLayer.ush).
    'vground': dict(lat=-2, lon=-62, alt=40, pitch=12, bearing=120, fov=70, sunel=40, sunaz=150),
    'vabove': dict(lat=-2, lon=-62, alt=6000, pitch=-18, bearing=120, fov=60, sunel=40, sunaz=150),
    'vclimb': dict(lat=-2, lon=-62, alt=30000, pitch=-40, bearing=90, fov=60, sunel=40, sunaz=150, trace=200),
}
for k, v in LAYER_VIEWS.items():
    VIEWS['home' + k] = dict(HOME, **v)


def untile(path, tiles_x, tiles_y, n):
    image = np.asarray(Image.open(path).convert('RGBA'))
    z = [image[(k // tiles_x) * n:(k // tiles_x + 1) * n, (k % tiles_x) * n:(k % tiles_x + 1) * n] for k in range(n)]
    return np.stack(z)  # z, y, x, channel


def ground_map(path):
    """The home planet's colour faces as one equirectangular map (4096 x 2048 RGBA8, sRGB), for the layer views."""
    faces = [os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Earth', f'color_f{i}.png') for i in range(6)]
    if not all(os.path.exists(f) for f in faces):
        return
    if os.path.exists(path) and os.path.getmtime(path) > max(os.path.getmtime(f) for f in faces):
        return
    Image.MAX_IMAGE_PIXELS = None
    w, h = 4096, 2048
    lon = ((np.arange(w) + 0.5) / w * 2 - 1) * np.pi
    lat = (0.5 - (np.arange(h) + 0.5) / h) * np.pi
    lon, lat = np.meshgrid(lon, lat)
    d = np.stack([np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat)], -1)
    # TerrainCore/CubeSphere.cpp: normal, axisU, axisV of each face.
    axes = [((1, 0, 0), (0, 1, 0), (0, 0, 1)), ((-1, 0, 0), (0, -1, 0), (0, 0, 1)), ((0, 1, 0), (-1, 0, 0), (0, 0, 1)),
            ((0, -1, 0), (1, 0, 0), (0, 0, 1)), ((0, 0, 1), (0, 1, 0), (-1, 0, 0)), ((0, 0, -1), (0, 1, 0), (1, 0, 0))]
    a = np.abs(d)
    face = np.where((a[..., 0] >= a[..., 1]) & (a[..., 0] >= a[..., 2]), np.where(d[..., 0] >= 0, 0, 1),
                    np.where(a[..., 1] >= a[..., 2], np.where(d[..., 1] >= 0, 2, 3), np.where(d[..., 2] >= 0, 4, 5)))
    out = np.zeros((h, w, 4), np.uint8)
    out[..., 3] = 255
    for i, (n, u, v) in enumerate(axes):
        m = face == i
        if not m.any():
            continue
        im = Image.open(faces[i]).convert('RGB')
        im = im.reduce(max(1, im.size[0] // 2048))
        img = np.asarray(im)
        size = img.shape[0]
        dm = d[m]
        along = dm @ np.array(n, float)
        fu = np.arctan(dm @ np.array(u, float) / along) / (np.pi / 4)
        fv = np.arctan(dm @ np.array(v, float) / along) / (np.pi / 4)
        x = np.clip(((fu + 1) * 0.5 * size).astype(int), 0, size - 1)
        y = np.clip(((1 - fv) * 0.5 * size).astype(int), 0, size - 1)
        out[..., :3][m] = img[y, x]
    out.tofile(path)


def build():
    exe = os.path.join(OUT, 'cloudlab.exe')
    source = os.path.join(HERE, 'cloudlab.cpp')
    vswhere = os.path.join(os.environ['ProgramFiles(x86)'], 'Microsoft Visual Studio', 'Installer', 'vswhere.exe')
    vs = subprocess.check_output([vswhere, '-latest', '-products', '*', '-property', 'installationPath'], text=True).strip()
    src = os.path.join(ROOT, 'Source').replace(os.sep, '/')
    files = [os.path.join(src, module, 'Private', folder, f).replace(os.sep, '/')
             for module, folder in (('WeatherCore', 'Weather'), ('TerrainCore', 'Terrain'), ('AstroCore', 'Astro'))
             for f in os.listdir(os.path.join(src, module, 'Private', folder)) if f.endswith('.cpp')]
    if os.path.exists(exe) and os.path.getmtime(exe) > max(os.path.getmtime(f) for f in files + [source]):
        return exe
    with open(os.path.join(OUT, 'build.rsp'), 'w') as f:
        f.write('\n'.join(['/nologo', '/std:c++20', '/EHsc', '/O2', '/MD', '/MP', f'/I"{src}/WeatherCore/Public"',
                           f'/I"{src}/TerrainCore/Public"', f'/I"{src}/AstroCore/Public"',
                           '/Fecloudlab.exe', f'"{source}"'] + [f'"{x}"' for x in files]))
    bat = os.path.join(OUT, 'build.bat')
    with open(bat, 'w') as f:
        f.write(f'@call "{vs}/VC/Auxiliary/Build/vcvars64.bat" >nul\n@cl @build.rsp\n')
    r = subprocess.run(['cmd', '/c', bat], cwd=OUT, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stdout[-4000:])
    return exe


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--clouds', default=os.path.join(ROOT, 'Shaders', 'Public', 'Clouds.ush'))
    a.add_argument('--noise', default=NOISE)
    a.add_argument('--lab', default='lab.hlsl', help='aurora.hlsl for the aurora, plume.hlsl for engine flames')
    a.add_argument('--tag', default='')
    a.add_argument('--set', default='')
    a.add_argument('--sheet', default='')
    a.add_argument('views', nargs='+')
    args = a.parse_args()
    os.makedirs(OUT, exist_ok=True)
    exe = build()
    untile(os.path.join(args.noise, 'cloud_shape.png'), 16, 8, 128).tofile(os.path.join(OUT, 'shape.raw'))
    detail = os.path.join(args.noise, 'cloud_detail.png')
    size = Image.open(detail).size
    n = {256: 32, 512: 64, 1024: 64}[size[0]]
    untile(detail, size[0] // n, size[1] // n, n).tofile(os.path.join(OUT, 'detail.raw'))
    patterns = os.path.join(args.noise, 'cloud_patterns.png')
    if os.path.exists(patterns):
        untile(patterns, 16, 8, 128).tofile(os.path.join(OUT, 'patterns.raw'))
    if any(v.startswith('home') for v in args.views):
        ground_map(os.path.join(OUT, 'ground.raw'))
    pictures = []
    for spec in args.views:
        view, _, extra = spec.partition(':')
        name, _, label = view.partition('/')
        options = dict(VIEWS[name])
        for pair in [p for p in (args.set + ',' + extra).split(',') if p]:
            k, v = pair.split('=')
            options[k] = v
        bmp = os.path.join(OUT, 'out.bmp')
        r = subprocess.run([exe, args.clouds, os.path.join(HERE, args.lab), OUT, os.path.join(ROOT, 'Data'), 'out=' + bmp] +
                           [f'{k}={v}' for k, v in options.items()], capture_output=True, text=True)
        print(f'{args.tag}{name}{label}: {r.stdout.strip()}{r.stderr.strip()[:3000]}', flush=True)
        if r.returncode:
            return 1
        png = os.path.join(OUT, f'{args.tag}{name}{label}.png')
        Image.open(bmp).save(png)
        pictures.append(png)
    if args.sheet:
        images = [Image.open(p) for p in pictures]
        w, h = images[0].size
        columns = 2 if len(images) > 1 else 1
        rows = (len(images) + columns - 1) // columns
        sheet = Image.new('RGB', (w * columns, h * rows))
        for i, im in enumerate(images):
            sheet.paste(im, (i % columns * w, i // columns * h))
        sheet.save(os.path.join(OUT, args.sheet + '.png'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
