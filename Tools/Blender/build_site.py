# Models the launch site and exports it for the game.
#
#   blender -b --factory-startup -P Tools/Blender/build_site.py -- [model ids] [--preview] [--draft]
#
# Writes Data/Raw/derived/Site/SM_Site_<id>.fbx (imported by Tools/Content/make_assets.py) and, with
# --preview, pictures in Intermediate/Site. --draft: no export, quick shading.

import os
import sys
import time

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))

import kit  # noqa: E402
import launch_site  # noqa: E402  (not "site": Python has one)

kit.LOOKS.update(launch_site.LOOKS)


def main():
    arguments = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    wanted = [a for a in arguments if not a.startswith('--')] or list(launch_site.SITE)
    draft = '--draft' in arguments
    fbx_folder = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Site')
    picture_folder = os.path.join(ROOT, 'Intermediate', 'Site')
    os.makedirs(fbx_folder, exist_ok=True)
    os.makedirs(picture_folder, exist_ok=True)
    for model_id in wanted:
        function, options = launch_site.SITE[model_id]
        options = dict(options)
        views = options.pop('views', {'': ((1.0, -1.35, 0.55),)})
        options.setdefault('inset', 0.35)
        if draft:
            options['rays'] = 4
        start = time.time()
        bpy.ops.wm.read_factory_settings(use_empty=True)
        obj = kit.build(function(), 'SM_Site_' + model_id, **options)
        low = [min(c[i] for c in obj.bound_box) for i in range(3)]
        high = [max(c[i] for c in obj.bound_box) for i in range(3)]
        triangles = sum(len(p.vertices) - 2 for p in obj.data.polygons)
        print('MODEL %s: %d triangles, %d slots (%s), x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f, %.0f s' % (
            model_id, triangles, len(obj.data.materials), ' '.join(m.name for m in obj.data.materials), low[0], high[0], low[1], high[1], low[2], high[2],
            time.time() - start), flush=True)
        if not draft:
            kit.export(obj, os.path.join(fbx_folder, 'SM_Site_%s.fbx' % model_id))
            with open(os.path.join(fbx_folder, 'SM_Site_%s.txt' % model_id), 'w', encoding='utf-8') as f:
                f.write(kit.fingerprint(obj) + chr(10))
        if '--preview' in arguments:
            for view, look in views.items():
                kit.preview(obj, os.path.join(picture_folder, model_id + view + '.png'), *look, samples=24)


main()
