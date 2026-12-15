# Models the home planet's trees and exports them for the game.
#
#   blender -b --factory-startup -P Tools/Blender/build_trees.py -- [tree ids] [--preview] [--draft]
#
# For each kind in trees.TREES writes Data/Raw/derived/Trees/SM_Tree_<id>_L0..L3.fbx (three meshes,
# then the card: three crossed quads) and T_Tree_<id>_Card.png (the tree seen from the side and from
# above, its colour and shade under an even sky, alpha where it is). Imported by Tools/Content/make_assets.py.
# --preview: pictures in Intermediate/Trees. --draft: quick shading, no export.
# Needs Data/Raw/derived/Trees/T_TreeLeaves.png first: python Tools/Content/make_leaf_atlas.py

import os
import sys
import time

import bpy
import numpy as np
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))

import kit  # noqa: E402
import trees  # noqa: E402

kit.LOOKS.update(trees.LOOKS)
CARD = 512  # pixels of each view on the card
ATLAS = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Trees', 'T_TreeLeaves.png')  # Tools/Content/make_leaf_atlas.py


def foliage_object(foliage, name):
    """The leaf cards as one mesh: atlas uvs, the crown's normals, shade in vertex colour R."""
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(v) for v in foliage.v], [], [tuple(f) for f in foliage.faces])
    slots = list(dict.fromkeys(foliage.slots))
    for slot in slots:
        mesh.materials.append(bpy.data.materials.get(slot) or bpy.data.materials.new(slot))
    mesh.polygons.foreach_set('material_index', [slots.index(slot) for slot in foliage.slots])
    mesh.polygons.foreach_set('use_smooth', [True] * len(foliage.faces))
    layer = mesh.uv_layers.new(name='Metres')
    layer.data.foreach_set('uv', np.array([foliage.uv[i] for face in foliage.faces for i in face], dtype=np.float32).ravel())
    shade = np.zeros((len(foliage.v), 4), dtype=np.float32)
    shade[:, 0] = foliage.shade
    shade[:, 3] = 1.0
    attribute = mesh.color_attributes.new('Shade', 'FLOAT_COLOR', 'POINT')
    attribute.data.foreach_set('color', shade.ravel())
    mesh.color_attributes.active_color = attribute
    mesh.color_attributes.render_color_index = 0
    mesh.normals_split_custom_set_from_vertices([tuple(n) for n in foliage.n])
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def tree_object(model_id, level, detail, reach, rays):
    """The wood (kit.build: shade from the wood round it) and the leaves, joined."""
    function, _ = trees.TREES[model_id]
    wood, foliage = function(detail=detail)
    name = 'SM_Tree_%s_L%d' % (model_id, level)
    obj = kit.build(wood, name, reach=reach, rays=rays, inset=0.0, sharp=75.0)  # round trunks of 6-9 sides stay round
    leaves = foliage_object(foliage, name + '_leaves')
    bpy.ops.object.select_all(action='DESELECT')
    leaves.select_set(True)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.join()
    obj.name = obj.data.name = name
    return obj, foliage.count()


def leaf_materials():
    """The leaves in Blender as in the game: the atlas times the kind's colour, darker deeper in the crown."""
    image = bpy.data.images.load(ATLAS, check_existing=True)
    for name, (colour, _, rough) in trees.LOOKS.items():
        if not name.startswith('Leaf'):
            continue
        material = bpy.data.materials.get(name) or bpy.data.materials.new(name)
        material.use_nodes = True
        nodes, links = material.node_tree.nodes, material.node_tree.links
        nodes.clear()
        out = nodes.new('ShaderNodeOutputMaterial')
        shader = nodes.new('ShaderNodeBsdfPrincipled')
        texture = nodes.new('ShaderNodeTexImage')
        texture.image = image
        where = nodes.new('ShaderNodeUVMap')
        where.uv_map = 'Metres'
        links.new(where.outputs['UV'], texture.inputs['Vector'])
        shade = nodes.new('ShaderNodeVertexColor')
        shade.layer_name = 'Shade'
        split = nodes.new('ShaderNodeSeparateColor')
        links.new(shade.outputs['Color'], split.inputs['Color'])
        dim = nodes.new('ShaderNodeMath')
        dim.operation = 'MULTIPLY_ADD'
        links.new(split.outputs['Red'], dim.inputs[0])
        dim.inputs[1].default_value = 0.55
        dim.inputs[2].default_value = 0.45
        tint = nodes.new('ShaderNodeVectorMath')
        tint.operation = 'MULTIPLY'
        links.new(texture.outputs['Color'], tint.inputs[0])
        tint.inputs[1].default_value = colour
        scale = nodes.new('ShaderNodeVectorMath')
        scale.operation = 'SCALE'
        links.new(tint.outputs['Vector'], scale.inputs[0])
        links.new(dim.outputs['Value'], scale.inputs['Scale'])
        links.new(scale.outputs['Vector'], shader.inputs['Base Color'])
        links.new(texture.outputs['Alpha'], shader.inputs['Alpha'])
        # Seen from behind, a card keeps the crown's normal (as the game's material does).
        geometry = nodes.new('ShaderNodeNewGeometry')
        sign = nodes.new('ShaderNodeMath')
        sign.operation = 'MULTIPLY_ADD'
        links.new(geometry.outputs['Backfacing'], sign.inputs[0])
        sign.inputs[1].default_value = -2.0
        sign.inputs[2].default_value = 1.0
        turned = nodes.new('ShaderNodeVectorMath')
        turned.operation = 'SCALE'
        links.new(geometry.outputs['Normal'], turned.inputs[0])
        links.new(sign.outputs['Value'], turned.inputs['Scale'])
        links.new(turned.outputs['Vector'], shader.inputs['Normal'])
        shader.inputs['Roughness'].default_value = rough
        links.new(shader.outputs['BSDF'], out.inputs['Surface'])


def card_mesh(model_id, side, top):
    """Two vertical quads crossed, and one level with the crown, mapped onto the card's two views."""
    s, zc = side
    t, zt = top
    v, f, uv = [], [], []
    for a, b in (((-0.5 * s, 0.0), (0.5 * s, 0.0)), ((0.0, -0.5 * s), (0.0, 0.5 * s))):
        base = len(v)
        v += [(a[0], a[1], zc - 0.5 * s), (b[0], b[1], zc - 0.5 * s), (b[0], b[1], zc + 0.5 * s), (a[0], a[1], zc + 0.5 * s)]
        f.append((base, base + 1, base + 2, base + 3))
        uv.append([(0.0, 0.0), (0.5, 0.0), (0.5, 1.0), (0.0, 1.0)])
    base = len(v)
    v += [(-0.5 * t, -0.5 * t, zt), (0.5 * t, -0.5 * t, zt), (0.5 * t, 0.5 * t, zt), (-0.5 * t, 0.5 * t, zt)]
    f.append((base, base + 1, base + 2, base + 3))
    uv.append([(0.5, 0.0), (1.0, 0.0), (1.0, 1.0), (0.5, 1.0)])
    mesh = bpy.data.meshes.new('SM_Tree_%s_L3' % model_id)
    mesh.from_pydata(v, [], f)
    mesh.materials.append(bpy.data.materials.get('Card' + model_id) or bpy.data.materials.new('Card' + model_id))
    layer = mesh.uv_layers.new(name='Card')
    layer.data.foreach_set('uv', np.array([c for face in uv for c in face], dtype=np.float32).ravel())
    shade = mesh.color_attributes.new('Shade', 'FLOAT_COLOR', 'POINT')
    shade.data.foreach_set('color', np.ones(len(v) * 4, dtype=np.float32))  # lit in full: the picture has its own shade
    obj = bpy.data.objects.new(mesh.name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def render_card(obj, path, side, top):
    """The tree under an even white sky (so the picture holds its colour times how open each leaf is),
    from the side into the left half and from above into the right half."""
    scene = bpy.context.scene
    kit.use_cycles(scene, 64)
    kit.shade_materials([m for m in bpy.data.materials if m.name in kit.LOOKS and not m.name.startswith('Leaf') and not m.use_nodes])
    for o in [o for o in scene.objects if o.type in ('LIGHT', 'CAMERA')]:
        bpy.data.objects.remove(o)
    world = scene.world or bpy.data.worlds.new('World')
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes['Background'].inputs[0].default_value = (1.0, 1.0, 1.0, 1.0)
    world.node_tree.nodes['Background'].inputs[1].default_value = 1.0
    scene.view_settings.view_transform = 'Standard'
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA'
    scene.render.resolution_x = scene.render.resolution_y = CARD
    halves = []
    for name, (scale, height), location, rotation in (('side', side, (0.0, -200.0, side[1]), (np.pi / 2, 0.0, 0.0)),
                                                       ('top', top, (0.0, 0.0, 200.0), (0.0, 0.0, 0.0))):
        camera = bpy.data.objects.new('Camera', bpy.data.cameras.new('Camera'))
        camera.data.type = 'ORTHO'
        camera.data.ortho_scale = scale
        camera.data.clip_end = 1000.0
        camera.location = location
        camera.rotation_euler = rotation
        scene.collection.objects.link(camera)
        scene.camera = camera
        part = path + '.' + name + '.png'
        scene.render.filepath = part
        bpy.ops.render.render(write_still=True)
        halves.append(part)
        bpy.data.objects.remove(camera)
    images = [bpy.data.images.load(p) for p in halves]
    pixels = [np.array(i.pixels[:], dtype=np.float32).reshape(CARD, CARD, 4) for i in images]
    atlas = np.concatenate(pixels, axis=1)
    # Spread the colour of the leaves into the transparent texels round them, so that mipmaps don't
    # darken the edges.
    alpha = atlas[..., 3:4]  # PNGs hold straight (not premultiplied) colour
    colour = atlas[..., :3]
    filled = alpha[..., 0] > 0.02
    mean = colour[filled].mean(axis=0) if filled.any() else np.array([0.05, 0.08, 0.03])
    colour = np.where(filled[..., None], colour, mean)
    atlas = np.concatenate([np.clip(colour, 0.0, 1.0), alpha], axis=-1)
    out = bpy.data.images.new(os.path.basename(path), 2 * CARD, CARD, alpha=True)
    out.pixels = atlas.ravel()
    out.filepath_raw = path
    out.file_format = 'PNG'
    out.save()
    for p in halves:
        os.remove(p)


def main():
    arguments = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    wanted = [a for a in arguments if not a.startswith('--')] or list(trees.TREES)
    draft = '--draft' in arguments
    fbx_folder = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Trees')
    picture_folder = os.path.join(ROOT, 'Intermediate', 'Trees')
    os.makedirs(fbx_folder, exist_ok=True)
    os.makedirs(picture_folder, exist_ok=True)
    for model_id in wanted:
        function, reach = trees.TREES[model_id]
        start = time.time()
        bpy.ops.wm.read_factory_settings(use_empty=True)
        levels, cards = [], []
        for level, detail in enumerate(trees.DETAILS):
            obj, count = tree_object(model_id, level, detail, reach, 4 if draft else 24)
            levels.append(obj)
            cards.append(count)
        leaf_materials()
        full = levels[0]
        low = np.array([min(c[i] for c in full.bound_box) for i in range(3)])
        high = np.array([max(c[i] for c in full.bound_box) for i in range(3)])
        width = 2.0 * max(abs(low[0]), abs(high[0]), abs(low[1]), abs(high[1]))
        side = (1.04 * max(width, high[2] - low[2]), 0.5 * (low[2] + high[2]))
        top = (1.04 * width, high[2] * 0.68)
        counts = [sum(len(p.vertices) - 2 for p in o.data.polygons) for o in levels]
        print('TREE %s: %s triangles (%s leaf cards), x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f, %.0f s' % (
            model_id, counts, cards, low[0], high[0], low[1], high[1], low[2], high[2], time.time() - start), flush=True)
        if not draft:
            for o in levels[1:]:
                o.hide_render = True
            card_path = os.path.join(fbx_folder, 'T_Tree_%s_Card.png' % model_id)
            render_card(full, card_path, side, top)
            card = card_mesh(model_id, side, top)
            for k, o in enumerate(levels + [card]):
                kit.export(o, os.path.join(fbx_folder, 'SM_Tree_%s_L%d.fbx' % (model_id, k)))
            with open(os.path.join(fbx_folder, 'SM_Tree_%s.txt' % model_id), 'w', encoding='utf-8') as f:
                f.write(' '.join(kit.fingerprint(o) for o in levels) + ' %s %s' % (side, top) + chr(10))
            card.hide_render = True
            for o in levels[1:]:
                o.hide_render = False
        if '--preview' in arguments:
            for o in levels[1:]:
                o.hide_render = True
            kit.preview(full, os.path.join(picture_folder, model_id + '.png'), (1.0, -1.35, 0.3), samples=24)
            for k, o in enumerate(levels[1:], 1):
                full.hide_render = True
                for q in levels:
                    q.hide_render = q is not o
                o.location.x = 0.0
                kit.preview(o, os.path.join(picture_folder, '%s_L%d.png' % (model_id, k)), (1.0, -1.35, 0.3), samples=16)
            for q in levels:
                q.hide_render = False


main()
