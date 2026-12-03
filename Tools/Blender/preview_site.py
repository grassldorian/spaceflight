# A picture of the whole launch site, put together as in Data/Sites/cape.json (quick shading).
#
#   blender -b --factory-startup -P Tools/Blender/preview_site.py -- [view ...]

import json
import math
import os
import sys

import bpy
from mathutils import Euler, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))

import kit  # noqa: E402
import launch_site  # noqa: E402

kit.LOOKS.update(launch_site.LOOKS)

VIEWS = {  # name: (camera, what it looks at, lens)
    'pad': ((190.0, -230.0, 70.0), (0.0, 0.0, 40.0), 40.0),
    'table': ((34.0, -40.0, 30.0), (0.0, 0.0, 15.0), 32.0),
    'trench': ((0.0, -150.0, 9.0), (0.0, 0.0, 14.0), 40.0),
    'far': ((420.0, -520.0, 160.0), (-60.0, 20.0, 20.0), 35.0),
    'center': ((-2050.0, -420.0, 120.0), (-2600.0, 60.0, 50.0), 35.0),
}


def main():
    wanted = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    with open(os.path.join(ROOT, 'Data', 'Sites', 'cape.json'), encoding='utf-8') as f:
        layout = json.load(f)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    meshes = {}

    def mesh(model):
        if model not in meshes:
            function, options = launch_site.SITE[model]
            options = dict(options, rays=12)
            options.pop('views', None)
            obj = kit.build(function(), 'SM_Site_' + model, **options)
            meshes[model] = obj.data
            bpy.data.objects.remove(obj)
        return meshes[model]

    def put(model, at, yaw=0.0):
        obj = bpy.data.objects.new(model, mesh(model))
        obj.location = (*at, 0.0)[:3]
        obj.rotation_euler = Euler((0.0, 0.0, math.radians(yaw)))
        bpy.context.collection.objects.link(obj)

    for item in layout['models']:
        put(item['model'], item['at'], item.get('yaw', 0.0))
    for row in layout['rows']:
        a, b = row['from'], row['to']
        length = math.hypot(b[0] - a[0], b[1] - a[1])
        for i in range(int(length / row['spacing'])):
            t = i * row['spacing'] / length
            put(row['model'], (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t), row.get('yaw', math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))))
    # A tower for a 60 m vessel, its arms, the vessel as a plain cylinder.
    x, y, z = layout['tower']['at']
    put('TowerBase', (x, y, z))
    storeys = 8
    for i in range(storeys):
        put('TowerStorey', (x, y, z + i * 8.0))
    put('TowerTop', (x, y, z + storeys * 8.0), 180.0)
    front = x + launch_site.TOWER_HALF
    put('CrewArm', (front, 0.0, 70.0))
    put('CrewArmEnd', (-1.85, 0.0, 70.0))
    for h in (36.0, 56.0):
        put('UmbilicalArm', (front, 0.0, h))
        put('UmbilicalEnd', (-1.85, 0.0, h))
    for i in range(4):
        a = math.radians(45.0 + 90.0 * i)
        for model in ('HoldDown', 'HoldDownBase'):
            put(model, (3.05 * math.cos(a), 3.05 * math.sin(a), 14.1), math.degrees(a) + 180.0)
    bpy.ops.mesh.primitive_cylinder_add(radius=1.85, depth=58.0, location=(0.0, 0.0, 46.0), vertices=48)
    bpy.context.object.data.materials.append(bpy.data.materials.get('White'))
    bpy.ops.mesh.primitive_plane_add(size=12000.0)
    ground = bpy.data.materials.new('Ground')
    ground.use_nodes = True
    ground.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.1, 0.13, 0.05, 1.0)
    ground.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value = 0.95
    bpy.context.object.data.materials.append(ground)
    kit.shade_materials([m for m in bpy.data.materials if m.name in kit.LOOKS])
    scene = bpy.context.scene
    kit.use_cycles(scene, 32)
    sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
    sun.data.energy = 4.0
    sun.data.angle = 0.01
    sun.rotation_euler = Euler((math.radians(48.0), math.radians(8.0), math.radians(55.0)))
    scene.collection.objects.link(sun)
    world = bpy.data.worlds.new('World')
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes['Background'].inputs[0].default_value = (0.42, 0.58, 0.85, 1.0)
    world.node_tree.nodes['Background'].inputs[1].default_value = 0.8
    scene.view_settings.view_transform = 'AgX'
    camera = bpy.data.objects.new('Camera', bpy.data.cameras.new('Camera'))
    camera.data.clip_end = 20000.0
    scene.collection.objects.link(camera)
    scene.camera = camera
    folder = os.path.join(ROOT, 'Intermediate', 'Site')
    for name, (place, focus, lens) in VIEWS.items():
        if wanted and name not in wanted:
            continue
        camera.location = place
        camera.data.lens = lens
        camera.rotation_euler = (Vector(focus) - Vector(place)).to_track_quat('-Z', 'Y').to_euler()
        scene.render.resolution_x, scene.render.resolution_y = 1600, 900
        scene.render.filepath = os.path.join(folder, '_view_%s.png' % name)
        bpy.ops.render.render(write_still=True)
        print('VIEW', name, flush=True)


main()
