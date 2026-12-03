# Prepares the ambientCG surface sets (CC0, see ThirdParty/ambientCG/NOTICE.md)
# for import: each set in Data/Raw/ambientcg/<Set>/files becomes three 1024 px
# textures in Data/Raw/derived/Surfaces/<Set>:
#
#   color.png    base colour (sRGB)
#   normal.png   tangent-space normal, DirectX convention (Unreal's)
#   orm.png      R ambient occlusion, G roughness, B metalness (linear)
#
# and stats.json records each set's mean linear luminance, which the materials
# use to turn a texture into brightness variation around a tint.
#
# Run with any Python that has Pillow:
#   python -I Tools/Content/make_textures.py
# then `Tools/ue.ps1 content` imports them into Content/PlanetSim/Surfaces.

import json
import os
import sys

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SOURCE = os.path.join(ROOT, 'Data', 'Raw', 'ambientcg')
OUTPUT = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Surfaces')
SIZE = 1024

SETS = ['Ground091', 'Rock030', 'Ground097', 'Rock029', 'Grass004', 'Ground054', 'Snow006',
        'MetalPlates017A', 'Metal009', 'Styrofoam004', 'Tiles140', 'Concrete034',
        'CorrugatedSteel005', 'PaintedMetal012', 'Asphalt031', 'Gravel043', 'Concrete031', 'MetalWalkway010', 'MetalPlates006', 'Bricks105']


def find(folder, suffix):
    for name in os.listdir(folder):
        if name.endswith(suffix):
            return os.path.join(folder, name)
    return None


def load(path, mode, fill=None):
    if path is None:
        return Image.new(mode, (SIZE, SIZE), fill)
    return Image.open(path).convert(mode).resize((SIZE, SIZE), Image.LANCZOS)


def mean_linear_luminance(image):
    """Average luminance of an sRGB image in linear light (what the shader sees)."""
    small = image.resize((64, 64), Image.BOX)
    total = 0.0
    for r, g, b in small.getdata():
        lin = [((c / 255.0 + 0.055) / 1.055) ** 2.4 if c > 10 else c / 255.0 / 12.92 for c in (r, g, b)]
        total += 0.2126 * lin[0] + 0.7152 * lin[1] + 0.0722 * lin[2]
    return total / (64 * 64)


def main():
    stats = {}
    for name in SETS:
        folder = os.path.join(SOURCE, name, 'files')
        if not os.path.isdir(folder):
            print('missing', folder)
            continue
        out = os.path.join(OUTPUT, name)
        os.makedirs(out, exist_ok=True)
        color = load(find(folder, '_Color.jpg'), 'RGB')
        color.save(os.path.join(out, 'color.png'))
        stats[name] = {'meanLuminance': round(mean_linear_luminance(color), 4)}
        load(find(folder, '_NormalDX.jpg'), 'RGB').save(os.path.join(out, 'normal.png'))
        ao = load(find(folder, '_AmbientOcclusion.jpg'), 'L', 255)
        roughness = load(find(folder, '_Roughness.jpg'), 'L', 128)
        metalness = load(find(folder, '_Metalness.jpg'), 'L', 0)
        Image.merge('RGB', (ao, roughness, metalness)).save(os.path.join(out, 'orm.png'))
        print('prepared', name, stats[name])
    with open(os.path.join(OUTPUT, 'stats.json'), 'w') as f:
        json.dump(stats, f, indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
