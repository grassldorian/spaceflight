# Models the fixed parts and exports them for the game.
#
#   blender -b --factory-startup -P Tools/Blender/build_parts.py -- [part ids] [--preview] [--draft]
#
# Writes Data/Raw/derived/Parts/SM_<id>.fbx (imported by Tools/Content/make_assets.py) and, with
# --preview, pictures in Intermediate/Parts. --draft: no export, quick shading.

import json
import os
import sys
import time

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))

import kit  # noqa: E402
import parts  # noqa: E402


def main():
    arguments = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    wanted = [a for a in arguments if not a.startswith('--')] or list(parts.PARTS)
    draft = '--draft' in arguments
    fbx_folder = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Parts')
    picture_folder = os.path.join(ROOT, 'Intermediate', 'Parts')
    os.makedirs(fbx_folder, exist_ok=True)
    os.makedirs(picture_folder, exist_ok=True)
    with open(os.path.join(ROOT, 'Data', 'Parts', 'core_parts.json'), encoding='utf-8') as f:
        swinging = {p['id']: p.get('engine', {}).get('gimbal', 0) > 0 for p in json.load(f)['parts']}
    for part_id in wanted:
        function, options = parts.PARTS[part_id]
        options = dict(options)
        views = options.pop('views', {'': ((1.0, -1.35, 0.35),)})
        if draft:
            options['rays'] = 10
        start = time.time()
        bpy.ops.wm.read_factory_settings(use_empty=True)
        model = function()
        if not swinging.get(part_id):
            for piece in model.pieces:
                if piece.swings:
                    piece.swings = False  # the engine is fixed: all in one model
        around = kit.surroundings(model)
        for suffix, piece in (('_gimbal', model.only(True)), ('', model.only(False))):  # what swings, by itself
            if not piece.pieces:
                continue
            name = part_id + suffix
            obj = kit.build(piece, 'SM_' + name, around=around, **{'inner': 0.55, **options})
            low = [min(c[i] for c in obj.bound_box) for i in range(3)]
            high = [max(c[i] for c in obj.bound_box) for i in range(3)]
            triangles = sum(len(p.vertices) - 2 for p in obj.data.polygons)
            print('PART %s: %d triangles, %d slots (%s), x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f, %.0f s' % (
                name, triangles, len(obj.data.materials), ' '.join(m.name for m in obj.data.materials), low[0], high[0], low[1], high[1], low[2], high[2],
                time.time() - start), flush=True)
            if not draft:
                kit.export(obj, os.path.join(fbx_folder, 'SM_%s.fbx' % name))
                with open(os.path.join(fbx_folder, 'SM_%s.txt' % name), 'w', encoding='utf-8') as f:
                    f.write(kit.fingerprint(obj) + chr(10))
        if '--preview' in arguments:
            for view, look in views.items():
                kit.preview(obj, os.path.join(picture_folder, part_id + view + '.png'), *look)


main()
