# Generates PlanetSim's material assets in Content/PlanetSim/Materials.
#
# Run through the editor (no window):
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 content
#
# Every asset is rebuilt from scratch, so this script is the source of truth:
# change it and rerun rather than editing the materials by hand. The game code
# loads these by path and falls back to engine materials when they're missing.
#
#   M_Part               lit, opaque spacecraft surface: a CC0 texture set (BaseMap,
#                        NormalMap, OrmMap) tiling in metres over the part's UVs,
#                        turned into brightness variation around the part's Color;
#                        procedural panel seams; Char (0..1) blackens it with soot
#                        and heat; Emissive is the heat glow. Parts/MI_Part_<Finish>
#                        set the textures and tuning for paint, foam, metal,
#                        ablator, tiles and concrete
#   M_FxMesh             additive, unlit: plumes, plasma sheath, vapour cone.
#                        Emissive = vertex colour x vertex alpha x Intensity, shaped
#                        between "bright where facing the camera" and "rim glow" by RimMix
#   M_ParticleAdditive   additive sprites (fire, sparks, glow) for instanced quads:
#                        per-instance custom data 0-2 = colour, 3 = brightness
#   M_ParticleTranslucent  translucent sprites (smoke, steam): custom data 0-2 = colour, 3 = opacity, 4 = seed
#   M_Terrain            lit planet surface: ColorMap (face texture, alpha = water on
#                        Earth), Tint, WaterAmount, LandRoughness;
#                        ReliefMap (normal deviations, see make_tiles.py) for relief
#                        from afar; triplanar ground and rock detail (GroundColor/
#                        Normal, RockColor/Normal) by slope, fading with distance;
#                        snow above SnowLine (on Earth where the colour map is snow-white),
#                        rock strata and scree on Earth; the sea, with waves from the wind (Waves)
#   M_Clouds             lit translucent far cloud shell (seen from beyond ~2000 km):
#                        WeatherMap (WeatherCore map A, set at run time), Opacity, Fade
#   M_VolumetricClouds   Earth's volumetric cloud layer (volume domain, for the
#                        VolumetricCloud component): Shaders/Public/Clouds.ush reads
#                        WeatherA/WeatherB (WeatherCore maps, set at run time) and the
#                        baked noise volumes; Earth's centre and axes come from
#                        MPC_PlanetSim
#   MPC_PlanetSim        EarthCentre, EarthAxisX/Y/Z (world), EarthRadiusKm, CloudTime
#   M_MilkyWay           the Milky Way on a sphere behind the stars
#   M_Sky                additive star and planet points: vertex colour x UV1.x
#                        (brightness) x Intensity, soft round falloff over UV0
#   M_Plume              ray-marched engine plume (Shaders/Public/Plume.ush) inside a capped cone (local +X
#                        downstream, cm): flame body, hot core, shock diamonds and
#                        Mach disks, turbulence. Parameters set per engine by
#                        UVesselFxComponent (names match the FPlumeShape fields)
#   M_Plasma             ray-marched reentry plasma inside a capped cylinder: the
#                        glowing shock layer, flame tongues off the shoulder and a
#                        streaky wake
#   M_Vapor              lit translucent condensation collar, eroded by noise
#
# Planet textures are imported from Data/Raw/derived (made by
# Tools/Terrain/make_tiles.py) into Content/PlanetSim/Bodies/<Body>, and the
# ambientCG surface sets (Tools/Content/make_textures.py) into
# Content/PlanetSim/Surfaces/<Set>. When those folders are missing (no raw
# downloads) the existing textures are kept.

import hashlib
import json
import os
import time

import unreal

FOLDER = '/Game/PlanetSim/Materials'
mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(message):
    unreal.log('PlanetSimAssets: ' + message)


def new_material(name):
    path = FOLDER + '/' + name
    for _ in range(10):  # a virus scanner or git can hold the file for a moment
        if not assets.does_asset_exist(path) or assets.delete_asset(path):
            break
        time.sleep(2.0)
    material = tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        raise RuntimeError('could not create ' + path)
    return material, path


def emptied_material(name):
    """An existing material without its nodes, so that what refers to it keeps doing so (or a new one)."""
    path = FOLDER + '/' + name
    material = assets.load_asset(path) if assets.does_asset_exist(path) else None
    if material is None:
        return new_material(name)
    mel.delete_all_material_expressions(material)
    return material, path


def node(material, cls, x, y, **properties):
    expression = mel.create_material_expression(material, cls, x, y)
    for key, value in properties.items():
        expression.set_editor_property(key, value)
    return expression


def link(a, a_out, b, b_in):
    if not mel.connect_material_expressions(a, a_out, b, b_in):
        raise RuntimeError('could not connect %s.%s -> %s.%s' % (a.get_name(), a_out, b.get_name(), b_in))


def to_property(expression, output, prop):
    if not mel.connect_material_property(expression, output, prop):
        raise RuntimeError('could not connect %s.%s to %s' % (expression.get_name(), output, prop))


def finish(material, path):
    mel.recompile_material(material)
    assets.save_asset(path, only_if_is_dirty=False)
    log('saved ' + path)


def scalar(material, name, value, x, y):
    return node(material, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def vector(material, name, value, x, y):
    return node(material, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=value)


def multiply(material, a, a_out, b, b_out, x, y):
    m = node(material, unreal.MaterialExpressionMultiply, x, y)
    link(a, a_out, m, 'A')
    link(b, b_out, m, 'B')
    return m


def make_fx_mesh():
    material, path = new_material('M_FxMesh')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -900, -200)
    intensity = scalar(material, 'Intensity', 1.0, -900, 0)
    rim_mix = scalar(material, 'RimMix', 0.0, -900, 300)
    exponent = scalar(material, 'FresnelExponent', 2.0, -1200, 150)
    fresnel = node(material, unreal.MaterialExpressionFresnel, -900, 150)
    link(exponent, '', fresnel, 'ExponentIn')
    facing = node(material, unreal.MaterialExpressionOneMinus, -700, 100)
    link(fresnel, '', facing, '')
    shape = node(material, unreal.MaterialExpressionLinearInterpolate, -500, 150)
    link(facing, '', shape, 'A')
    link(fresnel, '', shape, 'B')
    link(rim_mix, '', shape, 'Alpha')
    rgb_alpha = multiply(material, vertex, '', vertex, 'A', -600, -200)
    lit = multiply(material, rgb_alpha, '', intensity, '', -400, -100)
    emissive = multiply(material, lit, '', shape, '', -200, 0)
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


def sprite_falloff(material, power, x, y):
    """Soft round sprite: (1 - 2 * distance(uv, centre)) ^ power, clamped."""
    uv = node(material, unreal.MaterialExpressionTextureCoordinate, x - 600, y)
    centre = node(material, unreal.MaterialExpressionConstant2Vector, x - 600, y + 120, r=0.5, g=0.5)
    distance = node(material, unreal.MaterialExpressionDistance, x - 400, y)
    link(uv, '', distance, 'A')
    link(centre, '', distance, 'B')
    two = node(material, unreal.MaterialExpressionConstant, x - 400, y + 120, r=2.0)
    scaled = multiply(material, distance, '', two, '', x - 250, y)
    inverted = node(material, unreal.MaterialExpressionOneMinus, x - 120, y)
    link(scaled, '', inverted, '')
    clamped = node(material, unreal.MaterialExpressionSaturate, x, y)
    link(inverted, '', clamped, '')
    shaped = node(material, unreal.MaterialExpressionPower, x + 120, y, const_exponent=power)
    link(clamped, '', shaped, 'Base')
    return shaped


def instance_color(material, x, y):
    channels = [node(material, unreal.MaterialExpressionPerInstanceCustomData, x, y + 120 * i, data_index=i, const_default_value=1.0)
                for i in range(4)]
    rg = node(material, unreal.MaterialExpressionAppendVector, x + 200, y)
    link(channels[0], '', rg, 'A')
    link(channels[1], '', rg, 'B')
    rgb = node(material, unreal.MaterialExpressionAppendVector, x + 350, y)
    link(rg, '', rgb, 'A')
    link(channels[2], '', rgb, 'B')
    return rgb, channels[3]


def make_particle_additive():
    material, path = new_material('M_ParticleAdditive')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    rgb, brightness = instance_color(material, -1000, -300)
    falloff = sprite_falloff(material, 1.6, -400, 300)
    lit = multiply(material, rgb, '', brightness, '', -400, -200)
    emissive = multiply(material, lit, '', falloff, '', -150, 0)
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


SMOKE_HLSL = r"""
struct SmokeLib
{
    float Hash(float3 p)
    {
        p = frac(p * 0.3183099 + 0.1);
        p *= 17.0;
        return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
    }
    float Noise(float3 x)
    {
        float3 i = floor(x);
        float3 f = frac(x);
        f = f * f * (3.0 - 2.0 * f);
        float a = lerp(Hash(i), Hash(i + float3(1, 0, 0)), f.x);
        float b = lerp(Hash(i + float3(0, 1, 0)), Hash(i + float3(1, 1, 0)), f.x);
        float c = lerp(Hash(i + float3(0, 0, 1)), Hash(i + float3(1, 0, 1)), f.x);
        float d = lerp(Hash(i + float3(0, 1, 1)), Hash(i + float3(1, 1, 1)), f.x);
        return lerp(lerp(a, b, f.y), lerp(c, d, f.y), f.z);
    }
};
SmokeLib L;
// The sprite plane spans +-50 cm in local X and Y; local +Z faces the camera.
float2 uv = Local.xy / 50.0;
float d2 = dot(uv, uv);
if (d2 >= 1.0) return float4(0, 0, 0, 0);
float angle = Random * 6.2831853;
float2 ru = float2(cos(angle) * uv.x - sin(angle) * uv.y, sin(angle) * uv.x + cos(angle) * uv.y);
float3 nq = float3(ru * 2.0, Random * 37.0 + fmod(Time, 600.0) * 0.04);
float n = 0.55 * L.Noise(nq) + 0.3 * L.Noise(nq * 2.1 + 3.7) + 0.15 * L.Noise(nq * 4.3 + 9.1);
// A billowy puff: noise eats into a soft round edge.
float shape = saturate((1.0 - sqrt(d2)) * 2.2 - (1.0 - n) * 1.1);
// Light it like a lumpy sphere: wrapped diffuse from the sun, a little sky light.
float3 normal = normalize(float3(uv * 0.85 + (n - 0.5) * 0.5, sqrt(1.0 - d2) + 0.15));
float3 sun = normalize(LightDir);
float diffuse = saturate(dot(normal, sun) * 0.6 + 0.4);
// What is between the viewer and the Sun glows through, thin parts most.
float through = pow(saturate(-sun.z), 5.0) * (1.0 - 0.6 * shape);
float3 light = LightColor / 3.14159 * (0.22 + 0.9 * diffuse + 2.4 * through) + 0.75 * Sky + 0.02;
// The flames light what comes off them (candelas; less and less of it through the thick of the cloud).
float3 toGlow = (World - GlowPlace) * 0.01;
light += GlowColor / (3.14159 * (dot(toGlow, toGlow) + 60.0)) * (0.5 + 0.5 * n);
// The softness where it meets something: 4 m for clouds, less for what is smaller.
float size = 100.0 * length(ddx(World)) / max(length(ddx(Local)), 1e-6);
Fade = clamp(0.6 * size, 5.0, 400.0);
return float4(light, shape);
"""


def make_particle_translucent():
    material, path = new_material('M_ParticleTranslucent')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    rgb, opacity = instance_color(material, -1400, -300)
    world = node(material, unreal.MaterialExpressionWorldPosition, -1400, 300)
    light_world = node(material, unreal.MaterialExpressionAtmosphericLightVector, -1400, 450)
    light_local = node(material, unreal.MaterialExpressionTransform, -1150, 450,
                       transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                       transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    link_input(light_world, '', light_local, ['', 'Input'])
    inputs = [('Local', to_local(material, world, -1150, 300, unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE), ''),
              ('World', world, ''), ('GlowPlace', vector(material, 'GlowPlace', unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -1400, 950), ''),
              ('GlowColor', vector(material, 'GlowColor', unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -1400, 1100), ''),
              ('LightDir', light_local, ''),
              ('LightColor', node(material, unreal.MaterialExpressionAtmosphericLightColor, -1400, 600), ''),
              ('Sky', node(material, unreal.MaterialExpressionSkyAtmosphereDistantLightScatteredLuminance, -1400, 1250), ''),
              ('Random', node(material, unreal.MaterialExpressionPerInstanceCustomData, -1400, 700, data_index=4), ''),
              ('Time', node(material, unreal.MaterialExpressionTime, -1400, 800), '')]
    smoke = custom_node(material, SMOKE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -800, 400, 'Lit smoke puff')
    softness = unreal.CustomOutput()
    softness.set_editor_property('output_name', 'Fade')
    softness.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    smoke.set_editor_property('additional_outputs', [softness])
    light = node(material, unreal.MaterialExpressionComponentMask, -550, 300, r=True, g=True, b=True, a=False)
    link(smoke, '', light, '')
    shape = node(material, unreal.MaterialExpressionComponentMask, -550, 450, r=False, g=False, b=False, a=True)
    link(smoke, '', shape, '')
    emissive = multiply(material, rgb, '', light, '', -350, -100)
    alpha = multiply(material, opacity, '', shape, '', -350, 300)
    fade = node(material, unreal.MaterialExpressionDepthFade, -200, 300, fade_distance_default=400.0)
    link_input(alpha, '', fade, ['Opacity', 'InOpacity'])
    link_input(smoke, 'Fade', fade, ['FadeDistance', 'Fade Distance'])
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(fade, '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


BODIES = '/Game/PlanetSim/Bodies'
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
# What each texture was last imported from (a hash of the file and the settings). An import
# rewrites the asset's bytes even when nothing changed, so unchanged ones are skipped: git
# would store another copy of every texture otherwise. Delete an entry to force an import.
IMPORTS_FILE = os.path.join(PROJECT, 'Tools', 'Content', 'imports.json')


def save_imports(imports):
    # Windows now and then refuses to open a file for writing for a moment (Errno 22): try again.
    text = json.dumps(imports, indent=1, sort_keys=True) + '\n'
    for attempt in range(20):
        try:
            with open(IMPORTS_FILE, 'w', encoding='utf-8', newline='\n') as f:
                f.write(text)
            return
        except OSError:
            if attempt == 19:
                raise
            time.sleep(0.5)


def import_texture(source, folder, name, srgb, compression, wrap=False, lod_group=unreal.TextureGroup.TEXTUREGROUP_WORLD):
    """Imports source as folder/name. Returns whether the asset was written."""
    path = folder + '/' + name
    if not os.path.exists(source):
        log('no %s, keeping %s' % (source, path))
        return False
    with open(source, 'rb') as f:
        key = '%s %s %s %s %s' % (hashlib.md5(f.read()).hexdigest(), 'srgb' if srgb else 'linear', compression.name,
                                  'wrap' if wrap else 'clamp', lod_group.name)
    imports = {}
    if os.path.exists(IMPORTS_FILE):
        with open(IMPORTS_FILE, encoding='utf-8') as f:
            imports = json.load(f)
    if imports.get(path) == key and assets.does_asset_exist(path):
        return False
    if not assets.does_directory_exist(folder):
        assets.make_directory(folder)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', source)
    task.set_editor_property('destination_path', folder)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', False)
    tools.import_asset_tasks([task])
    texture = assets.load_asset(path)
    if texture is None:
        raise RuntimeError('could not import ' + source)
    texture.set_editor_property('srgb', srgb)
    texture.set_editor_property('compression_settings', compression)
    address = unreal.TextureAddress.TA_WRAP if wrap else unreal.TextureAddress.TA_CLAMP
    texture.set_editor_property('address_x', address)
    texture.set_editor_property('address_y', address)
    texture.set_editor_property('lod_group', lod_group)
    assets.save_asset(path, only_if_is_dirty=False)
    imports[path] = key
    save_imports(imports)
    log('imported ' + path)
    return True


def import_planet_textures():
    derived = os.path.join(PROJECT, 'Data', 'Raw', 'derived')
    for body in ('Moon', 'Earth', 'Mars', 'Venus', 'Jupiter', 'Saturn', 'Neptune'):
        for face in range(6):
            import_texture(os.path.join(derived, body, 'color_f%d.png' % face), BODIES + '/' + body, 'T_%s_Color_F%d' % (body, face),
                           True, unreal.TextureCompressionSettings.TC_BC7 if body == 'Earth' else unreal.TextureCompressionSettings.TC_DEFAULT)
    for body in ('Moon', 'Earth', 'Mars'):
        for face in range(6):
            import_texture(os.path.join(derived, body, 'normal_f%d.png' % face), BODIES + '/' + body, 'T_%s_Relief_F%d' % (body, face),
                           False, unreal.TextureCompressionSettings.TC_BC7)
    for face in range(6):
        import_texture(os.path.join(derived, 'Earth', 'lights_f%d.png' % face), BODIES + '/Earth', 'T_Earth_Lights_F%d' % face,
                       False, unreal.TextureCompressionSettings.TC_ALPHA)
    for face in range(6):
        # Tree cover, warmth, moisture, sand (Tools/PlanetGen/make_planet.py surface): which ground textures where.
        import_texture(os.path.join(derived, 'Earth', 'surface_f%d.png' % face), BODIES + '/Earth', 'T_Earth_Surface_F%d' % face,
                       False, unreal.TextureCompressionSettings.TC_BC7)


SURFACES = '/Game/PlanetSim/Surfaces'
SURFACE_SETS = ['Ground091', 'Rock030', 'Ground097', 'Rock029', 'Grass004', 'Ground054', 'Snow006',
                'MetalPlates017A', 'Metal009', 'Styrofoam004', 'Tiles140', 'Concrete034',
                'CorrugatedSteel005', 'PaintedMetal012', 'Asphalt031', 'Gravel043', 'Concrete031', 'MetalWalkway010', 'MetalPlates006', 'Bricks105']


# What the launch site's ground is made of.
SITE_GRAVEL, SITE_CONCRETE, SITE_ASPHALT = 'Gravel043', 'Concrete034', 'Asphalt031'


def surface_path(name, kind):
    return '%s/%s/T_%s_%s' % (SURFACES, name, name, kind)


def import_surface_textures():
    derived = os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Surfaces')
    for name in SURFACE_SETS:
        folder = SURFACES + '/' + name
        source = os.path.join(derived, name)
        import_texture(os.path.join(source, 'color.png'), folder, 'T_%s_Color' % name, True,
                       unreal.TextureCompressionSettings.TC_DEFAULT, wrap=True)
        import_texture(os.path.join(source, 'normal.png'), folder, 'T_%s_Normal' % name, False,
                       unreal.TextureCompressionSettings.TC_NORMALMAP, wrap=True, lod_group=unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        import_texture(os.path.join(source, 'orm.png'), folder, 'T_%s_ORM' % name, False,
                       unreal.TextureCompressionSettings.TC_MASKS, wrap=True)


def surface_luminance():
    """Mean linear luminance of each surface set (from make_textures.py), with fallbacks."""
    stats = {'Ground091': 0.384, 'Rock030': 0.0747, 'Ground097': 0.3833, 'Rock029': 0.1086, 'Grass004': 0.1367,
             'Ground054': 0.2658, 'Snow006': 0.5813, 'MetalPlates017A': 0.1791, 'Metal009': 0.2978, 'Styrofoam004': 0.829,
             'Tiles140': 0.0748, 'Concrete034': 0.4819, 'CorrugatedSteel005': 0.3286, 'PaintedMetal012': 0.6746, 'Asphalt031': 0.1889,
             'Gravel043': 0.149, 'Concrete031': 0.12, 'MetalWalkway010': 0.0292, 'MetalPlates006': 0.0652, 'Bricks105': 0.3271}
    path = os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Surfaces', 'stats.json')
    if os.path.exists(path):
        with open(path) as f:
            for name, entry in json.load(f).items():
                stats[name] = entry['meanLuminance']
    return stats


def texture_parameter(material, name, default_path, sampler, x, y):
    texture = assets.load_asset(default_path) if assets.does_asset_exist(default_path) else None
    if texture is None:
        texture = unreal.load_asset('/Engine/EngineResources/DefaultTexture')
        sampler = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    return node(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y, parameter_name=name, texture=texture,
                sampler_type=sampler)


TERRAIN_HLSL = r"""
const float3 lumw = float3(0.2126, 0.7152, 0.0722);
// Local space is body-fixed (Unreal axes, cm). P: the detail position, metres, whose
// texture phase agrees across chunks (see terrain::DetailOrigin).
float3 P = LocalPos * 0.01 + ChunkOffset.xyz;
float3 n0 = normalize(MeshNormal);
float3 r = normalize(Radial);
float Slope = saturate(1.0 - dot(n0, r));
float Height = length(RadialWorld) * 0.01 - BodyRadius;
// From afar the mesh is coarser than the height data: take the relief map's normal.
float3 relief = normalize(r + (ReliefRGB - 128.0 / 255.0) * ReliefStrength);
float3 N = normalize(lerp(relief, n0, max(Near, 1.0 - ReliefStrength)));
N = normalize(lerp(N, r, Water));
float dist = Dist * 0.01;

// Gullies too fine for this chunk's vertices: terrain::ErosionNoise (gridded) carried on from where
// the vertices left it (keep in step with the C++). The vertices hold the coarser octaves, the slope
// the next one follows and the strength there; the pixel adds each octave they lack, while it is
// wider than a few pixels, out to GullyDistance (m, by the preset). Seen from a few kilometres the
// vertices are 100-200 m apart: without this the slopes were smooth. Only the slope is needed: each
// wave's own (the cells' blending adds about a fifth more, left out).
[branch] if (GullyOctaves > 0.5 && GullyAlong.w > 0.001 && Water < 0.99 && dist < GullyDistance)
{
    const float3 up = float3(r.x, -r.y, r.z);  // body-fixed axes from here on
    float3 along = GullyAlong.xyz;
    // On the sphere of the body's radius, from the chunk's detail origin (whole periods of 4096 m).
    const float3 pa = float3(P.x, -P.y, P.z) - up * Height;
    const float footprint = max(length(fwidth(pa)), 0.01);
    const float far = 1.0 - smoothstep(0.66 * GullyDistance, GullyDistance, dist);
    float3 grad = 0.0;
    // Which octaves: from the first the vertices lack (they hold those of 4 spacings and more) to the
    // last that is at least 3 pixels wide and tilts the ground by 3% or more (slopes of up to
    // 8 a / wavelength, each octave's 2 x persistence times the one before), as many as allowed.
    // (On gentle high ground, like the Table, weak gullies cost as much as strong ones.)
    const float steep0 = GullyAlong.w * GullyAmplitude * 8.0 / GullyWavelength;
    const float fine = log2(GullyWavelength / (3.0 * footprint));
    const float faint = 2.0 * GullyPersistence < 0.999 ? log2(0.03 / steep0) / log2(2.0 * GullyPersistence) : 99.0;
    const int first = max(0, (int)floor(log2(GullyWavelength / (4.0 * ChunkSpacing))) + 1);
    const int last = min((int)GullyOctaves - 1, (int)floor(min(fine, faint)));
    float amplitude = GullyAmplitude * pow(GullyPersistence, (float)first), wavelength = GullyWavelength * exp2(-(float)first);
    [loop] for (int octave = first; octave <= last; ++octave)
    {
        const float visible = smoothstep(3.0 * footprint, 8.0 * footprint, wavelength);
        const float weight = 1.0 - saturate(wavelength / (2.0 * ChunkSpacing) - 1.0);  // what the vertices lack
        const float lengthAlong = length(along);
        if (lengthAlong < 1e-6)
            break;
        {
            const float3 across = cross(up, along) / lengthAlong;
            const float3 q = pa / wavelength;
            const float3 cellF = floor(q);
            const float3 f = q - cellF;
            const int3 cell = int3(ChunkCell.xyz) * (int)(4096.0 / wavelength + 0.5) + int3(cellF);
            const float3 wv = f * f * (3.0 - 2.0 * f), dw = 6.0 * f * (1.0 - f);
            // The hash's first step for both corners on each axis (32-bit multiplies are slow here).
            const uint3 mul = uint3(73856093u, 19349663u, 83492791u);
            const uint3 lin0 = uint3(cell) * mul, lin1 = lin0 + mul;
            const uint saltMix = ((uint)GullySalt + (uint)octave) * 2654435761u;
            const float fa = dot(f, across);
            float W[8], R[8];  // each corner's wave and its change with the phase (corner bits: x 1, y 2, z 4)
            [unroll] for (int corner = 0; corner < 8; ++corner)
            {
                const int3 o = int3(corner & 1, (corner >> 1) & 1, corner >> 2);
                uint h = (o.x ? lin1.x : lin0.x) ^ (o.y ? lin1.y : lin0.y) ^ (o.z ? lin1.z : lin0.z) ^ saltMix;
                h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
                const float t = fa - dot(float3(o), across) + (float)(h >> 8) * (1.0 / 16777216.0);
                const float x = 2.0 * frac(t) - 1.0;
                W[corner] = 2.0 * x * x - 1.0 + GullySharpness * (2.0 * abs(x) - 2.0 * x * x);
                R[corner] = 8.0 * x + GullySharpness * ((x > 0.0 ? 4.0 : -4.0) - 8.0 * x);
            }
            // Blended trilinearly; the slope is each wave's own plus the blend's (where cells' phases differ).
            const float4 w0 = float4(W[0], W[2], W[4], W[6]), w1 = float4(W[1], W[3], W[5], W[7]);
            const float4 ax = lerp(w0, w1, wv.x), dx = w1 - w0;  // (y0 z0, y1 z0, y0 z1, y1 z1)
            const float2 ay = lerp(ax.xz, ax.yw, wv.y), dxy = lerp(dx.xz, dx.yw, wv.y), dy = ax.yw - ax.xz;  // (z0, z1)
            const float3 blend = dw * float3(lerp(dxy.x, dxy.y, wv.z), lerp(dy.x, dy.y, wv.z), ay.y - ay.x);
            const float4 rx = lerp(float4(R[0], R[2], R[4], R[6]), float4(R[1], R[3], R[5], R[7]), wv.x);
            const float2 ry = lerp(rx.xz, rx.yw, wv.y);
            const float rate = lerp(ry.x, ry.y, wv.z);  // d wave / d phase
            grad += (blend + rate * across) * (GullyAlong.w * amplitude * weight * visible * far / wavelength);
            along += across * (GullySteer * rate / wavelength * amplitude * weight);
        }
        amplitude *= GullyPersistence;
        wavelength *= 0.5;
    }
    grad -= up * dot(grad, up);
    N = normalize(N - float3(grad.x, -grad.y, grad.z) * (1.0 - Water));
}
float wNear = 1.0 - smoothstep(60.0, 1500.0, dist);
float wMid = 1.0 - smoothstep(800.0, 25000.0, dist);

// No texture may repeat in view: the ground is divided into patches along the contours of a smooth
// noise, and each patch gets its own offset, quarter turn and mirror image of every tiling texture
// (all of which keep the tiling, so they agree across chunks). Neighbours blend along their border.
struct FPatches
{
    uint2 Key;    // this patch's and the next one's
    float Next;   // how much of the next one shows
    void Set(float noise)
    {
        float i = floor(noise);
        uint a = (uint)(int)i * 747796405u + 2891336453u;
        uint2 h = uint2(a, a + 747796405u);
        h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
        Key = h ^ (h >> 22u);
        Next = smoothstep(0.36, 0.64, noise - i);
    }
    float2 Turn(float2 v, uint h)
    {
        v = (h & 1u) ? v.yx : v;
        return float2((h & 2u) ? -v.x : v.x, (h & 4u) ? -v.y : v.y);
    }
    float2 Back(float2 v, uint h)
    {
        v = float2((h & 2u) ? -v.x : v.x, (h & 4u) ? -v.y : v.y);
        return (h & 1u) ? v.yx : v;
    }
    float4 One(Texture2D T, SamplerState S, float2 uv, float2 dx, float2 dy, uint h)
    {
        return T.SampleGrad(S, Turn(uv, h) + float2((h >> 3u) & 4095u, (h >> 15u) & 4095u) / 4096.0, Turn(dx, h), Turn(dy, h));
    }
    float4 Read(Texture2D T, SamplerState S, float2 uv, float2 dx, float2 dy)
    {
        float4 c = 0.0;
        [branch] if (Next < 0.999) c += (1.0 - Next) * One(T, S, uv, dx, dy, Key.x);
        [branch] if (Next > 0.001) c += Next * One(T, S, uv, dx, dy, Key.y);
        return c;
    }
    float2 Normal(Texture2D T, SamplerState S, float2 uv, float2 dx, float2 dy)  // x and y, -1..1
    {
        float2 n = 0.0;
        [branch] if (Next < 0.999) n += (1.0 - Next) * Back(One(T, S, uv, dx, dy, Key.x).rg * 2.0 - 1.0, Key.x);
        [branch] if (Next > 0.001) n += Next * Back(One(T, S, uv, dx, dy, Key.y).rg * 2.0 - 1.0, Key.y);
        return n;
    }
    // Both from one read of our own tiles: x and y of the normal, and two more channels.
    float4 Aerial(Texture2D T, SamplerState S, float2 uv, float2 dx, float2 dy)
    {
        float4 c = 0.0;
        [branch] if (Next < 0.999) { float4 a = One(T, S, uv, dx, dy, Key.x); c += (1.0 - Next) * float4(Back(a.rg * 2.0 - 1.0, Key.x), a.ba); }
        [branch] if (Next > 0.001) { float4 b = One(T, S, uv, dx, dy, Key.y); c += Next * float4(Back(b.rg * 2.0 - 1.0, Key.y), b.ba); }
        return c;
    }
    // A slope in the texture's plane as one in space (axis 0: zy, 1: xz, 2: xy).
    float3 Tilt(float2 n, int axis)
    {
        return axis == 0 ? float3(0.0, n.y, n.x) : axis == 1 ? float3(n.x, 0.0, n.y) : float3(n.x, n.y, 0.0);
    }
};
float3 gradX = ddx(P) * View.MaterialTextureDerivativeMultiply, gradY = ddy(P) * View.MaterialTextureDerivativeMultiply;
// Projected along the body's axes, the nearest one or two (a third never shows).
float3 w = pow(abs(N), 8.0);
w = max(w - 0.06 * max(w.x, max(w.y, w.z)), 0.0);
w /= (w.x + w.y + w.z);
float s1 = 1.0 / TileSize;
// Patches about 10 m across for the textures near the camera, and 100 m for the larger ones.
FPatches close, broad, vast;
close.Set(12.0 * WindNoise.SampleLevel(WindNoiseSampler, P / 512.0, 0).r);
float4 country = WindNoise.SampleGrad(WindNoiseSampler, P / 4096.0, gradX / 4096.0, gradY / 4096.0);
broad.Set(14.0 * country.r);
vast.Set(5.0 * country.r + 37.0);
// Where rock can show at all (its edge is broken up by its texture further down).
float rockMay = smoothstep(0.05, 0.12, saturate(1.0 - dot(N, r))) * (1.0 - Water);
// On the home planet the ground follows what grows there (planetgen's surface map: trees, warmth,
// moisture, sand): grass, dry steppe or sand, each its own texture; forest is drawn further down.
float dryW = 0.0, sandW = 0.0, forestW = 0.0, duneW = 0.0;
[branch] if (Waves > 0.5)
{
    // Bare sand only where it is warm and the ground gentle: cold dry country is gravel and tundra,
    // steep dry slopes stony. Dune seas are sand whatever their slope.
    float moist = 2.0 * SurfaceRGBA.b, warmth = -20.0 + 50.0 * SurfaceRGBA.g;
    duneW = saturate(1.6 * SurfaceRGBA.a);
    float gentle = 1.0 - smoothstep(0.05, 0.14, saturate(1.0 - dot(N, r)));
    sandW = saturate(max(duneW, smoothstep(0.16, 0.05, moist) * smoothstep(4.0, 12.0, warmth) * gentle));
    dryW = smoothstep(0.6, 0.22, moist) * (1.0 - sandW);
    forestW = SurfaceRGBA.r;
    // No trees where the launch pad and the space center were cleared (the flat sites in
    // TerrainSubsystem, 2200 m round the pad and 4200 m round a point 1900 m west and 400 m north
    // of it): their grass, without the forest floor or the canopy.
    [branch] if (SiteSize > 1.0)
    {
        float3 off = P - SiteOrigin;
        off += 4096.0 * round((Radial * 0.01 - SitePlace - off) / 4096.0);
        float2 at = float2(dot(off, SiteEast), dot(off, SiteNorth));
        forestW *= smoothstep(2150.0, 2350.0, length(at)) * smoothstep(4150.0, 4350.0, length(at - float2(-1900.0, 400.0)));
    }
}
float grassW = 1.0 - dryW - sandW;
// A canopy seen at a low angle shows the shaded sides of its crowns and the gaps between them (the
// trees drawn near the camera are that dark); from above, mostly sunlit tops.
float CanopySeen = lerp(0.45, 1.0, smoothstep(0.15, 0.7, saturate(dot(r, -ViewDir))));
// Under the trees, out to where they fade (the canopy look takes over there): leaf litter in their shade.
// Only where the canopy is closed: open woodland and the dry country's scattered trees keep their grass.
float underTrees = Waves > 0.5 ? smoothstep(0.5, 0.85, forestW) * smoothstep(0.45, 0.75, 2.0 * SurfaceRGBA.b) *
                                 (1.0 - smoothstep(ForestFrom, ForestFrom * 1.25 + 50.0, dist)) : 0.0;
// Near the camera: up to three sets of ground and the rock, each read only where it shows.
float lumG = 0.0, lumR = 0.0;
float3 groundTilt = 0.0, rockTilt = 0.0;
[branch] if (wNear > 0.001 && Water < 0.999)
{
    [unroll] for (int axis = 0; axis < 3; axis++)
    {
        [branch] if (w[axis] > 0.0)
        {
            float2 uv = (axis == 0 ? P.zy : axis == 1 ? P.xz : P.xy) * s1;
            float2 du = (axis == 0 ? gradX.zy : axis == 1 ? gradX.xz : gradX.xy) * s1, dv = (axis == 0 ? gradY.zy : axis == 1 ? gradY.xz : gradY.xy) * s1;
            float2 n = 0.0;
            [branch] if (grassW > 0.01)
            {
                lumG += w[axis] * grassW * dot(close.Read(GroundColor, GroundColorSampler, uv, du, dv).rgb, lumw) / max(GroundMean, 0.01);
                n += grassW * close.Normal(GroundNormal, GroundNormalSampler, uv, du, dv);
            }
            [branch] if (dryW > 0.01)
            {
                lumG += w[axis] * dryW * dot(close.Read(DryColor, GroundColorSampler, uv, du, dv).rgb, lumw) / max(DryMean, 0.01);
                n += dryW * close.Normal(DryNormal, GroundNormalSampler, uv, du, dv);
            }
            [branch] if (sandW > 0.01)
            {
                // Ripples are finer (half the size; 4096 m is still a whole number of tiles) and all run
                // one way: offsets only, no turns.
                FPatches ripples = close;
                ripples.Key = close.Key & ~7u;
                lumG += w[axis] * sandW * dot(ripples.Read(SandColor, GroundColorSampler, uv * 2.0, du * 2.0, dv * 2.0).rgb, lumw) / max(SandMean, 0.01);
                n += sandW * ripples.Normal(SandNormal, GroundNormalSampler, uv * 2.0, du * 2.0, dv * 2.0);
            }
            groundTilt += w[axis] * close.Tilt(n, axis);
            [branch] if (rockMay > 0.001)
            {
                lumR += w[axis] * dot(close.Read(RockColor, RockColorSampler, uv, du, dv).rgb, lumw) / max(RockMean, 0.01);
                rockTilt += w[axis] * close.Tilt(close.Normal(RockNormal, RockNormalSampler, uv, du, dv), axis);
            }
        }
    }
    lumG /= max(grassW + dryW + sandW, 0.01);
    groundTilt /= max(grassW + dryW + sandW, 0.01);
}
else
{
    lumG = 1.0;
}
lumR = rockMay > 0.001 && wNear > 0.001 && Water < 0.999 ? lumR : 1.0;
// Further off. Rock looks alike at every size: the same photo 8 and 64 times larger. Open country on
// the home planet is its own texture of shrubs, tussocks and soil seen from the air, 512 m across
// (Tools/Content/make_aerial.py): a lawn's photo blown up read as fur. The other bodies' dust and sand
// are the near texture, larger.
float lumM = 1.0, lumRM = 1.0, shrub = 0.0, openTone = 0.5;
float3 midTilt = 0.0, openTilt = 0.0;
float wFar = 1.0 - smoothstep(5000.0, 60000.0, dist);
[branch] if (wFar > 0.001 && Water < 0.999)
{
    float mid8 = 0.0, mid64 = 0.0, rock8 = 0.0, rock64 = 0.0;
    float4 open = 0.0;
    [unroll] for (int side = 0; side < 3; side++)
    {
        [branch] if (w[side] > 0.0)
        {
            float2 uv = side == 0 ? P.zy : side == 1 ? P.xz : P.xy;
            float2 du = side == 0 ? gradX.zy : side == 1 ? gradX.xz : gradX.xy, dv = side == 0 ? gradY.zy : side == 1 ? gradY.xz : gradY.xy;
            float s8 = 1.0 / 64.0, s64 = 1.0 / 512.0;
            [branch] if (Waves > 0.5)
            {
                float4 a = broad.Aerial(AerialOpen, GroundColorSampler, uv * s64, du * s64, dv * s64);
                openTilt += w[side] * broad.Tilt(a.rg, side);
                open += w[side] * a;
            }
            else
            {
                mid8 += w[side] * dot(broad.Read(GroundColor, GroundColorSampler, uv * s1 / 8.0, du * s1 / 8.0, dv * s1 / 8.0).rgb, lumw);
                mid64 += w[side] * dot(vast.Read(GroundColor, GroundColorSampler, uv * s1 / 64.0, du * s1 / 64.0, dv * s1 / 64.0).rgb, lumw);
            }
            [branch] if (rockMay > 0.001)
            {
                rock8 += w[side] * dot(broad.Read(RockColor, RockColorSampler, uv * s8, du * s8, dv * s8).rgb, lumw);
                rock64 += w[side] * dot(vast.Read(RockColor, RockColorSampler, uv * s64, du * s64, dv * s64).rgb, lumw);
                midTilt += w[side] * broad.Tilt(broad.Normal(RockNormal, RockNormalSampler, uv * s8, du * s8, dv * s8)
                                              + vast.Normal(RockNormal, RockNormalSampler, uv * s64, du * s64, dv * s64), side);
            }
        }
    }
    [flatten] if (Waves > 0.5)
    {
        openTone = open.b;
        shrub = open.a;
        lumM = 1.0 + 2.0 * (openTone - 0.5);
    }
    else
    {
        lumM = mid8 / max(GroundMean, 0.01) * lerp(1.0, mid64 / max(GroundMean, 0.01), 0.4 * wFar);
    }
    [flatten] if (rockMay > 0.001)
    {
        lumRM = lerp(1.0, rock8 / max(RockMean, 0.01), 0.7) * lerp(1.0, rock64 / max(RockMean, 0.01), 0.7 * wFar);
    }
}
// Bare rock on steep slopes (about 25-40 degrees), its edge broken up by the texture. From afar the
// slope comes from the relief map, so cliffs read from the air too.
float SlopeN = saturate(1.0 - dot(N, r));
float rockW = smoothstep(0.1, 0.24, SlopeN + (lumR - 1.0) * 0.04 * wNear) * (1.0 - Water) * (1.0 - duneW);  // slip faces are steep, but sand
float3 grey = dot(Macro, lumw) * RockTint;
float3 groundAlbedo = Macro * lerp(1.0, lumG, DetailStrength);
float3 rockAlbedo = lerp(Macro, grey, 0.55) * lerp(1.0, lumR, 0.9) * lerp(1.0, lumRM, 0.8);
float3 midAlbedo = Macro * lerp(1.0, lumM, Waves > 0.5 ? 0.0 : 0.45 * DetailStrength);
float screeW = 0.0;
float3 bend = float3(0.5, 0.5, 0.5), wiggle = bend;
[branch] if (Waves > 0.5)
{
    // The home planet's rock lies in beds of paler and darker stone of uneven thickness: random from
    // bed to bed on three scales (60, 21 and 7.3 m, which never line up). In some regions they lie flat,
    // in others they are folded by up to some 200 m over a few kilometres, so that they dip and cut
    // across the slopes; they show best on steep bare rock (soil and scree hide them on gentler slopes),
    // more in some ranges than in others, each scale only while its beds are at least 4 pixels thick. (They were 48 and 90 m beds, flat and
    // even: on every slope seen from a few kilometres they drew contour lines.) The noise repeats
    // every 4096 m (or a half), as the detail position does, or it would jump between chunks.
    bend = country.rgb;
    wiggle = WindNoise.SampleGrad(WindNoiseSampler, P / 1024.0, gradX / 1024.0, gradY / 1024.0).rgb;
    const float4 region = WindNoise.SampleLevel(WindNoiseSampler, Radial * (0.01 / 40960.0), 0);  // tens of km across
    const float folded = smoothstep(0.38, 0.62, region.g), layered = lerp(0.4, 1.0, smoothstep(0.38, 0.62, region.b));
    const float bed = Height + folded * (450.0 * (bend.r - 0.5) + 80.0 * (wiggle.g - 0.5)) + 30.0 * (wiggle.b - 0.5);
    const float bedRate = max(fwidth(bed), 0.01);  // metres of beds a pixel spans
    const float3 scale = float3(60.0, 21.0, 7.3);
    const float3 seen = (1.0 - smoothstep(scale / 8.0, scale / 4.0, bedRate)) * float3(1.0, 1.0, wNear);
    float3 stone;  // each scale's bed brightness, 0..1
    [unroll] for (int k = 0; k < 3; ++k)
    {
        const float x = bed / scale[k] + 17.0 * k;
        const float i0 = floor(x);
        uint h0 = (uint)(int)i0 * 747796405u + 2891336453u, h1 = h0 + 747796405u;
        h0 = ((h0 >> ((h0 >> 28u) + 4u)) ^ h0) * 277803737u; h0 ^= h0 >> 22u;
        h1 = ((h1 >> ((h1 >> 28u) + 4u)) ^ h1) * 277803737u; h1 ^= h1 >> 22u;
        // Pushed towards pale or dark, as sandstone and shale alternate.
        stone[k] = smoothstep(0.2, 0.8, lerp((float)(h0 >> 8) / 16777216.0, (float)(h1 >> 8) / 16777216.0, smoothstep(0.42, 0.58, x - i0)));
    }
    const float3 share = seen * float3(0.5, 0.3, 0.2);
    const float exposed = lerp(0.45, 1.0, smoothstep(0.12, 0.3, SlopeN)) * layered;
    const float strata = 1.0 + 1.1 * exposed * dot(stone - 0.5, share);
    const float3 bedTint = lerp(float3(1.0, 1.0, 1.0), lerp(float3(1.05, 0.99, 0.91), float3(0.93, 0.95, 0.99), stone.x), 0.8 * exposed * seen.x);
    rockAlbedo *= strata * bedTint;
    float mountain = smoothstep(500.0, 1800.0, Height);
    screeW = smoothstep(0.05, 0.1, SlopeN + 0.05 * (bend.g - 0.5)) * (1.0 - rockW) * mountain * (1.0 - Water);
    float3 screeAlbedo = lerp(Macro, grey * 1.15, 0.6) * lerp(1.0, lumR, 0.6 * wNear);
    groundAlbedo = lerp(groundAlbedo, screeAlbedo, screeW);
    midAlbedo = lerp(lerp(midAlbedo, screeAlbedo, 0.7 * screeW), lerp(Macro, grey, 0.45) * strata * bedTint * lumRM, 0.8 * rockW);
}
float3 nearAlbedo = lerp(groundAlbedo, rockAlbedo, rockW) * lerp(1.0, lumM, (Waves > 0.5 ? 0.0 : 0.25) * DetailStrength);
float3 albedo = lerp(lerp(Macro, midAlbedo, wMid * (1.0 - Water)), nearAlbedo, wNear * (1.0 - Water));
// Open country from the air: soil and grass in patches, and shrubs, which near the camera are the
// trees' and bushes' own models. Hardly any in deserts and where it is very cold, most in dry steppe.
float aerial = smoothstep(120.0, 500.0, dist) * wFar * (1.0 - Water);
[branch] if (Waves > 0.5 && Water < 0.999)
{
    float moist = 2.0 * SurfaceRGBA.b, warmth = -20.0 + 50.0 * SurfaceRGBA.g;
    float bare = (1.0 - rockW) * (1.0 - duneW);
    albedo *= lerp(1.0, exp((openTone - 0.5) * float3(1.5, 1.7, 1.8)), bare * lerp(0.35, 1.0, aerial));
    float thick = 0.75 * smoothstep(0.06, 0.3, moist) * smoothstep(-12.0, 0.0, warmth) * lerp(1.0, 0.55, smoothstep(0.7, 1.4, moist)) * lerp(0.6, 1.3, wiggle.g);
    float bushes = saturate((shrub - 1.0 + thick) / 0.3) * bare * aerial * (1.0 - screeW);
    albedo = lerp(albedo, lerp(0.4 * Macro, float3(0.040, 0.050, 0.026), 0.6), 0.85 * bushes);
}
// Snow except on cliffs: on the home planet wherever its climate put snow in the colour map (white
// there), elsewhere above the snow line.
float whiteness = min(Macro.r, min(Macro.g, Macro.b));
float snowCover = Waves > 0.5 ? smoothstep(0.35, 0.6, whiteness + 0.08 * (bend.g - 0.5)) : saturate((Height - SnowLine) / 700.0);
float snow = snowCover * (1.0 - smoothstep(0.12, 0.3, SlopeN)) * (1.0 - Water);
albedo = lerp(albedo, float3(0.8, 0.82, 0.86) * lerp(1.0, lumG, 0.15 * wNear), snow);
// Shaded, and more and more brown leaf litter towards the tropics (moss and needles stay greener in the cold).
// Blotches a few metres across, damp and dark or green with moss, so that it never reads as bare sand:
// from the open country's tone, already sampled (a texture read of their own cost about 1 ms).
float3 litter = 0.0;
[branch] if (underTrees > 0.001)
{
    float blot = lumM;
    float damp = 1.0 - smoothstep(0.75, 1.0, blot), moss = smoothstep(1.08, 1.3, blot);
    float3 leaves = float3(0.04, 0.026, 0.016) * lerp(1.0, lumG * lumG, 0.7 * wNear) * lerp(1.25, 0.6, damp);
    leaves = lerp(leaves, float3(0.03, 0.04, 0.018) * lerp(1.0, lumG, 0.5 * wNear), 0.6 * moss);
    litter = lerp(albedo * float3(0.62, 0.55, 0.45), leaves, 0.4 + 0.3 * smoothstep(8.0, 20.0, -20.0 + 50.0 * SurfaceRGBA.g));
    // Further off, the gaps between the trees show their shade and the crowns beyond, not the ground:
    // the canopy's mean colour by where the canopy look takes over (so the trees end in no ring).
    // (1.5: the paler-land lift below leaves the forest out.)
    float3 canopyTone = 0.9 * CanopySeen * lerp(CanopyCold, CanopyWarm, smoothstep(2.0, 16.0, -20.0 + 50.0 * SurfaceRGBA.g));
    litter = lerp(1.5 * litter, canopyTone, smoothstep(0.3 * ForestFrom, ForestFrom, dist));
}
// Steep slopes (where the trees thin out) keep their grass too.
float forestLook = underTrees * (1.0 - smoothstep(0.07, 0.14, SlopeN)) * (1.0 - snow) * (1.0 - Water) * (1.0 - rockW);
albedo = lerp(albedo, litter, forestLook);

// Detail normals: near the camera the ground's or the rock's, further off the rock's at its larger
// sizes and the hummocks of open country.
float3 tilted = N + (wNear * NormalStrength * lerp(groundTilt, rockTilt, rockW) + 0.8 * NormalStrength * rockW * midTilt
                   + 0.7 * aerial * (1.0 - rockW) * (1.0 - duneW) * openTilt) * (1.0 - Water) * (1.0 - 0.6 * snow);
float3 outN = normalize(tilted);
// Forest seen from beyond its trees (from ForestFrom, metres, where the game fades its trees out):
// our own picture of a closed canopy from above (Tools/Content/make_aerial.py): crowns of 4 to 24 m,
// each with its own tone, dark between them; conifers in the cold are half the size. Stands differ.
[branch] if (Waves > 0.5 && forestW > 0.02 && dist > ForestFrom && dist < 60000.0)
{
    float seen = smoothstep(ForestFrom, ForestFrom * 1.25 + 50.0, dist) * (1.0 - smoothstep(20000.0, 60000.0, dist)) * saturate(1.4 * forestW)
               * (1.0 - Water) * (1.0 - snow) * (1.0 - rockW);
    float warm = smoothstep(2.0, 16.0, -20.0 + 50.0 * SurfaceRGBA.g);
    float4 crowns = 0.0;
    float3 tilt = 0.0;
    [unroll] for (int face = 0; face < 3; face++)
    {
        [branch] if (w[face] > 0.0)
        {
            float2 uv = (face == 0 ? P.zy : face == 1 ? P.xz : P.xy) / 256.0;
            float2 du = (face == 0 ? gradX.zy : face == 1 ? gradX.xz : gradX.xy) / 256.0, dv = (face == 0 ? gradY.zy : face == 1 ? gradY.xz : gradY.xy) / 256.0;
            float4 c = 0.0;
            [branch] if (warm > 0.01) c += warm * broad.Aerial(AerialCanopy, GroundColorSampler, uv, du, dv);
            [branch] if (warm < 0.99) c += (1.0 - warm) * broad.Aerial(AerialCanopy, GroundColorSampler, uv * 2.0, du * 2.0, dv * 2.0);
            crowns += w[face] * c;
            tilt += w[face] * broad.Tilt(c.rg, face);
        }
    }
    float3 canopy = lerp(CanopyCold, CanopyWarm, warm) * exp((crowns.a - 0.5) * float3(1.7, 1.35, 1.1) + (wiggle.r - 0.5) * float3(0.7, 0.5, 0.4));
    // Open woodland shows its ground between the crowns: only the taller ones are left.
    float crown = seen * lerp(1.0, smoothstep(0.55, 0.8, crowns.b), smoothstep(0.8, 0.3, forestW));
    albedo = lerp(albedo, canopy * CanopySeen * crowns.b / 0.8, crown);
    forestLook = saturate(forestLook + seen);
    tilt -= r * dot(tilt, r);
    outN = normalize(lerp(outN, normalize(N + tilt), 0.85 * crown));
}

// The sea: level whichever terrain tile draws it (a tile's own normal, or the relief map's
// rounding, showed as seams at low sun), with waves on top.
SeaRough = 0.45;
if (Waves > 0.5 && Water > 0.0)
{
    // Wind at the surface, from the weather map's wind at 5 km (80 m/s = 1), patchy at 10-100 km.
    float3 bf = float3(r.x, -r.y, r.z);
    float2 windUv = float2(atan2(bf.y, bf.x) / 6.2831853 + 0.5, 0.5 - asin(clamp(bf.z, -1.0, 1.0)) / 3.14159265);
    float2 aloft = (SeaWind.SampleLevel(SeaWindSampler, windUv, 0).rg - 0.5) * 80.0;
    float patches = WindNoise.SampleLevel(WindNoiseSampler, bf * (6371.0 / 410.0), 0).r * 0.6
                  + WindNoise.SampleLevel(WindNoiseSampler, bf * (6371.0 / 67.0), 0).g * 0.4;
    float wind = clamp((2.5 + 0.42 * length(aloft)) * (0.35 + 1.3 * patches) * SeaWindScale, 0.5, 25.0);
    // Cox and Munk: how steep the waves are, as the variance of the slope (both axes together).
    float variance = 0.003 + 0.00512 * wind;
    // Three sizes of the same wave map; the rest is too small to draw anywhere.
    const float share[3] = { 0.26, 0.34, 0.26 };
    const float reach[3] = { 90000.0, 11000.0, 1300.0 };
    const float tile[3] = { 500.0, 64.0, 8.0 };
    // Two copies per size, turned and scaled so that each still repeats every 4096 m.
    const float2 turnA[3] = { float2(8, 2), float2(62, 17), float2(500, 131) };
    const float2 turnB[3] = { float2(7, -4), float2(55, -31), float2(449, -251) };
    float t = fmod(Time, 8192.0);
    float3 dPx = ddx(P), dPy = ddy(P);
    float3 wSea = pow(abs(r), 8.0);
    wSea /= (wSea.x + wSea.y + wSea.z);
    float3 slope = float3(0, 0, 0);
    float flatness = 0.14;   // the share of the variance not drawn as waves
    float crest = 0.0, crestWeight = 0.0;
    [unroll] for (int i = 0; i < 3; i++)
    {
        float seen = 1.0 - smoothstep(reach[i] * 0.6, reach[i], dist);
        float drawn = 0.0;
        [branch] if (seen > 0.001)
        {
            [unroll] for (int axis = 0; axis < 3; axis++)
            {
                [branch] if (wSea[axis] > 0.02)
                {
                    float3 U = axis == 0 ? float3(0, 1, 0) : float3(1, 0, 0);
                    float3 V = axis == 2 ? float3(0, 1, 0) : float3(0, 0, 1);
                    float2 q = float2(dot(P, U), dot(P, V)) / 4096.0;
                    float2 qx = float2(dot(dPx, U), dot(dPx, V)) / 4096.0, qy = float2(dot(dPy, U), dot(dPy, V)) / 4096.0;
                    [unroll] for (int copy = 0; copy < 2; copy++)
                    {
                        float2 m = copy == 0 ? turnA[i] : turnB[i];
                        float2 n = float2(-m.y, m.x);
                        // Deep-water waves an eighth of the tile long.
                        float2 uv = float2(dot(m, q), dot(n, q)) - float2(frac(t * sqrt(0.195 / tile[i]) * (copy == 0 ? 1.0 : 0.87)), 0.0);
                        float4 wave = SeaWaves.SampleGrad(SeaWavesSampler, uv, float2(dot(m, qx), dot(n, qx)), float2(dot(m, qy), dot(n, qy)));
                        float2 g = (wave.rg - 128.0 / 255.0) * 8.0;
                        float weight = 0.5 * wSea[axis];
                        drawn += weight * (1.0 - saturate(wave.b * 16.0 - 0.5 * dot(g, g)));
                        float2 along = (g.x * m + g.y * n) / length(m);
                        slope += (U * along.x + V * along.y) * (0.7071 * wSea[axis] * seen * sqrt(0.5 * share[i] * variance));
                        if (i < 2) { crest += wave.a * weight * seen; crestWeight += weight * seen; }
                    }
                }
            }
        }
        flatness += share[i] * (1.0 - drawn * seen);
    }
    slope -= r * dot(slope, r);
    float3 seaN = normalize(r - slope);
    // Waves leaning away from the eye hide behind the next one.
    float facing = dot(seaN, -ViewDir);
    seaN = normalize(seaN - ViewDir * max(0.02 - facing, 0.0));
    // A wave that would mirror what lies below the horizon mirrors another wave, and that the sky:
    // fold the reflection back up (there is no sea in the sky light).
    float3 mirrored = reflect(ViewDir, seaN);
    mirrored -= r * (2.0 * min(dot(mirrored, r), 0.0));
    seaN = normalize(mirrored - ViewDir);
    outN = normalize(lerp(outN, seaN, Water));
    // What isn't drawn makes the surface rough: for a GGX lobe, alpha squared = the variance.
    SeaRough = sqrt(sqrt(max(variance * flatness, 0.0006)));
    // Whitecaps (Monahan and O'Muircheartaigh), on the crests where those can be seen.
    float caps = min(3.84e-6 * pow(wind, 3.41), 0.12);
    float crests = crestWeight > 0.001 ? smoothstep(0.80, 0.97, crest / crestWeight + 1.6 * caps) : 0.0;
    float foam = lerp(caps, crests * saturate(caps * 25.0), saturate(crestWeight * (1.0 - smoothstep(1200.0, 5000.0, dist))));
    // Along the shore: pale shallows, rows of breakers rolling in, and the wash at the edge.
    [branch] if (Coast < 0.995 && Near > 0.0)
    {
        float out_ = max((Coast - 0.5) * ShoreWidth, 0.0);   // metres offshore
        float band = (1.0 - smoothstep(0.75, 0.98, Coast)) * Near;
        float3 rag = WindNoise.SampleLevel(WindNoiseSampler, P / 512.0, 0).rgb;
        float3 fine = WindNoise.SampleLevel(WindNoiseSampler, P / 64.0, 0).rgb;
        albedo = lerp(albedo, float3(0.03, 0.1, 0.11), 0.7 * exp(-out_ / 28.0) * band);
        float swell = saturate(0.4 + wind / 12.0);
        float row = frac(out_ / 26.0 + t / 9.0 + 1.6 * rag.r + 0.12 * fine.r);  // each row runs in at 2.9 m/s
        float breaker = smoothstep(0.0, 0.06, row) * (1.0 - smoothstep(0.1, 0.5, row)) * smoothstep(0.38, 0.62, rag.g) * exp(-out_ / 30.0);
        float wash = 1.0 - smoothstep(2.0, 7.0 + 4.0 * sin(t * 0.7 + 25.0 * rag.b), out_);
        float lace = smoothstep(0.25, 0.65, fine.g + 0.3 * fine.b);
        float surf = saturate(1.6 * breaker * swell) * lerp(1.0, lace, 0.6) + 0.75 * wash * lace;
        // Rows narrower than a few pixels blur into their average.
        float blurred = saturate(fwidth(out_) / 9.0);
        surf = lerp(surf, 0.22 * exp(-out_ / 25.0), blurred);
        foam = max(foam, saturate(surf) * band);
    }
    albedo = lerp(albedo, float3(0.7, 0.73, 0.75), saturate(foam) * Water * 0.8);
    SeaRough = lerp(SeaRough, 0.9, saturate(foam));
}
// Seen from low over it, land is paler than in the photo (whose pixels average grass, trees, water and
// shade), with drier stretches and darker scrub.
float3 lawn = albedo;
[branch] if (Waves > 0.5 && dist < 30000.0 && Water < 1.0)
{
    // Not the forest: the photo's darkness there is the trees themselves.
    float seen = (1.0 - smoothstep(4000.0, 30000.0, dist)) * (1.0 - Water) * (1.0 - snow) * (1.0 - rockW) * (1.0 - screeW) * (1.0 - forestLook);
    // Patches only where things grow (none on sand, fewer on dry steppe), with soft edges: hard ones
    // showed the noise volume's voxels from afar as blocky camouflage.
    float open = seen * (1.0 - sandW);
    albedo *= 1.0 + 0.5 * seen;
    albedo *= lerp(1.0, float3(1.24, 1.08, 0.9), open * 0.8 * smoothstep(0.34, 0.74, 0.6 * wiggle.r + 0.4 * openTone));
    lawn = albedo;
    albedo *= 1.0 - 0.3 * open * (1.0 - 0.5 * dryW) * smoothstep(0.42, 0.76, 0.55 * wiggle.g + 0.45 * (1.0 - openTone));
}
// A strip of sand where the land meets the sea, darker where it is wet.
[branch] if (Waves > 0.5 && Coast > 0.02 && Near > 0.0 && Water < 1.0)
{
    float in_ = max((0.5 - Coast) * ShoreWidth, 0.0);   // metres inland
    float3 rag = WindNoise.SampleLevel(WindNoiseSampler, P / 512.0, 0).rgb;
    float3 fine = WindNoise.SampleLevel(WindNoiseSampler, P / 64.0, 0).rgb;
    float width = 10.0 + 34.0 * saturate(rag.r * 1.6 - 0.3) + 8.0 * (fine.r - 0.5);
    float sand = (1.0 - smoothstep(0.5, 1.0, in_ / width)) * (1.0 - smoothstep(0.02, 0.07, Slope)) * smoothstep(0.02, 0.1, Coast) * Near;
    float wet = 1.0 - smoothstep(3.0, 9.0, in_);
    albedo = lerp(albedo, float3(0.4, 0.335, 0.245) * lerp(1.0, lumG, 0.4 * wNear) * lerp(1.0, 0.5, wet), sand * (1.0 - Water));
}
// The launch site's ground (Tools/Content/make_site_ground.py): roads, crawlerway, aprons, lawns.
#define SITE_STEPS 8.0
// The integral of an edge w wide, and the share of a step that is inside, when it begins a and ends b inside.
#define SITE_AREA(T, t, w) (lerp((T)0.0, lerp((t), ((t) + 0.5 * (w)) * ((t) + 0.5 * (w)) / (2.0 * (w)), (T)((t) < 0.5 * (w))), (T)((t) > -0.5 * (w))))
#define SITE_SHARE(T, a, b, w) (lerp(saturate(0.5 * ((a) + (b)) / (w) + 0.5), saturate((SITE_AREA(T, b, w) - SITE_AREA(T, a, w)) / lerp((T)1.0, (b) - (a), (T)(abs((b) - (a)) > 0.02))), (T)(abs((b) - (a)) > 0.02)))
LandRough = LandRoughness;
SiteLight = 0.0;
[branch] if (SiteSize > 1.0 && dist < 40000.0 && Near > 0.0)
{
    // Metres from the pad. A float can only say to half a metre where on the Earth this is, but that
    // is enough to pick the right one of the detail position's 4096 m steps.
    float3 off = P - SiteOrigin;
    off += 4096.0 * round((Radial * 0.01 - SitePlace - off) / 4096.0);
    float2 at = float2(dot(off, SiteEast), dot(off, SiteNorth));
    float2 map = (at - SiteCentre.xy) / SiteSize;
    float2 atX = ddx(at), atY = ddy(at);
    [branch] if (max(abs(map.x), abs(map.y)) < 0.499 && abs(dot(off, r)) < 200.0)
    {
        // How much of this pixel each surface covers: asphalt, gravel, concrete, mown grass. The map says how
        // far inside each one a place is (m, up to SiteReach). Seen at a low angle a pixel is a long, narrow
        // strip of ground: walk along it, and take each step's share from how far inside it begins and ends.
        float px = clamp(max(length(atX), length(atY)), 0.02, SiteReach);
        float turn = 0.5 * atan2(2.0 * dot(atX, atY), dot(atX, atX) - dot(atY, atY) + 1e-9), cosT, sinT;
        sincos(turn, sinT, cosT);
        float2 along = cosT * atX + sinT * atY;
        float longPx = length(along), widePx = clamp(length(cosT * atY - sinT * atX), 0.02, SiteReach);
        float4 soft = max(widePx, float4(0.06, 0.35, 0.05, 9.0));
        float4 rag = (lumG - 1.0) * wNear * float4(0.15, 0.8, 0.03, 2.5);
        float texel = SiteSize / 2048.0;
        int steps = (int)clamp(ceil(longPx / max(widePx, 0.6 * texel)), 1.0, SITE_STEPS);
        float2 grain = float2(max(widePx, 0.6 * longPx / steps) / SiteSize, 0.0);
        float2 from = float2(map.x + 0.5, 0.5 - map.y), by = along * float2(1, -1) / SiteSize;
        float4 inside = (SiteGround.SampleGrad(GroundColorSampler, from, grain.xy, grain.yx) - 0.5) * (2.0 * SiteReach) + rag;
        float4 cover = saturate(inside / soft + 0.5);
        // White lines along the asphalt's edges, 12 cm wide.
        float2 paint = float2(0.39, 0.51);
        float2 lined = saturate((inside.rr - paint) / soft.r + 0.5);
        // No edge within reach of the pixel: one look is enough.
        [branch] if ((steps > 1 && any(abs(inside) < min(0.5 * longPx + 0.5 * soft + 0.6, SiteReach - 0.1))) || longPx > 1.5 * SiteReach)
        {
            float4 last = (SiteGround.SampleGrad(GroundColorSampler, from - 0.5 * by, grain.xy, grain.yx) - 0.5) * (2.0 * SiteReach) + rag;
            float4 sum = 0.0; float2 sumLined = 0.0;
            [loop] for (int i = 1; i <= steps; i++)
            {
                float4 next = (SiteGround.SampleGrad(GroundColorSampler, from + (i / (float)steps - 0.5) * by, grain.xy, grain.yx) - 0.5) * (2.0 * SiteReach) + rag;
                sum += SITE_SHARE(float4, last, next, soft);
                sumLined += SITE_SHARE(float2, last.rr - paint, next.rr - paint, soft.rr);
                last = next;
            }
            cover = sum / steps;
            lined = sumLined / steps;
        }
        // Lawns: shorter and paler, with the mower's stripes.
        float stripe = saturate((frac(at.x / 14.0) < 0.5 ? 1.0 : 0.0) * 0.5 + 0.25);
        float stripes = (1.0 - smoothstep(400.0, 2500.0, dist)) * 0.16;
        albedo = lerp(albedo, (lawn * 0.95 + float3(0.006, 0.008, 0.002)) * (1.0 + stripes * (stripe - 0.5)), cover.a);
        // The street lamps' light: the map holds its root.
        float lamps = SiteLamps.SampleGrad(GroundColorSampler, float2(map.x + 0.5, 0.5 - map.y), atX * float2(1, -1) / SiteSize, atY * float2(1, -1) / SiteSize).r;
        SiteLight = 2.0 * lamps * lamps;
        outN = normalize(lerp(outN, r, 0.45 * cover.a));
        // One hard surface over another: gravel, concrete, asphalt.
        [unroll] for (int s = 0; s < 3; s++)
        {
            float share = s == 0 ? cover.g : s == 1 ? cover.b : cover.r;
            [branch] if (share > 0.003)
            {
                float size = s == 0 ? 3.0 : s == 1 ? 4.0 : 3.2;
                float2 uvS = at / size, uvX_ = atX / size, uvY_ = atY / size;
                float3 c; float2 n; float mean; float rough;
                if (s == 0)
                {
                    c = GravelColor.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rgb;
                    n = GravelNormal.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rg;
                    mean = SiteMeans.x; rough = 0.95;
                }
                else if (s == 1)
                {
                    c = ConcreteColor.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rgb;
                    n = ConcreteNormal.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rg;
                    mean = SiteMeans.y; rough = 0.82;
                }
                else
                {
                    c = AsphaltColor.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rgb;
                    n = AsphaltNormal.SampleGrad(GroundColorSampler, uvS, uvX_, uvY_).rg;
                    mean = SiteMeans.z; rough = 0.86;
                }
                float3 tone = lerp(dot(c, float3(0.2126, 0.7152, 0.0722)), c, 0.3) / max(mean, 0.01);
                // Blotches over tens of metres, so that no two stretches look the same.
                float blotch = WindNoise.SampleGrad(WindNoiseSampler, float3(at / 190.0, 0.3 + 0.2 * s), float3(atX / 190.0, 0), float3(atY / 190.0, 0)).r;
                float3 hard;
                if (s == 0)
                {
                    hard = float3(0.225, 0.208, 0.18) * tone * (0.5 + blotch);
                }
                else if (s == 1)
                {
                    // Slabs of 6 m, each its own shade, and the joints between them.
                    float2 slab = at / 6.0;
                    float shade = frac(sin(dot(floor(slab), float2(12.9898, 78.233))) * 43758.5453);
                    float2 edge = (0.5 - abs(frac(slab) - 0.5)) * 6.0;
                    float joint = saturate((0.02 - min(edge.x, edge.y)) / px + 0.5) * saturate(0.06 / px);
                    hard = float3(0.27, 0.262, 0.245) * tone * (0.82 + 0.16 * shade * saturate(3.0 / px) + 0.3 * blotch) * (1.0 - 0.6 * joint);
                }
                else
                {
                    hard = float3(0.06, 0.06, 0.062) * tone * (0.75 + 0.5 * blotch);
                    float line_ = saturate((lined.x - lined.y) / max(share, 0.05));
                    hard = lerp(hard, float3(0.6, 0.6, 0.58), line_ * 0.8 * saturate(tone.g * 1.5));
                }
                albedo = lerp(albedo, hard, share);
                n = (n * 2.0 - 1.0) * wNear;
                outN = normalize(lerp(outN, normalize(r + SiteEast * n.x + SiteNorth * n.y), share));
                LandRough = lerp(LandRough, rough, share);
            }
        }
    }
}
NormalOut = outN;
return albedo;
"""


AERIAL = '/Game/PlanetSim/Aerial'


def import_aerial_textures():
    """The ground from the air (Tools/Content/make_aerial.py): a forest's canopy and open country."""
    for name, file_name in (('T_Aerial_Canopy', 'canopy.png'), ('T_Aerial_Open', 'open.png')):
        import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Aerial', file_name), AERIAL, name, False,
                       unreal.TextureCompressionSettings.TC_BC7, wrap=True)


TILE_EDGE_HLSL = r"""
// 1 where this terrain tile touches a coarser one, 0 from a third of a tile inwards. Finer tiles show
// more bumps than coarser ones, which drew a hard edge between them: near it the finer one fades to
// what the coarser one shows (terrain::ChunkMesh::parentNormals). Beside: terrain::CoarserNeighbours.
const uint beside = (uint)(Beside + 0.5);
float d = 1.0;
[branch] if (beside != 0u)
{
    const float2 p = float2(UV.x - Place.x, Place.y - UV.y) * Place.z, q = 1.0 - p;
    const float4 sides = float4(p.x, q.x, p.y, q.y);
    const float4 corners = float4(length(p), length(float2(q.x, p.y)), length(float2(p.x, q.y)), length(q));
    const float4 onSides = float4(min(beside & uint4(1u, 2u, 4u, 8u), 1u)), onCorners = float4(min(beside & uint4(16u, 32u, 64u, 128u), 1u));
    const float4 m = min(lerp(1.0, sides, onSides), lerp(1.0, corners, onCorners));
    d = min(min(m.x, m.y), min(m.z, m.w));
}
return 1.0 - smoothstep(0.0, 0.35, d);
"""

TILE_NORMAL_HLSL = r"""
// The mesh's normal, and towards a coarser tile the one its parent has here. Across is the part of
// the parent's normal at right angles to this one's (it comes in the vertices' tangents).
const float3 n = normalize(Own);
return lerp(n, normalize(n * sqrt(saturate(1.0 - dot(Across, Across))) + Across), Edge);
"""


def tile_edge(material, uv, x, y):
    """How near a pixel is to a coarser terrain tile (0 to 1)."""
    place = node(material, unreal.MaterialExpressionVectorParameter, x - 300, y, parameter_name='TilePlace',
                 use_custom_primitive_data=True, primitive_data_index=8)
    return custom_node(material, TILE_EDGE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                       [('UV', uv, ''), ('Place', place, ''), ('Beside', place, 'A')], x, y, 'Beside a coarser tile')


def terrain_surface(material, macro, water, vertex, wind_noise, uv, land_rough, edge):
    """The custom node that adds relief, ground detail and waves to M_Terrain."""
    world = node(material, unreal.MaterialExpressionWorldPosition, -2600, 1200)
    actor = node(material, unreal.MaterialExpressionActorPositionWS, -2600, 1320)
    radial_world = node(material, unreal.MaterialExpressionSubtract, -2400, 1250)
    link(world, '', radial_world, 'A')
    link(actor, '', radial_world, 'B')
    radial_local = node(material, unreal.MaterialExpressionTransform, -2200, 1250,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(radial_world, '', radial_local, ['', 'Input'])
    normal_local = node(material, unreal.MaterialExpressionTransform, -2200, 1400,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(node(material, unreal.MaterialExpressionVertexNormalWS, -2600, 1400), '', normal_local, ['', 'Input'])
    across_local = node(material, unreal.MaterialExpressionTransform, -2200, 1480,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(node(material, unreal.MaterialExpressionVertexTangentWS, -2600, 1480), '', across_local, ['', 'Input'])
    mesh_normal = custom_node(material, TILE_NORMAL_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                              [('Own', normal_local, ''), ('Across', across_local, ''), ('Edge', edge, '')], -2000, 1440, 'Mesh normal')
    # How much the vertices, not the textures, decide the shading: this tile's and its parent's.
    tile_near = node(material, unreal.MaterialExpressionVectorParameter, -2600, 1560, parameter_name='TileNear',
                     use_custom_primitive_data=True, primitive_data_index=12)
    near = node(material, unreal.MaterialExpressionLinearInterpolate, -2200, 1560)
    link(tile_near, 'R', near, 'A')
    link(tile_near, 'G', near, 'B')
    link(edge, '', near, 'Alpha')
    # Detail position: the pixel in the chunk (full float precision) plus the chunk's
    # offset from its snapped detail origin (custom primitive data 0-2, metres).
    chunk_offset = node(material, unreal.MaterialExpressionVectorParameter, -2600, 1650, parameter_name='ChunkOffset',
                        use_custom_primitive_data=True, primitive_data_index=0)
    relief = texture_parameter(material, 'ReliefMap', BODIES + '/Moon/T_Moon_Relief_F0', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -2400, 1850)
    link_input(uv, '', relief, ['Coordinates', 'UVs'])
    # Where forests, dry steppe and dune seas are (planetgen's surface map; Earth only).
    surface_map = texture_parameter(material, 'SurfaceMap', BODIES + '/Earth/T_Earth_Surface_F0', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -2400, 1950)
    link_input(uv, '', surface_map, ['Coordinates', 'UVs'])

    def texture_object(name, set_name, kind, sampler, y):
        texture = assets.load_asset(surface_path(set_name, kind)) if assets.does_asset_exist(surface_path(set_name, kind)) else None
        expression = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, y, parameter_name=name, sampler_type=sampler)
        if texture:
            expression.set_editor_property('texture', texture)
        return expression

    def aerial_texture(name, asset, y):
        expression = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, y, parameter_name=name,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        if assets.does_asset_exist(AERIAL + '/' + asset):
            expression.set_editor_property('texture', assets.load_asset(AERIAL + '/' + asset))
        return expression

    # From the eye towards the pixel, body-fixed.
    camera = node(material, unreal.MaterialExpressionCameraVectorWS, -2600, 3000)
    to_pixel = node(material, unreal.MaterialExpressionMultiply, -2450, 3000, const_b=-1.0)
    link(camera, '', to_pixel, 'A')
    view_local = node(material, unreal.MaterialExpressionTransform, -2200, 3000,
                      transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                      transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(to_pixel, '', view_local, ['', 'Input'])
    sea_waves = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, 2620, parameter_name='SeaWaves',
                     sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if assets.does_asset_exist(SEA + '/T_SeaWaves'):
        sea_waves.set_editor_property('texture', assets.load_asset(SEA + '/T_SeaWaves'))

    luminance = surface_luminance()
    inputs = [('Macro', macro, ''), ('Water', water, ''), ('Near', near, ''), ('MeshNormal', mesh_normal, ''), ('Radial', radial_local, ''),
              ('LocalPos', to_local(material, world, -2400, 1550), ''), ('ChunkOffset', chunk_offset, ''),
              ('ShoreWidth', chunk_offset, 'A'), ('RadialWorld', radial_world, ''),
              ('Coast', vertex, 'R'), ('BodyRadius', scalar(material, 'BodyRadius', 1737400.0, -2600, 1750), ''),
              ('ReliefRGB', relief, 'RGB'), ('SurfaceRGBA', surface_map, 'RGBA'),
              ('Dist', node(material, unreal.MaterialExpressionPixelDepth, -2600, 2000), ''),
              ('Time', node(material, unreal.MaterialExpressionTime, -2600, 2100), ''),
              ('GroundColor', texture_object('GroundColor', 'Ground054', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2200), ''),
              ('GroundNormal', texture_object('GroundNormal', 'Ground054', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2300), ''),
              ('RockColor', texture_object('RockColor', 'Rock030', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2400), ''),
              ('RockNormal', texture_object('RockNormal', 'Rock030', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2500), ''),
              ('DryColor', texture_object('DryColor', 'Ground091', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2520), ''),
              ('DryNormal', texture_object('DryNormal', 'Ground091', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2540), ''),
              ('SandColor', texture_object('SandColor', 'Ground097', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2560), ''),
              ('SandNormal', texture_object('SandNormal', 'Ground097', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2580), ''),
              ('AerialCanopy', aerial_texture('AerialCanopy', 'T_Aerial_Canopy', 2590), ''),
              ('AerialOpen', aerial_texture('AerialOpen', 'T_Aerial_Open', 2600), ''),
              ('DryMean', scalar(material, 'DryMean', luminance['Ground091'], -2000, 2320), ''),
              ('SandMean', scalar(material, 'SandMean', luminance['Ground097'], -2000, 2340), ''),
              ('ForestFrom', scalar(material, 'ForestFrom', 300.0, -2000, 2360), ''),
              # The trees' canopy from beyond them (their leaf colours, shaded): conifers and broadleaf.
              ('CanopyCold', vector(material, 'CanopyCold', unreal.LinearColor(0.030, 0.052, 0.034, 1.0), -2000, 2380), ''),
              ('CanopyWarm', vector(material, 'CanopyWarm', unreal.LinearColor(0.048, 0.080, 0.030, 1.0), -2000, 2390), ''),
              ('GroundMean', scalar(material, 'GroundMean', luminance['Ground054'], -2000, 2200), ''),
              ('RockMean', scalar(material, 'RockMean', luminance['Rock030'], -2000, 2300), ''),
              ('RockTint', vector(material, 'RockTint', unreal.LinearColor(1.0, 1.0, 1.0, 1.0), -2000, 2400), ''),
              ('DetailStrength', scalar(material, 'DetailStrength', 0.8, -2000, 2500), ''),
              ('NormalStrength', scalar(material, 'NormalStrength', 0.8, -2000, 2600), ''),
              ('TileSize', scalar(material, 'TileSize', 4.0, -2000, 2700), ''),
              ('ReliefStrength', scalar(material, 'ReliefStrength', 0.0, -2000, 2800), ''),
              ('SnowLine', scalar(material, 'SnowLine', 1.0e6, -2000, 2900), ''),
              ('Waves', scalar(material, 'Waves', 0.0, -2000, 3000), ''),
              ('ViewDir', view_local, ''),
              ('SeaWaves', sea_waves, ''),
              ('SeaWind', weather_texture_object(material, 'SeaWind', -2400, 2750), ''),
              ('WindNoise', volume_texture_object(material, wind_noise, -2400, 2900), ''),
              ('SeaWindScale', scalar(material, 'SeaWindScale', 1.0, -2000, 3100), ''),
              ('LandRoughness', land_rough, '')]
    # Gullies too fine for a chunk's vertices (terrain::ErosionNoise, gridded): where the next octave
    # goes and how strong (TexCoord 1-2), the chunk's detail origin in periods and its vertex spacing
    # (custom primitive data 4-7) and the settings (ACelestialBodyActor::BuildMaterials).
    gully_xy = node(material, unreal.MaterialExpressionTextureCoordinate, -2800, 4600, coordinate_index=1)
    gully_zw = node(material, unreal.MaterialExpressionTextureCoordinate, -2800, 4700, coordinate_index=2)
    gully_along = node(material, unreal.MaterialExpressionAppendVector, -2600, 4650)
    link(gully_xy, '', gully_along, 'A')
    link(gully_zw, '', gully_along, 'B')
    inputs.append(('GullyAlong', gully_along, ''))
    chunk_cell = node(material, unreal.MaterialExpressionVectorParameter, -2600, 4800, parameter_name='ChunkCell',
                      use_custom_primitive_data=True, primitive_data_index=4)
    inputs.append(('ChunkCell', chunk_cell, ''))
    # Towards a coarser tile the gullies start from its vertices' spacing, twice as wide.
    widening = node(material, unreal.MaterialExpressionAdd, -2400, 4900, const_b=1.0)
    link(edge, '', widening, 'A')
    inputs.append(('ChunkSpacing', multiply(material, chunk_cell, 'A', widening, '', -2250, 4850), ''))
    for index, (name, value) in enumerate((('GullyOctaves', 0.0), ('GullyWavelength', 2048.0), ('GullyAmplitude', 85.0),
                                           ('GullyPersistence', 0.44), ('GullySharpness', 0.35), ('GullySteer', 1.0), ('GullySalt', 0.0))):
        inputs.append((name, scalar(material, name, value, -2000, 4600 + 100 * index), ''))
    inputs.append(('GullyDistance', scalar(material, 'GullyDistance', 15000.0, -2000, 5400), ''))
    # The launch site (ACelestialBodyActor::SetSite): where it is, its ground map and what that shows.
    ground_map = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, 3300, parameter_name='SiteGround',
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if assets.does_asset_exist(SITE_MODELS + '/T_SiteGround'):
        ground_map.set_editor_property('texture', assets.load_asset(SITE_MODELS + '/T_SiteGround'))
    inputs.append(('SiteGround', ground_map, ''))
    lamp_map = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, 3350, parameter_name='SiteLamps',
                    sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    if assets.does_asset_exist(SITE_MODELS + '/T_SiteLamps'):
        lamp_map.set_editor_property('texture', assets.load_asset(SITE_MODELS + '/T_SiteLamps'))
    inputs.append(('SiteLamps', lamp_map, ''))
    for index, (name, set_name) in enumerate((('Gravel', SITE_GRAVEL), ('Concrete', SITE_CONCRETE), ('Asphalt', SITE_ASPHALT))):
        inputs.append((name + 'Color', texture_object(name + 'Color', set_name, 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 3400 + 200 * index), ''))
        inputs.append((name + 'Normal', texture_object(name + 'Normal', set_name, 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 3500 + 200 * index), ''))
    inputs.append(('SiteMeans', node(material, unreal.MaterialExpressionConstant3Vector, -2000, 3300, constant=unreal.LinearColor(
        luminance[SITE_GRAVEL], luminance[SITE_CONCRETE], luminance[SITE_ASPHALT], 1.0)), ''))
    for index, name in enumerate(('SitePlace', 'SiteOrigin', 'SiteEast', 'SiteNorth', 'SiteCentre')):
        inputs.append((name, vector(material, name, unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -2000, 3400 + 200 * index), ''))
    inputs.append(('SiteSize', scalar(material, 'SiteSize', 0.0, -2000, 4400), ''))
    inputs.append(('SiteReach', scalar(material, 'SiteReach', 8.0, -2000, 4500), ''))
    code = TERRAIN_HLSL
    if os.environ.get('PLANETSIM_NO_GULLIES') == '1':  # to measure what the gullies' code costs by being there
        start = code.index('[branch] if (GullyOctaves > 0.5')
        code = code[:start] + code[code.index('float wNear = ', start):]
    surface = custom_node(material, code, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [], -1200, 1500, 'Terrain surface')
    output = unreal.CustomOutput()
    output.set_editor_property('output_name', 'NormalOut')
    output.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    rough = unreal.CustomOutput()
    rough.set_editor_property('output_name', 'SeaRough')
    rough.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    land = unreal.CustomOutput()
    land.set_editor_property('output_name', 'LandRough')
    land.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    lamplight = unreal.CustomOutput()
    lamplight.set_editor_property('output_name', 'SiteLight')
    lamplight.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    surface.set_editor_property('additional_outputs', [output, rough, land, lamplight])
    custom_inputs = []
    for name, _, _ in inputs:
        custom_input = unreal.CustomInput()
        custom_input.set_editor_property('input_name', name)
        custom_inputs.append(custom_input)
    surface.set_editor_property('inputs', custom_inputs)
    for name, source, out in inputs:
        link(source, out, surface, name)
    return surface


TERRAIN_LOOKS = {
    # body: ground set, rock set, rock tint, snow line (m), waves, detail strength, tile size (m, divides 4096)
    'Moon': ('Ground054', 'Rock030', (1.0, 1.0, 1.0), 1.0e6, 0.0, 0.8, 4.0),
    'Mars': ('Ground097', 'Rock029', (1.0, 0.88, 0.78), 1.0e6, 0.0, 0.8, 4.0),
    'Earth': ('Grass004', 'Rock030', (0.95, 0.93, 0.9), 3800.0, 1.0, 0.9, 8.0),
    'Rocky': ('Ground054', 'Rock030', (1.0, 1.0, 1.0), 1.0e6, 0.0, 0.8, 4.0),
}


def make_terrain_instances(parent):
    folder = FOLDER + '/Terrain'
    if not assets.does_directory_exist(folder):
        assets.make_directory(folder)
    luminance = surface_luminance()
    for body, (ground, rock, tint, snow_line, waves, strength, tile) in TERRAIN_LOOKS.items():
        name = 'MI_Terrain_' + body
        path = folder + '/' + name
        if assets.does_asset_exist(path):
            assets.delete_asset(path)
        instance = tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(instance, parent)
        for parameter, set_name, kind in (('GroundColor', ground, 'Color'), ('GroundNormal', ground, 'Normal'),
                                          ('RockColor', rock, 'Color'), ('RockNormal', rock, 'Normal')):
            texture = assets.load_asset(surface_path(set_name, kind))
            if texture:
                mel.set_material_instance_texture_parameter_value(instance, parameter, texture)
        for parameter, value in (('GroundMean', luminance[ground]), ('RockMean', luminance[rock]), ('SnowLine', snow_line),
                                 ('Waves', waves), ('DetailStrength', strength), ('TileSize', tile)):
            mel.set_material_instance_scalar_parameter_value(instance, parameter, value)
        mel.set_material_instance_vector_parameter_value(instance, 'RockTint', unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
        mel.update_material_instance(instance)
        assets.save_asset(path, only_if_is_dirty=False)
        log('saved ' + path)


TWILIGHT_HLSL = r"""
// Past the terminator only the sky lights the ground, fading as the Sun sinks (by about
// a factor e every 1.5 degrees). The sky light is captured where the camera is, so this
// is relative to the camera's own twilight: from a sunlit orbit the night side goes
// dark; on the ground at dusk the (already dim) capture is left alone.
float e = asin(clamp(dot(normalize(N), normalize(S)), -1.0, 1.0)) * 57.29578;
float t = e >= 0.0 ? 1.0 : exp(e / 1.5);
return saturate(t / max(CameraTwilight, 0.02));
"""


LIGHTS_HLSL = r"""
// City lights: on as the Sun goes 1-6 degrees below the horizon, sodium orange in the
// dim outskirts to warm white in bright centres. CityLights (PsWorldParam) scales them. The map's
// pixels are 3 km wide: from near by that is a glow of the ground, so it fades out there.
float e = asin(clamp(dot(normalize(N), normalize(S)), -1.0, 1.0)) * 57.29578;
float night = 1.0 - smoothstep(-6.0, -1.0, e);
float l = Lights * Lights;
return lerp(float3(1.0, 0.55, 0.22), float3(1.0, 0.86, 0.66), l) * l * night * Amount * CityLights * smoothstep(3.0, 25.0, length(FromCamera));
"""


LAMPLIGHT_HLSL = r"""
// The launch site's street lamps on the ground, on when ASiteActor::UpdateLights turns them on.
float e = asin(clamp(dot(normalize(N), normalize(S)), -1.0, 1.0)) * 57.29578;
Albedo = lerp(Albedo, dot(Albedo, 0.3333), 0.55);  // sodium light shows little colour
return Albedo * 0.3183 * float3(1.0, 0.8, 0.54) * (LampLux * SiteLight * (1.0 - smoothstep(-1.0, 6.0, e)));
"""


SEA = '/Game/PlanetSim/Sea'

FACE_UV_HLSL = r"""
// Where the pixel is on its cube face (see TerrainCore/CubeSphere.h), from its place on the
// body. The mesh's own coordinates are half floats, whose steps reach 1/2048 of a face: 4.9 km
// on Earth, which showed as square patches from below about 50 km.
float3 d = float3(Radial.x, -Radial.y, Radial.z);
float3 n, a, b;
if (Face < 0.5)      { n = float3(1, 0, 0);  a = float3(0, 1, 0);  b = float3(0, 0, 1); }
else if (Face < 1.5) { n = float3(-1, 0, 0); a = float3(0, -1, 0); b = float3(0, 0, 1); }
else if (Face < 2.5) { n = float3(0, 1, 0);  a = float3(-1, 0, 0); b = float3(0, 0, 1); }
else if (Face < 3.5) { n = float3(0, -1, 0); a = float3(1, 0, 0);  b = float3(0, 0, 1); }
else if (Face < 4.5) { n = float3(0, 0, 1);  a = float3(0, 1, 0);  b = float3(-1, 0, 0); }
else                 { n = float3(0, 0, -1); a = float3(0, 1, 0);  b = float3(1, 0, 0); }
float2 uv = atan(float2(dot(d, a), dot(d, b)) / max(dot(d, n), 1e-3 * length(d))) * (4.0 / 3.14159265);
return 0.5 + 0.5 * float2(uv.x, -uv.y);
"""


def face_uv(material, x, y):
    world = node(material, unreal.MaterialExpressionWorldPosition, x - 800, y)
    actor = node(material, unreal.MaterialExpressionActorPositionWS, x - 800, y + 120)
    radial_world = node(material, unreal.MaterialExpressionSubtract, x - 600, y + 50)
    link(world, '', radial_world, 'A')
    link(actor, '', radial_world, 'B')
    radial = node(material, unreal.MaterialExpressionTransform, x - 400, y + 50,
                  transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                  transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(radial_world, '', radial, ['', 'Input'])
    return custom_node(material, FACE_UV_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT2,
                       [('Radial', radial, ''), ('Face', scalar(material, 'Face', 0.0, x - 400, y + 200), '')], x, y, 'Face coordinates')

WATER_HLSL = r"""
// The waterline is where the mask crosses one half, one pixel wide: from the colour map's
// alpha far away, from the vertices' distance to the shore up close.
float m = lerp(MapWater, VertexWater, OwnShore);
return saturate((m - 0.5) / clamp(fwidth(m) * 1.3, 0.004, 1.0) + 0.5) * Amount;
"""


def camera_relative_km(material, x, y):
    """Where the pixel is, km from the camera."""
    world = node(material, unreal.MaterialExpressionWorldPosition, x, y, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
    km = node(material, unreal.MaterialExpressionMultiply, x + 200, y, const_b=1e-5)
    link(world, '', km, 'A')
    return km


def sun_shadow_inputs(material, collection, x, y):
    """What SunShadow.ush needs about the Sun and the bodies in front of it."""
    return [('FromCamera', camera_relative_km(material, x, y), ''),
            ('ToSun', collection_parameter(material, collection, 'SunDirection', x, y + 100, rgb=True), ''),
            ('SunRadius', collection_parameter(material, collection, 'SunRadius', x, y + 200), ''),
            ('OccluderA', collection_parameter(material, collection, 'OccluderA', x, y + 300), ''),
            ('OccluderB', collection_parameter(material, collection, 'OccluderB', x, y + 400), ''),
            ('Here', collection_parameter(material, collection, 'EclipseHere', x, y + 500), '')]


SUNLIT_CALL = 'return PSSunlit(FromCamera, ToSun, SunRadius, OccluderA, OccluderB, Here);'


def make_sun_shadow(collection):
    """A light function for the Sun: eclipses, and night behind a moon without air."""
    material, path = new_material('M_SunShadow')
    material.set_editor_property('material_domain', unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    sunlit = custom_node(material, SUNLIT_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                         sun_shadow_inputs(material, collection, -900, 0), -300, 0, 'Sunlit')
    sunlit.set_editor_property('include_file_paths', ['/PlanetSim/Public/SunShadow.ush'])
    to_property(sunlit, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


NIGHT_LIGHT_HLSL = r"""
// Which: 1 the Earth's surface (moonlight), 2 the Moon's (earthshine, and the red of a lunar eclipse).
if (Which < 0.5) return float3(0, 0, 0);
bool moon = Which > 1.5;
return Albedo * 0.3183 * PSNightLight(Normal, FromCamera, ToSun, SunRadius, moon ? EarthShine : MoonShine,
    moon ? float3(0.72, 0.87, 1.15) : float3(0.8, 0.95, 1.15), moon ? Ember : 0.0, EarthBody);
"""


def make_terrain(collection, volumes):
    """Planet surface. Vertex colour, from the chunk mesh: R water (one half at the shore),
    B brightness variation, G the parent tile's, A whether R or the colour map's alpha
    draws the waterline. The tangents carry the parent tile's normal (TILE_NORMAL_HLSL)."""
    material, path = new_material('M_Terrain')
    uv = face_uv(material, -1700, -300)
    color = texture_parameter(material, 'ColorMap', BODIES + '/Moon/T_Moon_Color_F0', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1400, -300)
    link_input(uv, '', color, ['Coordinates', 'UVs'])
    vertex = node(material, unreal.MaterialExpressionVertexColor, -1400, 100)
    tint = vector(material, 'Tint', unreal.LinearColor(1.0, 1.0, 1.0, 1.0), -1400, 300)
    water_amount = scalar(material, 'WaterAmount', 0.0, -1400, 450)
    land_rough = scalar(material, 'LandRoughness', 0.92, -1400, 550)
    shade_amount = scalar(material, 'ShadeAmount', 0.35, -1400, 750)
    saturation = scalar(material, 'Saturation', 1.0, -1400, 850)
    water_color = vector(material, 'WaterColor', unreal.LinearColor(0.005, 0.02, 0.042, 1.0), -1400, 950)

    water = custom_node(material, WATER_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                        [('MapWater', color, 'A'), ('VertexWater', vertex, 'R'), ('OwnShore', vertex, 'A'), ('Amount', water_amount, '')],
                        -900, 300, 'Water')

    # Base colour: texture x tint x vertex brightness, desaturated, then water colour close up.
    shade = node(material, unreal.MaterialExpressionLinearInterpolate, -1100, 700)
    low = node(material, unreal.MaterialExpressionOneMinus, -1250, 700)
    link(shade_amount, '', low, '')
    high = node(material, unreal.MaterialExpressionAdd, -1250, 800, const_b=1.0)
    link(shade_amount, '', high, 'A')
    link(low, '', shade, 'A')
    link(high, '', shade, 'B')
    edge = tile_edge(material, uv, -1500, 1100)
    variation = node(material, unreal.MaterialExpressionLinearInterpolate, -1250, 900)
    link(vertex, 'B', variation, 'A')
    link(vertex, 'G', variation, 'B')
    link(edge, '', variation, 'Alpha')
    link(variation, '', shade, 'Alpha')
    base = multiply(material, color, 'RGB', tint, '', -1000, -250)
    base = multiply(material, base, '', shade, '', -850, -200)
    grey = node(material, unreal.MaterialExpressionOneMinus, -1000, 900)
    link(saturation, '', grey, '')
    desaturated = node(material, unreal.MaterialExpressionDesaturation, -700, -200)
    link(base, '', desaturated, '')
    link(grey, '', desaturated, 'Fraction')
    # One sea colour near and far. 'Near' is decided per terrain tile, so a separate colour
    # for near tiles drew straight seams across the sea. The photo's colour keeps the
    # shallows, with deep water as its floor; where the photo shows land but the finer
    # coastline says water, plain water colour.
    floor_water = node(material, unreal.MaterialExpressionMax, -600, -50)
    link(desaturated, '', floor_water, 'A')
    link(water_color, '', floor_water, 'B')
    sea = node(material, unreal.MaterialExpressionLinearInterpolate, -480, -50)
    link(water_color, '', sea, 'A')
    link(floor_water, '', sea, 'B')
    link(color, 'A', sea, 'Alpha')
    final = node(material, unreal.MaterialExpressionLinearInterpolate, -350, -150)
    link(desaturated, '', final, 'A')
    link(sea, '', final, 'B')
    link(water, '', final, 'Alpha')

    # Relief, ground detail, waves: see TERRAIN_HLSL.
    surface = terrain_surface(material, final, water, vertex, volumes.get('T_CloudShape'), uv, land_rough, edge)
    to_property(surface, '', unreal.MaterialProperty.MP_BASE_COLOR)
    normal_world = node(material, unreal.MaterialExpressionTransform, 200, 200,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link_input(surface, 'NormalOut', normal_world, ['', 'Input'])
    to_property(normal_world, '', unreal.MaterialProperty.MP_NORMAL)
    material.set_editor_property('tangent_space_normal', False)
    # Night falls by where on the planet a pixel is, not by its slope (with the surface's normal,
    # waves leaning away from a low Sun went black).
    up_world = node(material, unreal.MaterialExpressionSubtract, 200, 450)
    link(node(material, unreal.MaterialExpressionWorldPosition, 0, 400), '', up_world, 'A')
    link(node(material, unreal.MaterialExpressionActorPositionWS, 0, 450), '', up_world, 'B')
    twilight = custom_node(material, TWILIGHT_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                           [('N', up_world, ''), ('S', collection_parameter(material, collection, 'SunDirection', 0, 500, rgb=True), ''),
                            ('CameraTwilight', collection_parameter(material, collection, 'CameraTwilight', 0, 650), '')], 400, 450, 'Twilight')
    to_property(twilight, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    lights = texture_parameter(material, 'LightsMap', BODIES + '/Earth/T_Earth_Lights_F0', unreal.MaterialSamplerType.SAMPLERTYPE_ALPHA, 0, 800)
    link_input(uv, '', lights, ['Coordinates', 'UVs'])
    glow = custom_node(material, LIGHTS_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                       [('N', up_world, ''), ('S', collection_parameter(material, collection, 'SunDirection', 0, 1000, rgb=True), ''),
                        ('Lights', lights, 'R'), ('Amount', scalar(material, 'LightsAmount', 0.0, 0, 1150), ''),
                        ('CityLights', collection_parameter(material, collection, 'CityLights', 0, 1250), ''),
                        ('FromCamera', camera_relative_km(material, 0, 1320), '')], 400, 900, 'City lights')
    shine = custom_node(material, NIGHT_LIGHT_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                        [('Normal', normal_world, ''), ('Albedo', surface, ''), ('FromCamera', camera_relative_km(material, 0, 1400), ''),
                         ('ToSun', collection_parameter(material, collection, 'SunDirection', 0, 1500, rgb=True), ''),
                         ('SunRadius', collection_parameter(material, collection, 'SunRadius', 0, 1600), ''),
                         ('MoonShine', collection_parameter(material, collection, 'MoonShine', 0, 1700), ''),
                         ('EarthShine', collection_parameter(material, collection, 'EarthShine', 0, 1800), ''),
                         ('EarthBody', collection_parameter(material, collection, 'EarthBody', 0, 1900), ''),
                         ('Which', scalar(material, 'NightLight', 0.0, 0, 2000), ''), ('Ember', scalar(material, 'Ember', 0.3, 0, 2100), '')],
                        400, 1400, 'Light at night')
    shine.set_editor_property('include_file_paths', ['/PlanetSim/Public/SunShadow.ush'])
    lamplight = custom_node(material, LAMPLIGHT_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                            [('N', up_world, ''), ('S', collection_parameter(material, collection, 'SunDirection', 0, 2200, rgb=True), ''), ('Albedo', surface, ''),
                             ('SiteLight', surface, 'SiteLight'), ('LampLux', scalar(material, 'LampLux', 8.0, 0, 2300), '')], 400, 1800, 'Street lamps')
    first = node(material, unreal.MaterialExpressionAdd, 600, 1000)
    link(glow, '', first, 'A')
    link(lamplight, '', first, 'B')
    emissive = node(material, unreal.MaterialExpressionAdd, 750, 1000)
    link(first, '', emissive, 'A')
    link(shine, '', emissive, 'B')
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    roughness = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 350)
    link(surface, 'LandRough', roughness, 'A')
    link(surface, 'SeaRough', roughness, 'B')
    link(water, '', roughness, 'Alpha')
    specular = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 550)
    link(node(material, unreal.MaterialExpressionConstant, -500, 600, r=0.3), '', specular, 'A')
    link(node(material, unreal.MaterialExpressionConstant, -500, 700, r=0.255), '', specular, 'B')  # water reflects 2% head-on
    link(water, '', specular, 'Alpha')
    to_property(roughness, '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)
    make_terrain_instances(material)


SHELL_HLSL = r"""
// Local space is body-fixed with Unreal's mirrored y; cm.
float3 bf = float3(LocalPos.x, -LocalPos.y, LocalPos.z) * 1e-5;
float3 sun = normalize(float3(LocalSun.x, -LocalSun.y, LocalSun.z));
// What a pixel covers there (across the line of sight: the smaller of the two).
float pixelKm = 1.3 * min(length(ddx(bf)), length(ddy(bf)));
return PlanetSimCloudShell(bf, EarthRadiusKm, Time, Drift, sun, CameraTwilight, Cyclone, WeatherMap, WeatherMapSampler, ShapeNoise, ShapeNoiseSampler, pixelKm);
"""


def make_clouds(collection, volumes):
    """The far cloud shell: the same clouds as the volumetric ones (Clouds.ush), flat, beyond ~2000 km."""
    material, path = new_material('M_Clouds')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    world = node(material, unreal.MaterialExpressionWorldPosition, -1600, -100)
    local_sun = node(material, unreal.MaterialExpressionTransform, -1350, 350,
                     transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                     transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(collection_parameter(material, collection, 'SunDirection', -1800, 350, rgb=True), '', local_sun, ['', 'Input'])
    inputs = [('LocalPos', to_local(material, world, -1350, -100), ''),
              ('LocalSun', local_sun, ''),
              ('EarthRadiusKm', collection_parameter(material, collection, 'EarthRadiusKm', -1350, 450), ''),
              ('Time', collection_parameter(material, collection, 'CloudTime', -1350, 550), ''),
              ('Drift', collection_parameter(material, collection, 'CloudDrift', -1800, 650, rgb=True), ''),
              ('CameraTwilight', collection_parameter(material, collection, 'CameraTwilight', -1350, 750), ''),
              ('Cyclone', collection_parameter(material, collection, 'CloudCyclone', -1350, 850), ''),
              ('WeatherMap', weather_texture_object(material, 'WeatherMap', -1350, 50), ''),
              ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -1350, 200), '')]
    cloud = custom_node(material, SHELL_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -900, 0, 'Cloud shell')
    cloud.set_editor_property('include_file_paths', ['/PlanetSim/Public/Clouds.ush'])

    def channel(index, y):
        mask = node(material, unreal.MaterialExpressionComponentMask, -700, y, r=index == 0, g=index == 1, b=index == 2, a=False)
        link(cloud, '', mask, '')
        return mask

    alpha = multiply(material, channel(0, 100), '', scalar(material, 'Fade', 1.0, -700, 250), '', -450, 100)
    # The twilight keeps the night side dark: the sky light is captured where the camera is, in
    # daylight perhaps, and would light clouds all round the Earth.
    light = multiply(material, channel(1, -250), '', channel(2, -150), '', -450, -200)
    to_property(multiply(material, light, '', scalar(material, 'Albedo', 0.95, -450, -300), '', -250, -200), '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(alpha, '', unreal.MaterialProperty.MP_OPACITY)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 300, r=1.0), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 400, r=0.0), '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


def import_site_ground():
    import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Site', 'T_SiteLamps.png'), SITE_MODELS, 'T_SiteLamps', False,
                   unreal.TextureCompressionSettings.TC_GRAYSCALE)
    import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Site', 'T_SiteGround.png'), SITE_MODELS, 'T_SiteGround', False,
                   unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)


def make_rings():
    material, path = new_material('M_Rings')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property('two_sided', True)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -600, 0)
    to_property(vertex, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(vertex, 'A', unreal.MaterialProperty.MP_OPACITY)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 300, r=0.9), '', unreal.MaterialProperty.MP_ROUGHNESS)
    finish(material, path)


# --- Ray-marched effects ----------------------------------------------------------------
#
# The effect meshes only decide which pixels to shade. Each pixel finds its view
# ray in the mesh's local space, intersects it with the analytic volume (a capped
# truncated cone), and only the far side of the volume marches, from the entry
# (or the camera) to the exit or the opaque scene, whichever is nearer. Depth
# testing is off: the march clamps itself to the scene depth instead, so a plume
# going into the ground or past the hull is cut exactly. Samples are jittered per
# pixel and frame; temporal anti-aliasing smooths the rest.

FX_HLSL = r"""
struct FxLib
{
    float Hash(float3 p)
    {
        p = frac(p * 0.3183099 + 0.1);
        p *= 17.0;
        return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
    }
    float Noise(float3 x)
    {
        float3 i = floor(x);
        float3 f = frac(x);
        f = f * f * (3.0 - 2.0 * f);
        float a = lerp(Hash(i), Hash(i + float3(1, 0, 0)), f.x);
        float b = lerp(Hash(i + float3(0, 1, 0)), Hash(i + float3(1, 1, 0)), f.x);
        float c = lerp(Hash(i + float3(0, 0, 1)), Hash(i + float3(1, 0, 1)), f.x);
        float d = lerp(Hash(i + float3(0, 1, 1)), Hash(i + float3(1, 1, 1)), f.x);
        return lerp(lerp(a, b, f.y), lerp(c, d, f.y), f.z);
    }
    // Ray o + t d against the solid truncated cone r <= A + B x, 0 <= x <= L.
    bool Cone(float3 o, float3 d, float A, float B, float L, out float t0, out float t1)
    {
        t0 = 1e30;
        t1 = -1e30;
        float k = A + B * o.x;
        float qa = d.y * d.y + d.z * d.z - B * B * d.x * d.x;
        float qb = 2.0 * (o.y * d.y + o.z * d.z - B * d.x * k);
        float qc = o.y * o.y + o.z * o.z - k * k;
        if (abs(qa) > 1e-9)
        {
            float disc = qb * qb - 4.0 * qa * qc;
            if (disc >= 0.0)
            {
                float sq = sqrt(disc);
                float ta = (-qb - sq) / (2.0 * qa);
                float tb = (-qb + sq) / (2.0 * qa);
                float xa = o.x + ta * d.x;
                float xb = o.x + tb * d.x;
                if (xa >= 0.0 && xa <= L && A + B * xa >= 0.0) { t0 = min(t0, ta); t1 = max(t1, ta); }
                if (xb >= 0.0 && xb <= L && A + B * xb >= 0.0) { t0 = min(t0, tb); t1 = max(t1, tb); }
            }
        }
        if (abs(d.x) > 1e-9)
        {
            float tc = -o.x / d.x;
            float2 q = o.yz + tc * d.yz;
            if (dot(q, q) <= A * A) { t0 = min(t0, tc); t1 = max(t1, tc); }
            tc = (L - o.x) / d.x;
            q = o.yz + tc * d.yz;
            float RL = A + B * L;
            if (dot(q, q) <= RL * RL) { t0 = min(t0, tc); t1 = max(t1, tc); }
        }
        return t1 > t0;
    }
    float Jitter(float2 pixel)
    {
        pixel += float2(5.588238, 5.588238) * float(View.StateFrameIndexMod8);
        return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    }
};
FxLib F;
"""

# The flame itself is Shaders/Public/Plume.ush (Tools/CloudLab/plume.hlsl draws it outside Unreal).
PLUME_HLSL = r"""
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float t0, t1;
if (!PSPCone(o, d, Rb0, (Rb1 - Rb0) / Len, Len, t0, t1)) return float4(0, 0, 0, 0);
if (tp < 0.5 * (t0 + t1)) return float4(0, 0, 0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float4(0, 0, 0, 0);
float2 pixel = Parameters.SvPosition.xy + 5.588238 * float(View.StateFrameIndexMod8);
float jitter = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
FPSPlume P;
P.R0 = R0; P.R1 = R1; P.Len = Len; P.Expo = Expo; P.Rb0 = Rb0; P.Rb1 = Rb1;
P.Lambda = Lambda; P.Cells = Cells; P.CellVis = CellVis; P.MachDisk = MachDisk; P.Rj = Rj;
P.FlameK = FlameK; P.ShockK = ShockK; P.Turb = Turb; P.Soot = Soot; P.Opaque = Opaque;
P.Seed = Seed; P.FlowSpeed = FlowSpeed; P.Time = fmod(Time, 600.0);
P.RingCount = RingCount; P.RingRadius = RingRadius; P.NozzleRadius = NozzleRadius; P.JoinLength = JoinLength;
P.Vacuum = Vacuum; P.Cut = Cut; P.Wall = Wall;
P.FlameColor = FlameColor; P.CoreColor = CoreColor; P.ShockColor = ShockColor;
float4 plume = PlanetSimPlume(P, o, d, ta, tb, (int)Steps, jitter);
return float4(plume.rgb * Bright, plume.a);
"""

# The reentry glow is Shaders/Public/Reentry.ush (Tools/CloudLab/reentry.hlsl draws it outside Unreal), drawn round
# the craft's outline (FlowMap, a texture the game fills in).
PLASMA_HLSL = r"""
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
FPSReentry P;
P.Half = Box.xy; P.Length = Box.z; P.Thick = Box.w; P.Wake = Wake; P.Strength = Strength;
P.Seed = Seed; P.Time = fmod(Time, 600.0);
P.HotColor = HotColor; P.MidColor = MidColor; P.WakeColor = WakeColor;
float t0, t1;
if (!PSRBox(P, o, d, t0, t1)) return float4(0, 0, 0, 0);
if (tp < 0.5 * (t0 + t1)) return float4(0, 0, 0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float4(0, 0, 0, 0);
float2 pixel = Parameters.SvPosition.xy + 5.588238 * float(View.StateFrameIndexMod8);
float jitter = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 0.5;
float4 glow = PlanetSimReentry(P, o, d, ta, tb, (int)Steps, jitter, FlowMap, FlowMapSampler, Swirl, SwirlSampler);
return float4(glow.rgb * Bright, glow.a);
"""

VAPOR_HLSL = FX_HLSL + r"""
// A condensation cloud round a shoulder: local space of a unit cylinder, x 0..1 downstream,
// radius 1. It starts sharply at the shoulder, widens away from the skin (Body: its radius) and
// ends raggedly where the pressure comes back. x: opacity, y: brightness.
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float t0, t1;
if (!F.Cone(o, d, 1.0, 0.0, 1.0, t0, t1)) return float2(0, 0);
if ((tp < 0.5 * (t0 + t1)) == (t0 <= 0.0)) return float2(0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float2(0, 0);
float time = fmod(Time, 600.0);
const int N = 14;
float dt = (tb - ta) / N;
float along = ta + dt * F.Jitter(Parameters.SvPosition.xy);
float through = 1.0, light = 0.0;
for (int i = 0; i < N; i++, along += dt)
{
    float3 q = o + along * d;
    float s = saturate(q.x);
    float r = length(q.yz);
    float outer = lerp(Body, 1.0, pow(s, 0.6));
    [branch] if (r > outer || r < 0.97 * Body) continue;
    // Drawn out along the flow, which carries it.
    float3 nq = float3(s * Aspect * 1.4 - time * 2.2, q.yz * 4.0) + Seed;
    float n = 0.5 * F.Noise(nq) + 0.3 * F.Noise(nq * 2.3 + 5.1) + 0.2 * F.Noise(nq * 5.2 + 1.7);
    float wall = saturate((outer - r) / (0.1 + 0.25 * s));
    float density = saturate(wall * (1.1 - 0.35 * s) - 1.5 * (1.0 - n) * (0.25 + 0.75 * s) + 0.2) * wall;
    density *= smoothstep(0.0, 0.04, s) * (1.0 - smoothstep(0.35, 1.0, s + 0.7 * (0.5 - n)));
    float a = 1.0 - exp(-density * Thick * Intensity * dt);
    float side = dot(q.yz / max(r, 1e-3), normalize(SunDir).yz);
    light += through * a * (0.78 + 0.22 * side);
    through *= 1.0 - a;
}
return float2(1.0 - through, light / max(1.0 - through, 1e-4));
"""
REFRACTION_HLSL = r"""
struct RefractionLib
{
    float2 Offset(float2 radians)
    {
        return radians / (0.00046 * View.ViewSizeAndInvSize.xy / View.ViewResolutionFraction);
    }
};
RefractionLib Refraction;
"""

HAZE_HLSL = FX_HLSL + REFRACTION_HLSL + r"""
// Hot gas mixing with the air, inside a cone along +X: turbulence carried along it bends light.
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float B = (Rb1 - Rb0) / Len;
float t0, t1;
if (!F.Cone(o, d, Rb0, B, Len, t0, t1)) return float2(0, 0);
// One face for each pixel: the near one, or the far one from inside.
if ((tp < 0.5 * (t0 + t1)) == (t0 <= 0.0)) return float2(0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float2(0, 0);
float time = fmod(Time, 600.0);
float2 sum = float2(0, 0);
float dt = (tb - ta) / 4.0;
for (int i = 0; i < 4; i++)
{
    float3 q = o + (ta + (i + 0.5) * dt) * d;
    float s = saturate(q.x / Len);
    float R = Rb0 + B * q.x;
    float r = length(q.yz) / R;
    float w = max(exp(-3.5 * r * r) - 0.031, 0.0) * pow(1.0 - s, 1.5) * saturate(s * 12.0) * min(dt / R, 1.0);
    float3 nq = float3((q.x - time * FlowSpeed) / (1.5 * Size), q.yz / Size) + Seed;
    sum += w * float2(F.Noise(nq) - 0.5, F.Noise(nq.yzx + 17.3) - 0.5);
    nq = nq * 2.6 + 5.1;
    sum += 0.7 * w * float2(F.Noise(nq) - 0.5, F.Noise(nq.yzx + 17.3) - 0.5);
}
// Too small to see from far off.
float pixel = 2.0 / (View.ViewToClip[1][1] * View.ViewSizeAndInvSize.y);
float fade = saturate(Size / (max(ta, 0.1) * 4.0 * pixel) - 0.5);
return Refraction.Offset(Strength * fade * 4.0 * sum);
"""

SHOCK_HLSL = FX_HLSL + REFRACTION_HLSL + r"""
// Two shock waves along +X: the bow shock from the nose (x = 0) and the one off the tail. Light
// bends towards the denser air behind them, most where it grazes them, so they show as thin
// lines. xy: refraction, z: how dark that line is.
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float Bv = (Rb1 - Rb0) / Len;
float t0, t1;
if (!F.Cone(o, d, Rb0, Bv, Len, t0, t1)) return float3(0, 0, 0);
if ((tp < 0.5 * (t0 + t1)) == (t0 <= 0.0)) return float3(0, 0, 0);
float3 bend = float3(0, 0, 0);
float lines = 0.0;
for (int k = 0; k < 2; k++)
{
    float start = k == 0 ? 0.0 : Body;
    float A = (k == 0 ? 0.0 : Radius) - Slope * start;
    float e = A + Slope * o.x;
    float qa = d.y * d.y + d.z * d.z - Slope * Slope * d.x * d.x;
    float qb = 2.0 * (o.y * d.y + o.z * d.z - Slope * d.x * e);
    float qc = o.y * o.y + o.z * o.z - e * e;
    float disc = qb * qb - 4.0 * qa * qc;
    if (disc < 0.0 || abs(qa) < 1e-7) continue;
    for (int i = 0; i < 2; i++)
    {
        float t = (-qb + (i == 0 ? -1.0 : 1.0) * sqrt(disc)) / (2.0 * qa);
        float3 q = o + t * d;
        float r = A + Slope * q.x;
        if (t <= 0.0 || t > tScene || q.x < start || r <= 0.0 || q.x > Len) continue;
        float3 n = normalize(float3(-Slope, q.yz / r));
        float graze = abs(dot(n, d));
        // Weaker with distance from the body, as the wave spreads.
        float fade = pow(saturate(1.0 - q.x / Len), 1.5) / (1.0 + 0.08 * r / Radius) * (k == 0 ? 1.0 : 0.7);
        bend -= n * fade / max(graze, 0.08);
        lines += fade * exp(-graze * graze * 90.0);
    }
}
float3 view = mul(float4(TransformLocalVectorToWorld(Parameters, bend), 0.0), ResolvedView.TranslatedWorldToView).xyz;
return float3(Refraction.Offset(Strength * view.xy), saturate(lines));
"""


def link_input(a, a_out, b, names):
    for name in names:
        if mel.connect_material_expressions(a, a_out, b, name):
            return
    raise RuntimeError('could not connect %s.%s -> %s' % (a.get_name(), a_out, b.get_name()))


def custom_node(material, code, output_type, inputs, x, y, description):
    """A Custom HLSL node; inputs are (name, expression, output) and the code reads them by name."""
    expression = node(material, unreal.MaterialExpressionCustom, x, y)
    expression.set_editor_property('code', code)
    expression.set_editor_property('output_type', output_type)
    expression.set_editor_property('description', description)
    custom_inputs = []
    for name, _, _ in inputs:
        custom_input = unreal.CustomInput()
        custom_input.set_editor_property('input_name', name)
        custom_inputs.append(custom_input)
    expression.set_editor_property('inputs', custom_inputs)
    for name, source, output in inputs:
        link(source, output, expression, name)
    return expression


def whole_vector(material, name, default, x, y):
    """All four values of a vector parameter as one input."""
    parameter = vector(material, name, default, x, y)
    joined = node(material, unreal.MaterialExpressionAppendVector, x + 150, y)
    link(parameter, '', joined, 'A')
    link(parameter, 'A', joined, 'B')
    return joined


def to_local(material, source, x, y, space=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL):
    """World position to the mesh's local space (or one instance's, for instanced meshes)."""
    transform = node(material, unreal.MaterialExpressionTransformPosition, x, y,
                     transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                     transform_type=space)
    link_input(source, '', transform, ['', 'Input'])
    return transform


def ray_inputs(material, x, y):
    """Camera and pixel in the mesh's local space (cm), scene and pixel depth, time."""
    world = node(material, unreal.MaterialExpressionWorldPosition, x, y)
    camera = node(material, unreal.MaterialExpressionCameraPositionWS, x, y + 150)
    return [('Cam', to_local(material, camera, x + 250, y + 150), ''),
            ('Pos', to_local(material, world, x + 250, y), ''),
            ('SceneDepth', node(material, unreal.MaterialExpressionSceneDepth, x, y + 300), ''),
            ('PixelDepth', node(material, unreal.MaterialExpressionPixelDepth, x, y + 420), ''),
            ('Time', node(material, unreal.MaterialExpressionTime, x, y + 520), '')]


def parameter_inputs(material, scalars, vectors, x, y):
    inputs = []
    for i, (name, value) in enumerate(scalars):
        inputs.append((name, scalar(material, name, value, x, y + 90 * i), ''))
    for i, (name, value) in enumerate(vectors):
        inputs.append((name, vector(material, name, unreal.LinearColor(value[0], value[1], value[2], 1.0), x - 300, y + 140 * i), ''))
    return inputs


def new_volume_material(name):
    material, path = new_material(name)
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('disable_depth_test', True)
    return material, path


def make_plume():
    material, path = new_volume_material('M_Plume')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ALPHA_COMPOSITE)  # sooty flames also hide what is behind
    scalars = [('R0', 1.0), ('R1', 1.15), ('Len', 24.0), ('Expo', 1.0), ('Rb0', 1.1), ('Rb1', 1.25), ('Lambda', 4.8), ('Cells', 0.0),
               ('CellVis', 0.0), ('MachDisk', 0.0), ('Rj', 0.8), ('Bright', 1.0), ('FlameK', 1.0), ('ShockK', 1.0), ('Turb', 0.5),
               ('Soot', 0.0), ('Steps', 8.0), ('Seed', 0.0), ('FlowSpeed', 6.0), ('RingCount', 0.0), ('RingRadius', 1.0), ('NozzleRadius', 1.0),
               ('JoinLength', 10.0), ('Vacuum', 0.0), ('Cut', 1.0e6), ('Wall', 1.0e6), ('Opaque', 0.0)]
    vectors = [('FlameColor', (1.0, 0.5, 0.16)), ('CoreColor', (1.0, 0.82, 0.55)), ('ShockColor', (1.0, 0.78, 0.5))]
    inputs = ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, vectors, -900, -400)
    plume = custom_node(material, PLUME_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -500, 0, 'Plume ray march')
    plume.set_editor_property('include_file_paths', ['/PlanetSim/Public/Plume.ush'])
    light = node(material, unreal.MaterialExpressionComponentMask, -250, 0, r=True, g=True, b=True, a=False)
    link(plume, '', light, '')
    hides = node(material, unreal.MaterialExpressionComponentMask, -250, 150, r=False, g=False, b=False, a=True)
    link(plume, '', hides, '')
    to_property(light, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(hides, '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


def make_plasma():
    material, path = new_volume_material('M_Plasma')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ALPHA_COMPOSITE)  # the flames also hide a little of what is behind
    scalars = [('Wake', 30.0), ('Strength', 1.0), ('Bright', 1.0), ('Steps', 20.0), ('Seed', 0.0)]
    vectors = [('HotColor', (1.0, 0.72, 0.42)), ('MidColor', (1.0, 0.36, 0.09)), ('WakeColor', (1.0, 0.27, 0.08))]
    inputs = ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, vectors, -900, -400)
    inputs.append(('Box', whole_vector(material, 'Box', unreal.LinearColor(3.0, 3.0, 3.0, 1.85), -1500, 500), ''))
    for name, texture, y in (('FlowMap', '/T_WeatherBlank', 650), ('Swirl', '/T_CloudShape', 800)):
        expression = node(material, unreal.MaterialExpressionTextureObjectParameter, -1500, y, parameter_name=name,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        if assets.does_asset_exist(NOISE + texture):
            expression.set_editor_property('texture', assets.load_asset(NOISE + texture))
        inputs.append((name, expression, ''))
    plasma = custom_node(material, PLASMA_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -300, 0, 'Plasma ray march')
    plasma.set_editor_property('include_file_paths', ['/PlanetSim/Public/Reentry.ush'])
    light = node(material, unreal.MaterialExpressionComponentMask, -50, 0, r=True, g=True, b=True, a=False)
    link(plasma, '', light, '')
    hides = node(material, unreal.MaterialExpressionComponentMask, -50, 150, r=False, g=False, b=False, a=True)
    link(plasma, '', hides, '')
    to_property(light, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(hides, '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


def make_vapor(collection):
    material, path = new_material('M_Vapor')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('disable_depth_test', True)
    material.set_editor_property('tangent_space_normal', False)
    inputs = ray_inputs(material, -1600, -400) + parameter_inputs(
        material, [('Intensity', 0.0), ('Seed', 0.0), ('Body', 0.42), ('Aspect', 2.0), ('Thick', 7.0)], [], -900, -400)
    # Droplets have no side of their own: the light comes from the Sun's, as if all of it faced the Sun.
    sun = collection_parameter(material, collection, 'SunDirection', -1600, 600, rgb=True)
    local_sun = node(material, unreal.MaterialExpressionTransform, -1200, 600,
                     transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                     transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(sun, '', local_sun, ['', 'Input'])
    inputs.append(('SunDir', local_sun, ''))
    cloud = custom_node(material, VAPOR_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT2, inputs, -600, 200, 'Vapour')
    opacity = node(material, unreal.MaterialExpressionComponentMask, -350, 200, r=True, g=False, b=False, a=False)
    link(cloud, '', opacity, '')
    shade = node(material, unreal.MaterialExpressionComponentMask, -350, 0, r=False, g=True, b=False, a=False)
    link(cloud, '', shade, '')
    to_property(multiply(material, vector(material, 'Color', unreal.LinearColor(0.92, 0.93, 0.95, 1.0), -600, -200), '', shade, '', -200, -100), '',
                unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(opacity, '', unreal.MaterialProperty.MP_OPACITY)
    to_property(sun, '', unreal.MaterialProperty.MP_NORMAL)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 400, r=1.0), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 500, r=0.0), '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


def new_refraction_material(name):
    material, path = new_material(name)
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('refraction_method', unreal.RefractionMode.RM_2D_OFFSET)
    to_property(node(material, unreal.MaterialExpressionConstant3Vector, -300, -300, constant=unreal.LinearColor(0.0, 0.0, 0.0, 1.0)), '',
                unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return material, path


def make_haze():
    material, path = new_refraction_material('M_HeatHaze')
    scalars = [('Len', 50.0), ('Rb0', 2.0), ('Rb1', 8.0), ('Size', 0.6), ('FlowSpeed', 40.0), ('Strength', 0.0), ('Seed', 0.0)]
    haze = custom_node(material, HAZE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT2,
                       ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, [], -900, -400), -300, 0, 'Heat haze')
    to_property(haze, '', unreal.MaterialProperty.MP_REFRACTION)
    to_property(node(material, unreal.MaterialExpressionConstant, -300, 200, r=0.0), '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


def make_shock():
    material, path = new_refraction_material('M_ShockWave')
    scalars = [('Len', 100.0), ('Rb0', 2.0), ('Rb1', 50.0), ('Slope', 0.6), ('Body', 50.0), ('Radius', 2.0), ('Strength', 0.0)]
    shock = custom_node(material, SHOCK_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                        ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, [], -900, -400), -300, 0, 'Shock waves')
    bend = node(material, unreal.MaterialExpressionComponentMask, 0, 0, r=True, g=True, b=False, a=False)
    link(shock, '', bend, '')
    to_property(bend, '', unreal.MaterialProperty.MP_REFRACTION)
    dark = node(material, unreal.MaterialExpressionComponentMask, 0, 150, r=False, g=False, b=True, a=False)
    link(shock, '', dark, '')
    to_property(multiply(material, dark, '', scalar(material, 'Dark', 0.0, 0, 250), '', 200, 150), '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


PART_COLOR_HLSL = r"""
// Texture brightness around the part's own colour.
float lum = dot(Map, float3(0.2126, 0.7152, 0.0722));
float rel = lum / max(MeanLum, 0.01);
float3 albedo = Tint * max(1.0 + (rel - 1.0) * Contrast, 0.0);
// Panels: thin dark seams every SeamU metres around and SeamV along, and each
// panel a slightly different shade.
float2 g = UV / float2(SeamU, SeamV);
float2 cell = floor(g);
float shade = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);
albedo *= 1.0 + Seams * 0.05 * (shade - 0.5);
float2 dm = abs(frac(g + 0.5) - 0.5) * float2(SeamU, SeamV);
float2 aa = max(fwidth(UV), 1e-4);
float2 seam = 1.0 - smoothstep(0.008, 0.008 + aa, dm);
// Welds around the tank (along v) show more than the seams running down it.
albedo *= 1.0 - Seams * max(0.25 * seam.x, 0.5 * seam.y);
// Vertex colours: R how open a place is (dirt stays in the corners), G bare metal (worn edges,
// flanges), B where soot and heat collect.
albedo = lerp(albedo, float3(0.5, 0.5, 0.52) * rel, saturate(Shade.g * Wear));
albedo *= lerp(1.0, Shade.r, 0.45);
// Soot and char: patchy at first (darker texture areas go first), then all over. From a blacker neighbour at
// either end (SootEnds: theirs, and how far it gets, m) it runs along in streaks.
float along = dot(Pos - PartOrigin, PartAxis) * 0.01;
float round0 = UV.x * 3.1, round1 = UV.x * 9.7;
float3 streaks = float3(floor(round0), floor(round0) + 1.0, floor(round1));
float3 marks = frac(sin(streaks * 78.233 + float3(0.0, 0.0, 5.1)) * 43758.5453);
float mark = 0.7 * lerp(marks.x, marks.y, smoothstep(0.0, 1.0, frac(round0))) + 0.3 * marks.z;
float2 reach = exp(-max(float2(along - PartEnds.x, PartEnds.y - along), 0.0) / (SootEnds.z * (0.15 + 1.5 * mark * mark)));
float burnt = Char * lerp(0.35, 1.4, Shade.b) + dot(max(SootEnds.xy - Char, 0.0), reach) * 0.8;
float grime = saturate(burnt * 1.5 - 0.3 + (1.0 - saturate(rel)) * 0.5 * burnt);
// Even white paint reflects at most about 85%.
return lerp(min(albedo, 0.85), float3(0.028, 0.024, 0.02), grime);
"""


PART_HEAT_HLSL = r"""
// The glow of hot skin. Heat: the way the craft moves through the air (world; zero length: heated all round) and the
// part's temperature (K); HeatEnds: its neighbours' temperatures below and above; PartEnds: where its ends are (m).
float hottest = max(Heat.a, max(HeatEnds.x, HeatEnds.y));
if (hottest < 700.0) return float3(0, 0, 0);
float along = dot(Pos - PartOrigin, PartAxis) * 0.01;
float2 joint = exp(-max(float2(along - PartEnds.x, PartEnds.y - along), 0.0) / 0.7);
float K = Heat.a + 0.5 * dot(HeatEnds.xy - Heat.a, joint);
// Hottest where it meets the air and on edges; a little cooler where the surface is dark or sunk in.
float facing = smoothstep(-0.35, 0.75, dot(Normal, Heat.rgb));
K *= lerp(1.0, lerp(0.62, 1.0, facing), saturate(dot(Heat.rgb, Heat.rgb)));
float rel = dot(Map, float3(0.2126, 0.7152, 0.0722)) / max(MeanLum, 0.01);
K *= 0.95 + 0.05 * Shade.b + 0.05 * clamp(rel - 1.0, -1.0, 1.0);
// PlanetSimFx::HeatGlow in short.
float t = saturate((K - 750.0) / 2500.0) * 2.5;
float power = pow(t, 1.7);
float green = pow(saturate((99.47 * log(max(K, 1000.0) * 0.01) - 161.12) / 255.0) * 0.9479 + 0.0521, 2.4);
float blue = pow(saturate((138.52 * log(max(K, 1900.0) * 0.01 - 10.0) - 305.04) / 255.0) * 0.9479 + 0.0521, 2.4);
return float3(1.0, 0.95 * green + 0.02, max(blue, 0.16 * green)) * (3.9 * power / (1.0 + 0.4 * power));
"""


SITE_WEATHER_HLSL = r"""
// Years in the open: blotches over metres, and streaks of dirt and rust that run down (V is up).
float blotch = (dot(Blotches, float3(0.3, 0.6, 0.1)) / GrimeMean - 1.0);
float run = saturate((dot(Streaks, float3(0.3, 0.6, 0.1)) / GrimeMean - 1.02) * 5.0);
float3 c = Base * clamp(1.0 + Grime * 1.6 * blotch, 0.5, 1.4);
return lerp(c, RustColor * dot(Base, float3(0.3, 0.6, 0.1)) * 2.2 + 0.2 * RustColor, run * Rust * saturate(1.3 - Shade.r * 0.5));
"""


def make_part(site=False):
    material, path = emptied_material('M_Site' if site else 'M_Part')
    if site:
        material.set_editor_property('used_with_instanced_static_meshes', True)
    shade = node(material, unreal.MaterialExpressionVertexColor, -1600, -500)
    wear = scalar(material, 'Wear', 1.0, -1600, -350)
    uv = node(material, unreal.MaterialExpressionTextureCoordinate, -1600, 0)
    tile = scalar(material, 'TileScale', 0.5, -1600, 120)
    tiled = multiply(material, uv, '', tile, '', -1400, 60)
    base_map = texture_parameter(material, 'BaseMap', surface_path('Styrofoam004', 'Color'), unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1200, -300)
    normal_map = texture_parameter(material, 'NormalMap', surface_path('Styrofoam004', 'Normal'), unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1200, 0)
    orm_map = texture_parameter(material, 'OrmMap', surface_path('Styrofoam004', 'ORM'), unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -1200, 300)
    for sampler in (base_map, normal_map, orm_map):
        link(tiled, '', sampler, 'UVs')
    tint = vector(material, 'Color', unreal.LinearColor(0.8, 0.8, 0.8, 1.0), -900, -500)
    char = scalar(material, 'Char', 0.0, -900, -380)
    inputs = [('Tint', tint, ''), ('Map', base_map, 'RGB'), ('UV', uv, ''), ('MeanLum', scalar(material, 'MeanLum', 0.83, -900, -260), ''),
              ('Contrast', scalar(material, 'Contrast', 0.3, -900, -180), ''), ('Seams', scalar(material, 'Seams', 0.0, -900, -100), ''),
              ('SeamU', scalar(material, 'SeamU', 2.0, -900, -20), ''), ('SeamV', scalar(material, 'SeamV', 2.5, -900, 60), ''),
              ('Char', char, ''), ('Shade', shade, ''), ('Wear', wear, '')]
    # Where a pixel is on its part, and what its neighbours pass on (AVessel::UpdateHeatGlow).
    place = to_local(material, node(material, unreal.MaterialExpressionWorldPosition, -1600, -900), -1350, -900)
    origin = vector(material, 'PartOrigin', unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -1200, -1000)
    axis = vector(material, 'PartAxis', unreal.LinearColor(0.0, 0.0, 1.0, 0.0), -1200, -1150)
    ends = vector(material, 'PartEnds', unreal.LinearColor(-1000.0, 1000.0, 0.0, 0.0), -1200, -1300)
    inputs += [('Pos', place, ''), ('PartOrigin', origin, ''), ('PartAxis', axis, ''), ('PartEnds', ends, ''),
               ('SootEnds', vector(material, 'SootEnds', unreal.LinearColor(0.0, 0.0, 2.2, 0.0), -1200, -1450), '')]
    base = custom_node(material, PART_COLOR_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -500, -300, 'Part colour')
    if site:
        grime = []
        for name, stretch, y in (('Blotches', (0.045, 0.045), -900), ('Streaks', (0.21, 0.012), -1150)):
            spread = node(material, unreal.MaterialExpressionConstant2Vector, -1600, y, r=stretch[0], g=stretch[1])
            sampler = texture_parameter(material, 'GrimeMap', surface_path('Concrete034', 'Color'), unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1200, y)
            link(multiply(material, uv, '', spread, '', -1400, y), '', sampler, 'UVs')
            grime.append((name, sampler, 'RGB'))
        base = custom_node(material, SITE_WEATHER_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [('Base', base, '')] + grime + [
            ('GrimeMean', scalar(material, 'GrimeMean', surface_luminance()['Concrete034'], -900, -640), ''), ('Grime', scalar(material, 'Grime', 0.5, -900, -720), ''),
            ('Rust', scalar(material, 'Rust', 0.0, -900, -800), ''), ('RustColor', vector(material, 'RustColor', unreal.LinearColor(0.16, 0.075, 0.035, 1.0), -900, -900), ''),
            ('Shade', shade, '')], -250, -500, 'Weathering')
    to_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # Roughness and metalness from the ORM map, tuned per finish; soot is rough and dull.
    soot = node(material, unreal.MaterialExpressionSaturate, -700, 500)
    link(multiply(material, char, '', node(material, unreal.MaterialExpressionConstant, -900, 560, r=1.2), '', -800, 500), '', soot, '')
    rough = node(material, unreal.MaterialExpressionAdd, -700, 300)
    link(multiply(material, orm_map, 'G', scalar(material, 'RoughScale', 0.6, -1000, 620), '', -850, 300), '', rough, 'A')
    link(scalar(material, 'RoughBias', 0.2, -1000, 700), '', rough, 'B')
    rough_lerp = node(material, unreal.MaterialExpressionLinearInterpolate, -400, 300)
    rough_clamped = node(material, unreal.MaterialExpressionSaturate, -550, 300)
    link(rough, '', rough_clamped, '')
    link(rough_clamped, '', rough_lerp, 'A')
    link(node(material, unreal.MaterialExpressionConstant, -550, 380, r=0.92), '', rough_lerp, 'B')
    link(soot, '', rough_lerp, 'Alpha')
    to_property(rough_lerp, '', unreal.MaterialProperty.MP_ROUGHNESS)

    metal = node(material, unreal.MaterialExpressionAdd, -700, 800)
    link(multiply(material, orm_map, 'B', scalar(material, 'MetalScale', 0.0, -1000, 820), '', -850, 800), '', metal, 'A')
    link(scalar(material, 'MetalBias', 0.0, -1000, 900), '', metal, 'B')
    bared = node(material, unreal.MaterialExpressionAdd, -620, 800)
    link(metal, '', bared, 'A')
    link(multiply(material, shade, 'G', wear, '', -800, 960), '', bared, 'B')
    metal_clamped = node(material, unreal.MaterialExpressionSaturate, -550, 800)
    link(bared, '', metal_clamped, '')
    unsooted = node(material, unreal.MaterialExpressionOneMinus, -550, 900)
    link(soot, '', unsooted, '')
    to_property(multiply(material, metal_clamped, '', unsooted, '', -400, 800), '', unreal.MaterialProperty.MP_METALLIC)

    flat = node(material, unreal.MaterialExpressionConstant3Vector, -900, 1000, constant=unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    normal = node(material, unreal.MaterialExpressionLinearInterpolate, -400, 1000)
    link(flat, '', normal, 'A')
    link(normal_map, 'RGB', normal, 'B')
    link(scalar(material, 'NormalStrength', 0.5, -900, 1100), '', normal, 'Alpha')
    to_property(normal, '', unreal.MaterialProperty.MP_NORMAL)

    ao = node(material, unreal.MaterialExpressionLinearInterpolate, -400, 1200)
    link(node(material, unreal.MaterialExpressionConstant, -600, 1200, r=1.0), '', ao, 'A')
    link(orm_map, 'R', ao, 'B')
    link(node(material, unreal.MaterialExpressionConstant, -600, 1280, r=0.6), '', ao, 'Alpha')
    to_property(multiply(material, ao, '', shade, 'R', -250, 1200), '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    # The skin's black-body glow, and a nozzle's own while it burns (where the heat collects).
    heat = node(material, unreal.MaterialExpressionPower, -700, 1500, const_exponent=2.0)
    link(shade, 'B', heat, 'Base')
    glow = node(material, unreal.MaterialExpressionAdd, -250, 1400)
    link(vector(material, 'Emissive', unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -700, 1400), '', glow, 'A')
    link(multiply(material, vector(material, 'HotGlow', unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -700, 1650), '', heat, '', -450, 1550), '', glow, 'B')
    if not site:
        warm = custom_node(material, PART_HEAT_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
            ('Pos', place, ''), ('PartOrigin', origin, ''), ('PartAxis', axis, ''), ('PartEnds', ends, ''),
            ('HeatEnds', vector(material, 'HeatEnds', unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -700, 1700), ''),
            ('Heat', whole_vector(material, 'Heat', unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -700, 1800), ''),
            ('Normal', node(material, unreal.MaterialExpressionVertexNormalWS, -700, 1950), ''), ('Shade', shade, ''),
            ('Map', base_map, 'RGB'), ('MeanLum', scalar(material, 'MeanLum', 0.83, -700, 2050), '')], -450, 1800, 'Hot skin')
        both = node(material, unreal.MaterialExpressionAdd, -100, 1500)
        link(glow, '', both, 'A')
        link(warm, '', both, 'B')
        glow = both
    to_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)
    return material


CHAIN_LINK_HLSL = r"""
// Wire mesh: 5 cm diamonds of 3.5 mm wire, and from further off the share of the view they cover.
float2 p = float2(UV.x + UV.y, UV.x - UV.y) / 0.0707;
float2 wide = max(fwidth(p), 1e-4);
float2 d = abs(frac(p) - 0.5);
float2 wire = saturate((d - 0.465) / wide + 0.5);
float2 seen = lerp(wire, 0.07, saturate(wide * 2.0 - 0.5));
return saturate(seen.x + seen.y);
"""


def make_chain_link():
    material, path = emptied_material('M_ChainLink')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    uv = node(material, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    cover = custom_node(material, CHAIN_LINK_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1, [('UV', uv, '')], -600, 0, 'Wire mesh')
    dither = node(material, unreal.MaterialExpressionMaterialFunctionCall, -350, 0,
                  material_function=unreal.load_object(None, '/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA.DitherTemporalAA'))
    link_input(cover, '', dither, ['Alpha Threshold', 'AlphaThreshold'])
    to_property(dither, '', unreal.MaterialProperty.MP_OPACITY_MASK)
    to_property(node(material, unreal.MaterialExpressionConstant3Vector, -400, -300, constant=unreal.LinearColor(0.45, 0.46, 0.47, 1.0)), '',
                unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 300, r=0.45), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 400, r=0.9), '', unreal.MaterialProperty.MP_METALLIC)
    finish(material, path)


LEAVES = {  # colour of the leaves, and how much of it shines through them
    'LeafPalm': ((0.085, 0.115, 0.045), 0.6), 'LeafOak': ((0.05, 0.075, 0.028), 0.5), 'LeafPine': ((0.042, 0.062, 0.02), 0.25), 'LeafCore': ((0.028, 0.042, 0.016), 0.0),
}


def make_leaves():
    """Plants: two-sided leaves that light shines through, each plant its own shade."""
    material, path = emptied_material('M_Leaf')
    material.set_editor_property('two_sided', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    shade = node(material, unreal.MaterialExpressionVertexColor, -900, 300)
    colour = custom_node(material, 'return Colour * (0.7 + 0.6 * Own) * lerp(1.0, float3(1.25, 1.02, 0.8), frac(Own * 7.3) * 0.6);', unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                         [('Colour', vector(material, 'Color', unreal.LinearColor(0.06, 0.09, 0.03, 1.0), -900, 0), ''),
                          ('Own', node(material, unreal.MaterialExpressionPerInstanceRandom, -900, 150), '')], -600, 0, 'Leaf colour')
    to_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(multiply(material, colour, '', scalar(material, 'Through', 0.5, -600, 200), '', -350, 150), '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 300, r=0.62), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 400, r=0.08), '', unreal.MaterialProperty.MP_SPECULAR)
    to_property(shade, 'R', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    finish(material, path)
    folder = FOLDER + '/Site'
    if not assets.does_directory_exist(folder):
        assets.make_directory(folder)
    for name, (leaf, through) in LEAVES.items():
        path = folder + '/MI_Site_' + name
        instance = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(
            'MI_Site_' + name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(instance, material)
        mel.set_material_instance_vector_parameter_value(instance, 'Color', unreal.LinearColor(*leaf, 1.0))
        mel.set_material_instance_scalar_parameter_value(instance, 'Through', through)
        assets.save_asset(path, only_if_is_dirty=False)


# The launch site's finishes: as PART_FINISHES, then blotches and rust (0..1).
SITE_FINISHES = {
    'Bark': ('Rock030', 0.8, 0.7, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.13, 0.11, 0.09), 0.0, 0.5, 0.0),
    'Steel': ('PaintedMetal012', 0.4, 0.45, 0.4, 0.35, 0.0, 0.0, 0.6, 0.0, (0.235, 0.25, 0.26), 0.15, 0.5, 0.5),
    'Concrete': ('Concrete031', 0.2, 0.7, 0.3, 0.62, 0.0, 0.0, 0.8, 0.0, (0.31, 0.3, 0.28), 0.0, 0.7, 0.12),
    'Hardstand': ('Concrete034', 0.2, 0.7, 0.3, 0.62, 0.0, 0.0, 0.8, 0.0, (0.27, 0.262, 0.245), 0.0, 1.0, 0.05),
    'Brick': ('Bricks105', 0.6, 0.7, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.2, 0.175, 0.155), 0.0, 1.0, 0.1),
    'Firebrick': ('Bricks105', 0.6, 0.7, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.21, 0.165, 0.135), 0.0, 1.0, 0.25),
    'Refractory': ('Rock030', 0.3, 0.6, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.2, 0.185, 0.175), 0.0, 1.0, 0.2),
    'Scorched': ('Metal009', 0.8, 0.6, 0.5, 0.4, 0.5, 0.0, 0.6, 0.0, (0.13, 0.105, 0.09), 0.0, 1.0, 0.4),
    'Slope': ('Concrete031', 0.2, 0.6, 0.3, 0.65, 0.0, 0.0, 0.7, 0.0, (0.3, 0.292, 0.272), 0.0, 1.0, 0.3),
    'DeckPlate': ('MetalPlates006', 2.0, 0.5, 0.5, 0.35, 0.0, 0.0, 0.8, 0.0, (0.27, 0.285, 0.29), 0.3, 0.8, 0.2),
    'Grating': ('MetalWalkway010', 1.25, 0.4, 0.5, 0.35, 0.5, 0.0, 1.0, 0.0, (0.26, 0.27, 0.28), 0.0, 0.5, 0.2),
    'Corrugated': ('CorrugatedSteel005', 0.5, 0.6, 0.4, 0.3, 0.0, 0.0, 1.0, 0.0, (0.38, 0.4, 0.415), 0.1, 0.5, 0.35),
    'Cladding': ('CorrugatedSteel005', 0.35, 0.35, 0.4, 0.35, 0.0, 0.0, 0.8, 0.0, (0.52, 0.52, 0.505), 0.05, 0.45, 0.12),
    'DoorPanel': ('Styrofoam004', 0.5, 0.2, 0.4, 0.3, 0.0, 0.0, 0.3, 0.0, (0.33, 0.355, 0.375), 0.1, 0.4, 0.15),
    'Windows': ('Styrofoam004', 1.0, 0.0, 0.0, 0.08, 0.0, 0.0, 0.0, 0.0, (0.015, 0.022, 0.028), 0.0, 0.0, 0.0),
    'Yellow': ('PaintedMetal012', 0.5, 0.45, 0.4, 0.3, 0.0, 0.0, 0.6, 0.0, (0.66, 0.4, 0.03), 0.2, 0.4, 0.3),
    'White': ('PaintedMetal012', 0.3, 0.2, 0.4, 0.35, 0.0, 0.0, 0.3, 0.0, (0.6, 0.6, 0.585), 0.15, 0.4, 0.18),
    'Metal': ('Metal009', 1.0, 0.35, 0.8, 0.15, 1.0, 0.0, 0.5, 0.0, (0.5, 0.5, 0.52), 0.0, 0.3, 0.1),
    'Dark': ('Styrofoam004', 1.0, 0.2, 0.4, 0.3, 0.0, 0.0, 0.3, 0.0, (0.05, 0.05, 0.055), 0.2, 0.2, 0.0),
    'Red': ('Styrofoam004', 1.0, 0.1, 0.4, 0.3, 0.0, 0.0, 0.2, 0.0, (0.42, 0.035, 0.025), 0.2, 0.3, 0.1),
    'Rubber': ('Styrofoam004', 2.0, 0.3, 0.4, 0.5, 0.0, 0.0, 0.5, 0.0, (0.022, 0.022, 0.023), 0.0, 0.2, 0.0),
    'Blanket': ('Styrofoam004', 2.0, 0.6, 0.4, 0.55, 0.0, 0.0, 1.0, 0.0, (0.62, 0.61, 0.58), 0.0, 0.4, 0.0),
    'Glass': ('Styrofoam004', 1.0, 0.0, 0.0, 0.05, 0.0, 0.0, 0.0, 0.0, (0.012, 0.015, 0.018), 0.0, 0.0, 0.0),
    'Lamp': ('Styrofoam004', 1.0, 0.0, 0.0, 0.3, 0.0, 0.0, 0.0, 0.0, (0.8, 0.8, 0.78), 0.0, 0.0, 0.0),
    'Grass': ('Grass004', 0.25, 1.0, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.062, 0.07, 0.03), 0.0, 0.9, 0.0),
    'Asphalt': (SITE_ASPHALT, 0.25, 0.8, 0.3, 0.6, 0.0, 0.0, 1.0, 0.0, (0.06, 0.06, 0.062), 0.0, 0.5, 0.0),
    'Gravel': (SITE_GRAVEL, 0.25, 0.8, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.215, 0.2, 0.172), 0.0, 0.5, 0.0),
    'BayFloor': ('Concrete034', 0.2, 0.25, 0.15, 0.28, 0.0, 0.0, 0.5, 0.0, (0.3, 0.315, 0.32), 0.0, 0.7, 0.0),
    'Beacon': ('Styrofoam004', 1.0, 0.0, 0.0, 0.2, 0.0, 0.0, 0.0, 0.0, (0.5, 0.02, 0.015), 0.0, 0.0, 0.0),
    # The Engine Lab's.
    'Epoxy': ('Concrete034', 0.2, 0.12, 0.1, 0.1, 0.0, 0.0, 0.06, 0.0, (0.36, 0.375, 0.385), 0.0, 0.25, 0.0),
    'LabPanel': ('Styrofoam004', 0.6, 0.05, 0.25, 0.28, 0.0, 0.0, 0.15, 0.0, (0.68, 0.69, 0.69), 0.02, 0.12, 0.0),
    'LabBlue': ('Styrofoam004', 1.0, 0.1, 0.3, 0.28, 0.0, 0.0, 0.2, 0.0, (0.035, 0.1, 0.19), 0.1, 0.2, 0.0),
    'Copper': ('Metal009', 2.0, 0.4, 0.8, 0.05, 1.0, 0.0, 0.3, 0.0, (0.72, 0.36, 0.2), 0.0, 0.2, 0.0),
    'Screen': ('Styrofoam004', 1.0, 0.0, 0.0, 0.15, 0.0, 0.0, 0.0, 0.0, (0.02, 0.03, 0.035), 0.0, 0.0, 0.0),
    'Daylight': ('Styrofoam004', 1.0, 0.0, 0.0, 0.15, 0.0, 0.0, 0.0, 0.0, (0.5, 0.55, 0.6), 0.0, 0.0, 0.0),
}


PART_FINISHES = {
    # finish: texture set, tiles per metre, contrast, roughness scale/bias, metal scale/bias, normal strength, seams, then for
    # the models' own finishes the colour and how much bare metal their worn edges show
    'Paint': ('Styrofoam004', 0.5, 0.25, 0.5, 0.25, 0.0, 0.0, 0.3, 1.0),
    'Foam': ('Styrofoam004', 1.0, 0.7, 0.5, 0.5, 0.0, 0.0, 1.0, 0.0, (0.7, 0.4, 0.18), 0.0),
    'Metal': ('Metal009', 1.0, 0.35, 1.0, 0.0, 1.0, 0.0, 0.5, 0.0, (0.52, 0.52, 0.54), 0.0),
    'Ablator': ('Rock030', 0.75, 0.6, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.35, 0.22, 0.15), 0.0),
    'Tiles': ('Tiles140', 1.0, 1.0, 0.6, 0.35, 0.0, 0.0, 0.8, 0.0, (0.075, 0.075, 0.08), 0.0),
    'Concrete': ('Concrete034', 0.25, 0.6, 0.4, 0.55, 0.0, 0.0, 0.7, 0.0),
    'Skin': ('Styrofoam004', 0.5, 0.15, 0.45, 0.25, 0.0, 0.0, 0.2, 0.0, (0.85, 0.85, 0.85), 0.25),
    'White': ('Styrofoam004', 1.0, 0.1, 0.4, 0.3, 0.0, 0.0, 0.2, 0.0, (0.78, 0.78, 0.77), 0.2),
    'Dark': ('Styrofoam004', 1.0, 0.2, 0.4, 0.25, 0.0, 0.0, 0.3, 0.0, (0.045, 0.045, 0.05), 0.25),
    'Red': ('Styrofoam004', 1.0, 0.1, 0.4, 0.25, 0.0, 0.0, 0.2, 0.0, (0.45, 0.03, 0.02), 0.2),
    'Rubber': ('Styrofoam004', 2.0, 0.3, 0.4, 0.5, 0.0, 0.0, 0.5, 0.0, (0.022, 0.022, 0.023), 0.0),
    'Fabric': ('Styrofoam004', 4.0, 0.8, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0, (0.75, 0.3, 0.08), 0.0),
    'Blanket': ('Styrofoam004', 2.0, 0.6, 0.4, 0.55, 0.0, 0.0, 1.0, 0.0, (0.62, 0.61, 0.58), 0.0),
    'Glass': ('Styrofoam004', 1.0, 0.0, 0.0, 0.05, 0.0, 0.0, 0.0, 0.0, (0.012, 0.015, 0.018), 0.0),
    'Nozzle': ('Metal009', 1.0, 0.5, 0.9, 0.08, 1.0, 0.0, 0.4, 0.0, (0.36, 0.32, 0.29), 0.0),
    'Copper': ('Metal009', 2.0, 0.4, 0.8, 0.05, 1.0, 0.0, 0.3, 0.0, (0.72, 0.36, 0.2), 0.0),
    'Gold': ('Metal009', 1.0, 0.15, 0.35, 0.12, 1.0, 0.0, 0.2, 0.0, (0.85, 0.56, 0.18), 0.0),
    # Planes: the skin's paint, the jet, the cockpit
    'PlaneSkin': ('Styrofoam004', 0.5, 0.12, 0.35, 0.22, 0.0, 0.0, 0.12, 0.0, (0.30, 0.335, 0.365), 0.12),
    'SkinDark': ('Styrofoam004', 1.0, 0.1, 0.3, 0.28, 0.0, 0.0, 0.15, 0.0, (0.17, 0.19, 0.21), 0.1),
    'SkinSeam': ('Styrofoam004', 1.0, 0.1, 0.3, 0.55, 0.0, 0.0, 0.15, 0.0, (0.1, 0.11, 0.12), 0.0),
    'SkinAccent': ('Styrofoam004', 1.0, 0.1, 0.3, 0.30, 0.0, 0.0, 0.15, 0.0, (0.6, 0.13, 0.025), 0.1),
    'Casing': ('Styrofoam004', 1.0, 0.1, 0.3, 0.40, 0.0, 0.0, 0.15, 0.0, (0.4, 0.39, 0.365), 0.0),
    'CockpitGrey': ('Styrofoam004', 1.0, 0.1, 0.3, 0.50, 0.0, 0.0, 0.15, 0.0, (0.115, 0.125, 0.135), 0.0),
    'CabinDark': ('Styrofoam004', 1.0, 0.1, 0.3, 0.40, 0.0, 0.0, 0.15, 0.0, (0.045, 0.048, 0.052), 0.0),
    'CabinKey': ('Styrofoam004', 1.0, 0.1, 0.3, 0.40, 0.0, 0.0, 0.15, 0.0, (0.07, 0.075, 0.08), 0.0),
    'CabinSeat2': ('Styrofoam004', 1.0, 0.1, 0.3, 0.70, 0.0, 0.0, 0.15, 0.0, (0.05, 0.06, 0.08), 0.0),
    'CabinStrap': ('Styrofoam004', 1.0, 0.1, 0.3, 0.65, 0.0, 0.0, 0.15, 0.0, (0.3, 0.31, 0.32), 0.0),
    'CabinBlue': ('Styrofoam004', 1.0, 0.1, 0.3, 0.40, 0.0, 0.0, 0.15, 0.0, (0.05, 0.17, 0.42), 0.0),
    'CabinRed': ('Styrofoam004', 1.0, 0.1, 0.3, 0.35, 0.0, 0.0, 0.15, 0.0, (0.55, 0.045, 0.03), 0.0),
    'CabinYellow': ('Styrofoam004', 1.0, 0.1, 0.3, 0.40, 0.0, 0.0, 0.15, 0.0, (0.75, 0.5, 0.05), 0.0),
    # The capsules' cabins (Tools/Blender/cabin.py), in the colours of their pictures in docs/pictures
    'CabinLiner': ('Styrofoam004', 1.0, 0.1, 0.3, 0.62, 0.0, 0.0, 0.15, 0.0, (0.60, 0.61, 0.60), 0.0),
    'CabinFrame': ('Styrofoam004', 1.0, 0.1, 0.3, 0.48, 0.0, 0.0, 0.15, 0.0, (0.34, 0.36, 0.37), 0.1),
    'CabinPanel': ('Styrofoam004', 1.0, 0.1, 0.3, 0.48, 0.0, 0.0, 0.15, 0.0, (0.25, 0.27, 0.28), 0.0),
    'CabinSeat': ('Styrofoam004', 1.0, 0.1, 0.3, 0.70, 0.0, 0.0, 0.15, 0.0, (0.075, 0.12, 0.19), 0.0),
    'CabinFabric': ('Styrofoam004', 4.0, 0.6, 0.3, 0.75, 0.0, 0.0, 0.6, 0.0, (0.50, 0.47, 0.40), 0.0),
    'CabinLamp': ('Styrofoam004', 1.0, 0.1, 0.3, 0.20, 0.0, 0.0, 0.15, 0.0, (0.85, 0.82, 0.75), 0.0),
    'SeatGreen': ('Styrofoam004', 1.0, 0.1, 0.3, 0.70, 0.0, 0.0, 0.15, 0.0, (0.085, 0.095, 0.065), 0.0),
    'PanelFace': ('Styrofoam004', 1.0, 0.1, 0.3, 0.45, 0.0, 0.0, 0.15, 0.0, (0.05, 0.055, 0.06), 0.0),
    'Screen0': ('Styrofoam004', 1.0, 0.1, 0.3, 0.06, 0.0, 0.0, 0.15, 0.0, (0.01, 0.03, 0.03), 0.0),
    'Screen1': ('Styrofoam004', 1.0, 0.1, 0.3, 0.06, 0.0, 0.0, 0.15, 0.0, (0.01, 0.03, 0.03), 0.0),
    'Screen2': ('Styrofoam004', 1.0, 0.1, 0.3, 0.06, 0.0, 0.0, 0.15, 0.0, (0.01, 0.03, 0.03), 0.0),
    'ScreenRadio': ('Styrofoam004', 1.0, 0.1, 0.3, 0.06, 0.0, 0.0, 0.15, 0.0, (0.01, 0.03, 0.02), 0.0),
    'LampOff': ('Styrofoam004', 1.0, 0.1, 0.3, 0.30, 0.0, 0.0, 0.15, 0.0, (0.1, 0.1, 0.1), 0.0),
    'LampStrip': ('Styrofoam004', 1.0, 0.1, 0.3, 0.35, 0.0, 0.0, 0.15, 0.0, (0.4, 0.6, 0.2), 0.0),
    'LampWhite': ('Styrofoam004', 1.0, 0.1, 0.3, 0.20, 0.0, 0.0, 0.15, 0.0, (0.8, 0.8, 0.8), 0.0),
    'LampPanel': ('Styrofoam004', 1.0, 0.1, 0.3, 0.35, 0.0, 0.0, 0.15, 0.0, (0.8, 0.7, 0.6), 0.0),
    'LampAmber': ('Styrofoam004', 1.0, 0.1, 0.3, 0.30, 0.0, 0.0, 0.15, 0.0, (0.5, 0.3, 0.05), 0.0),
    'LampGreen': ('Styrofoam004', 1.0, 0.1, 0.3, 0.20, 0.0, 0.0, 0.15, 0.0, (0.1, 0.4, 0.1), 0.0),
    'LampRed': ('Styrofoam004', 1.0, 0.1, 0.3, 0.20, 0.0, 0.0, 0.15, 0.0, (0.5, 0.05, 0.03), 0.0),
    'NozzleDark': ('Metal009', 1.0, 0.4, 0.8, 0.20, 1.0, 0.0, 0.4, 0.0, (0.13, 0.12, 0.11), 0.0),
    'Mirror': ('Metal009', 1.0, 0.4, 0.8, 0.00, 1.0, 0.0, 0.4, 0.0, (0.85, 0.87, 0.88), 0.0),
}
# The light these give off themselves (the game leaves such slots alone: PlanetSim::AddPartModel).
PART_LIGHTS = {
    'LampStrip': (0.6, 0.9, 0.3), 'LampWhite': (6.0, 5.6, 5.0), 'LampPanel': (3.0, 2.4, 1.6), 'LampAmber': (2.6, 1.3, 0.12), 'LampGreen': (0.4, 2.4, 0.5),
    'LampRed': (3.0, 0.16, 0.08), 'Screen0': (0.02, 0.10, 0.08), 'Screen1': (0.02, 0.10, 0.08), 'Screen2': (0.02, 0.10, 0.08), 'ScreenRadio': (0.02, 0.12, 0.03),
}


def make_part_instances(parent, site=False):
    folder = FOLDER + ('/Site' if site else '/Parts')
    if not assets.does_directory_exist(folder):
        assets.make_directory(folder)
    luminance = surface_luminance()
    for finish_name, numbers in (SITE_FINISHES if site else PART_FINISHES).items():
        texture_set, tiles, contrast, rough_scale, rough_bias, metal_scale, metal_bias, normal_strength, seams = numbers[:9]
        name = ('MI_Site_' if site else 'MI_Part_') + finish_name
        path = folder + '/' + name
        # Kept if it is there: the part models refer to it.
        instance = assets.load_asset(path) if assets.does_asset_exist(path) else None
        if instance is None:
            instance = tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(instance, parent)
        for parameter, kind in (('BaseMap', 'Color'), ('NormalMap', 'Normal'), ('OrmMap', 'ORM')):
            texture = assets.load_asset(surface_path(texture_set, kind))
            if texture:
                mel.set_material_instance_texture_parameter_value(instance, parameter, texture)
        for parameter, value in (('TileScale', tiles), ('Contrast', contrast), ('RoughScale', rough_scale), ('RoughBias', rough_bias),
                                 ('MetalScale', metal_scale), ('MetalBias', metal_bias), ('NormalStrength', normal_strength),
                                 ('Seams', seams), ('MeanLum', luminance[texture_set])):
            mel.set_material_instance_scalar_parameter_value(instance, parameter, value)
        if len(numbers) > 9:
            mel.set_material_instance_vector_parameter_value(instance, 'Color', unreal.LinearColor(*numbers[9], 1.0))
            mel.set_material_instance_scalar_parameter_value(instance, 'Wear', numbers[10])
        if len(numbers) > 12:
            mel.set_material_instance_scalar_parameter_value(instance, 'Grime', numbers[11])
            mel.set_material_instance_scalar_parameter_value(instance, 'Rust', numbers[12])
        if not site and finish_name in PART_LIGHTS:
            mel.set_material_instance_vector_parameter_value(instance, 'Emissive', unreal.LinearColor(*PART_LIGHTS[finish_name], 1.0))
        mel.update_material_instance(instance)
        assets.save_asset(path, only_if_is_dirty=False)
        log('saved ' + path)


def make_canopy():
    """Cockpit glass: nearly clear when looked through, bright with the sky at a shallow angle."""
    material, path = emptied_material('M_Canopy')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property('two_sided', False)
    fresnel = node(material, unreal.MaterialExpressionFresnel, -700, 100, exponent=4.0, base_reflect_fraction=0.05)
    opacity = custom_node(material, 'return lerp(0.16, 0.85, saturate(Rim));', unreal.CustomMaterialOutputType.CMOT_FLOAT1, [('Rim', fresnel, '')], -450, 100, 'How much of it one sees')
    to_property(opacity, '', unreal.MaterialProperty.MP_OPACITY)
    to_property(node(material, unreal.MaterialExpressionConstant3Vector, -450, -200, constant=unreal.LinearColor(0.02, 0.026, 0.03, 1.0)), '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant, -450, 250, r=0.04), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -450, 350, r=0.6), '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


def make_screen():
    """A cockpit screen: the picture the game draws into Picture (UI/CockpitScreens) glows under glossy glass."""
    material, path = emptied_material('M_Screen')
    material.set_editor_property('enable_responsive_aa', True)  # figures that change don't smear
    picture = texture_parameter(material, 'Picture', '/Engine/EngineResources/Black', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -800, 0)
    glow = scalar(material, 'Glow', 1.8, -800, 250)
    to_property(multiply(material, picture, 'RGB', glow, '', -450, 100), '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant3Vector, -450, -200, constant=unreal.LinearColor(0.008, 0.01, 0.012, 1.0)), '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant, -450, 250, r=0.08), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -450, 350, r=0.5), '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


# --- Part models ------------------------------------------------------------------------

PART_MODELS = '/Game/PlanetSim/Parts'
SITE_MODELS = '/Game/PlanetSim/Site'
MODEL_LODS = ((1.0, 1.0), (0.45, 0.3), (0.16, 0.1), (0.04, 0.03))  # share of the triangles, screen size from which it is used
FLAT_LODS = ((1.0, 1.0),)  # paint on paving: nothing to leave out
PLANT_LODS = ((1.0, 1.0), (0.6, 0.022), (0.35, 0.009))  # leaves soon vanish when simplified


def import_part_models(site=False):
    """The models made by Tools/Blender/build_parts.py: Content/PlanetSim/Parts/SM_<part id> (site:
    build_site.py's, Content/PlanetSim/Site/SM_Site_<model>)."""
    source_folder = os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Site' if site else 'Parts')
    models = SITE_MODELS if site else PART_MODELS
    if not os.path.isdir(source_folder):
        log('no %s, keeping the part models' % source_folder)
        return
    if not assets.does_directory_exist(models):
        assets.make_directory(models)
    unreal.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.FBX 0')
    unreal.load_module('StaticMeshEditor')  # a commandlet doesn't, and then set_lods does nothing without a word
    meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for file in sorted(os.listdir(source_folder)):
        if not file.endswith('.fbx'):
            continue
        name = file[:-4]
        source = os.path.join(source_folder, file)
        path = models + '/' + name
        # (An FBX file holds the time it was written: build_parts.py leaves a hash of the model beside it.)
        with open(source[:-4] + '.txt', encoding='utf-8') as f:
            lods = PLANT_LODS if name.endswith(('Palmetto', 'ScrubOak', 'CabbagePalm', 'SlashPine')) else FLAT_LODS if name.startswith('SM_Site_Runway') else MODEL_LODS
            key = '%s levels %s' % (f.read().strip(), lods)
        imports = {}
        if os.path.exists(IMPORTS_FILE):
            with open(IMPORTS_FILE, encoding='utf-8') as f:
                imports = json.load(f)
        if imports.get(path) == key and assets.does_asset_exist(path):
            continue
        options = unreal.FbxImportUI()
        options.set_editor_property('automated_import_should_detect_type', False)
        options.set_editor_property('mesh_type_to_import', unreal.FBXImportType.FBXIT_STATIC_MESH)
        options.set_editor_property('import_mesh', True)
        options.set_editor_property('import_as_skeletal', False)
        options.set_editor_property('import_materials', False)
        options.set_editor_property('import_textures', False)
        data = options.static_mesh_import_data
        data.set_editor_property('combine_meshes', True)
        data.set_editor_property('generate_lightmap_u_vs', False)
        data.set_editor_property('auto_generate_collision', False)
        data.set_editor_property('remove_degenerates', True)
        data.set_editor_property('normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
        data.set_editor_property('vertex_color_import_option', unreal.VertexColorImportOption.REPLACE)
        task = unreal.AssetImportTask()
        for key_name, value in (('filename', source), ('destination_path', models), ('destination_name', name), ('replace_existing', True),
                                ('automated', True), ('save', False), ('options', options)):
            task.set_editor_property(key_name, value)
        tools.import_asset_tasks([task])
        mesh = assets.load_asset(path)
        if mesh is None:
            raise RuntimeError('could not import ' + source)
        slots = mesh.get_editor_property('static_materials')
        for index, slot in enumerate(slots):
            slot_name = str(slot.get_editor_property('material_slot_name'))
            if site:
                look = assets.load_asset(FOLDER + '/M_ChainLink' if slot_name == 'ChainLink' else '%s/Site/MI_Site_%s' % (FOLDER, slot_name))
            else:
                finish_name = 'Skin' if slot_name == 'Paint' else 'PlaneSkin' if slot_name == 'Skin' and name.startswith('SM_plane_') else slot_name
                look = assets.load_asset(FOLDER + '/M_Canopy' if slot_name in ('CabinGlass', 'ScreenHud') else '%s/Parts/MI_Part_%s' % (FOLDER, finish_name))
            if look is None:
                raise RuntimeError('%s: no finish called %s' % (name, slot_name))
            mesh.set_material(index, look)
        settings = unreal.StaticMeshReductionOptions()
        settings.set_editor_property('auto_compute_lod_screen_size', False)
        reductions = []
        for share, size in lods:
            reduction = unreal.StaticMeshReductionSettings()
            reduction.set_editor_property('percent_triangles', share)
            reduction.set_editor_property('screen_size', size)
            reductions.append(reduction)
        settings.set_editor_property('reduction_settings', reductions)
        if meshes.set_lods(mesh, settings) != len(lods):
            raise RuntimeError('%s: no detail levels' % name)
        bounds = mesh.get_bounding_box()
        assets.save_asset(path, only_if_is_dirty=False)
        imports[path] = key
        save_imports(imports)
        log('imported %s: %s triangles, %s .. %s cm' % (path, [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())], bounds.min, bounds.max))


# --- Trees (the home planet's forests) -------------------------------------------------

TREES = '/Game/PlanetSim/Trees'
# Screen size from which each level is drawn: the full tree, two simpler ones, then the card (from
# about 37 times the tree's bounding radius on a 90 degree view: some 450 m for an oak).
TREE_LODS = (1.0, 0.27, 0.11, 0.047)
TREE_SHADOWS_TO = 0  # the last level that casts shadows


def tree_looks():
    """The leaf colours of Tools/Blender/trees.py (linear), read from its LOOKS table."""
    import ast
    with open(os.path.join(PROJECT, 'Tools', 'Blender', 'trees.py'), encoding='utf-8') as f:
        module = ast.parse(f.read())
    for statement in module.body:
        if isinstance(statement, ast.Assign) and any(getattr(t, 'id', '') == 'LOOKS' for t in statement.targets):
            return ast.literal_eval(statement.value)
    raise RuntimeError('trees.py has no LOOKS')


def keep_alpha_coverage(path, threshold):
    """Mipmaps that keep as many texels over the alpha test as the full picture has, so that leaves
    don't thin out with distance."""
    texture = assets.load_asset(path)
    if texture is None:
        return
    if texture.get_editor_property('do_scale_mips_for_alpha_coverage') and abs(texture.get_editor_property('alpha_coverage_thresholds').w - threshold) < 1e-3:
        return
    texture.set_editor_property('do_scale_mips_for_alpha_coverage', True)
    texture.set_editor_property('alpha_coverage_thresholds', unreal.Vector4(0.0, 0.0, 0.0, threshold))
    assets.save_asset(path, only_if_is_dirty=False)


def make_tree_materials():
    """M_TreeLeaf: the leaf sprays of T_TreeLeaves (Tools/Content/make_leaf_atlas.py) times each kind's
    colour, alpha-tested, darker deeper in the crown (vertex colour R), lit with the crown's normals from
    both sides. M_TreeCard: the far card, the tree seen from the side and from above, lit as a rounded
    crown and fading out at the end of its range. Both change between levels with a dither."""
    if not assets.does_directory_exist(TREES):
        assets.make_directory(TREES)
    import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Trees', 'T_TreeLeaves.png'), TREES, 'T_TreeLeaves', True,
                   unreal.TextureCompressionSettings.TC_DEFAULT)
    keep_alpha_coverage(TREES + '/T_TreeLeaves', 0.4)
    tint = ' * (0.7 + 0.6 * Own) * lerp(1.0, float3(1.25, 1.02, 0.8), frac(Own * 7.3) * 0.6)'  # each tree a little different
    material, path = emptied_material('M_TreeLeaf')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property('opacity_mask_clip_value', 0.4)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    material.set_editor_property('dithered_lod_transition', True)
    sprays = texture_parameter(material, 'LeafMap', TREES + '/T_TreeLeaves', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1200, 0)
    shade = node(material, unreal.MaterialExpressionVertexColor, -1200, 300)
    own = node(material, unreal.MaterialExpressionPerInstanceRandom, -1200, 450)
    colour = custom_node(material, 'return Leaf * Colour * (0.45 + 0.55 * Shade)' + tint + ';', unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                         [('Leaf', sprays, 'RGB'), ('Colour', vector(material, 'Color', unreal.LinearColor(0.06, 0.09, 0.03, 1.0), -1200, -200), ''),
                          ('Shade', shade, 'R'), ('Own', own, '')], -800, 0, 'Leaf colour')
    to_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(multiply(material, colour, '', scalar(material, 'Through', 0.5, -800, 200), '', -500, 150), '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    to_property(sprays, 'A', unreal.MaterialProperty.MP_OPACITY_MASK)
    # The mesh's normal on both sides (a card seen from behind is still part of the same rounded crown).
    normal = custom_node(material, 'return float3(0.0, 0.0, Sign);', unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                         [('Sign', node(material, unreal.MaterialExpressionTwoSidedSign, -1200, 600), '')], -800, 500, 'Same both sides')
    to_property(normal, '', unreal.MaterialProperty.MP_NORMAL)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 300, r=0.6), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 400, r=0.3), '', unreal.MaterialProperty.MP_SPECULAR)
    to_property(shade, 'R', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    finish(material, path)
    leaf = material

    material, path = emptied_material('M_TreeCard')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property('opacity_mask_clip_value', 0.4)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    material.set_editor_property('dithered_lod_transition', True)
    material.set_editor_property('tangent_space_normal', False)
    card = texture_parameter(material, 'CardMap', '/Engine/EngineResources/DefaultTexture', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1200, 0)
    own = node(material, unreal.MaterialExpressionPerInstanceRandom, -1200, 250)
    colour = custom_node(material, 'return Card * Gain' + tint + ';', unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                         [('Card', card, 'RGB'), ('Gain', scalar(material, 'Gain', 1.35, -1200, 150), ''), ('Own', own, '')], -800, 0, 'Card colour')
    to_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(multiply(material, colour, '', scalar(material, 'Through', 0.45, -800, 200), '', -500, 150), '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 300, r=0.7), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 400, r=0.06), '', unreal.MaterialProperty.MP_SPECULAR)
    # A crown is lit as a rounded mass: up (the tree's own, on a round planet) turned towards the viewer.
    normal = custom_node(material, 'float3 up = normalize(TransformLocalVectorToWorld(Parameters, float3(0, 0, 1)));\n'
                         'return normalize(0.65 * up + 0.5 * Parameters.CameraVector);',
                         unreal.CustomMaterialOutputType.CMOT_FLOAT3, [('Own', own, '')], -800, 500, 'Crown normal')
    to_property(normal, '', unreal.MaterialProperty.MP_NORMAL)
    # Thinned out by a screen-space dither towards the end of the range (the instances' fade).
    mask = custom_node(material, 'float d = frac(52.9829189 * frac(dot(Parameters.SvPosition.xy, float2(0.06711056, 0.00583715))));\n'
                       'return Alpha * step(d, saturate(Fade * 1.15));',
                       unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                       [('Alpha', card, 'A'), ('Fade', node(material, unreal.MaterialExpressionPerInstanceFadeAmount, -1200, 650), '')],
                       -800, 700, 'Card mask')
    to_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK)
    finish(material, path)

    for name, (rgb, _, _) in tree_looks().items():
        if not name.startswith('Leaf'):
            continue
        instance_path = TREES + '/MI_Tree_' + name
        instance = assets.load_asset(instance_path) if assets.does_asset_exist(instance_path) else tools.create_asset(
            'MI_Tree_' + name, TREES, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(instance, leaf)
        mel.set_material_instance_vector_parameter_value(instance, 'Color', unreal.LinearColor(*rgb, 1.0))
        mel.set_material_instance_scalar_parameter_value(instance, 'Through', 0.5)
        mel.update_material_instance(instance)
        assets.save_asset(instance_path, only_if_is_dirty=False)
    # Barks from the site's: the birch's whitened, the other trees' dark and brown, palms and
    # rain-forest trees a smooth grey-brown in between.
    for bark_name, rgb in (('BarkBirch', (0.5, 0.48, 0.44)), ('Bark', (0.06, 0.043, 0.03)), ('BarkPale', (0.085, 0.073, 0.058))):
        instance_path = TREES + '/MI_Tree_' + bark_name
        instance = assets.load_asset(instance_path) if assets.does_asset_exist(instance_path) else tools.create_asset(
            'MI_Tree_' + bark_name, TREES, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(instance, assets.load_asset(FOLDER + '/Site/MI_Site_Bark'))
        mel.set_material_instance_vector_parameter_value(instance, 'Color', unreal.LinearColor(*rgb, 1.0))
        mel.update_material_instance(instance)
        assets.save_asset(instance_path, only_if_is_dirty=False)


def import_trees():
    """Tools/Blender/build_trees.py's trees: Content/PlanetSim/Trees/SM_Tree_<kind>, its own three levels and
    the card as the fourth, with T_Tree_<kind>_Card and MI_TreeCard_<kind>."""
    source_folder = os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Trees')
    if not os.path.isdir(source_folder):
        log('no %s, no trees' % source_folder)
        return
    if not assets.does_directory_exist(TREES):
        assets.make_directory(TREES)
    unreal.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.FBX 0')
    unreal.load_module('StaticMeshEditor')
    meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    card_parent = assets.load_asset(FOLDER + '/M_TreeCard')
    for file in sorted(os.listdir(source_folder)):
        if not (file.startswith('SM_Tree_') and file.endswith('.txt')):
            continue
        name = file[:-4]
        kind = name[len('SM_Tree_'):]
        path = TREES + '/' + name
        card_name = 'T_Tree_%s_Card' % kind
        import_texture(os.path.join(source_folder, card_name + '.png'), TREES, card_name, True, unreal.TextureCompressionSettings.TC_DEFAULT)
        keep_alpha_coverage(TREES + '/' + card_name, 0.4)
        card_instance_path = TREES + '/MI_TreeCard_' + kind
        card_instance = assets.load_asset(card_instance_path) if assets.does_asset_exist(card_instance_path) else tools.create_asset(
            'MI_TreeCard_' + kind, TREES, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(card_instance, card_parent)
        mel.set_material_instance_texture_parameter_value(card_instance, 'CardMap', assets.load_asset(TREES + '/' + card_name))
        mel.update_material_instance(card_instance)
        assets.save_asset(card_instance_path, only_if_is_dirty=False)

        with open(os.path.join(source_folder, file), encoding='utf-8') as f:
            key = '%s levels %s looks 3 shadows %d' % (f.read().strip(), TREE_LODS, TREE_SHADOWS_TO)  # looks: which barks the slots get
        imports = {}
        if os.path.exists(IMPORTS_FILE):
            with open(IMPORTS_FILE, encoding='utf-8') as f:
                imports = json.load(f)
        if imports.get(path) == key and assets.does_asset_exist(path):
            continue
        options = unreal.FbxImportUI()
        options.set_editor_property('automated_import_should_detect_type', False)
        options.set_editor_property('mesh_type_to_import', unreal.FBXImportType.FBXIT_STATIC_MESH)
        options.set_editor_property('import_mesh', True)
        options.set_editor_property('import_as_skeletal', False)
        options.set_editor_property('import_materials', False)
        options.set_editor_property('import_textures', False)
        data = options.static_mesh_import_data
        data.set_editor_property('combine_meshes', True)
        data.set_editor_property('generate_lightmap_u_vs', False)
        data.set_editor_property('auto_generate_collision', False)
        data.set_editor_property('remove_degenerates', True)
        data.set_editor_property('normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
        data.set_editor_property('vertex_color_import_option', unreal.VertexColorImportOption.REPLACE)
        task = unreal.AssetImportTask()
        for key_name, value in (('filename', os.path.join(source_folder, name + '_L0.fbx')), ('destination_path', TREES),
                                ('destination_name', name), ('replace_existing', True), ('automated', True), ('save', False), ('options', options)):
            task.set_editor_property(key_name, value)
        tools.import_asset_tasks([task])
        mesh = assets.load_asset(path)
        if mesh is None:
            raise RuntimeError('could not import ' + name)
        # Levels from an earlier import go first, so that each comes in where it belongs.
        if mesh.get_num_lods() > 1:
            meshes.remove_lods(mesh)
        for level in range(1, len(TREE_LODS)):
            if meshes.import_lod(mesh, level, os.path.join(source_folder, '%s_L%d.fbx' % (name, level))) != level:
                raise RuntimeError('%s: could not import level %d' % (name, level))
        slots = mesh.get_editor_property('static_materials')
        for index, slot in enumerate(slots):
            slot_name = str(slot.get_editor_property('material_slot_name'))
            if slot_name.startswith('Card'):
                look = card_instance
            else:
                look = assets.load_asset(TREES + '/MI_Tree_' + slot_name)
            if look is None:
                raise RuntimeError('%s: no look called %s' % (name, slot_name))
            mesh.set_material(index, look)
        if not meshes.set_lod_screen_sizes(mesh, list(TREE_LODS)):
            raise RuntimeError('%s: no screen sizes' % name)
        # The far levels cast no shadow: from that far the crowns' own shading is enough, and masked
        # cards in every shadow cascade cost more than anything else in a forest.
        for level in range(TREE_SHADOWS_TO + 1, mesh.get_num_lods()):
            for section in range(mesh.get_num_sections(level)):
                meshes.enable_section_cast_shadow(mesh, False, level, section)
        bounds = mesh.get_bounding_box()
        assets.save_asset(path, only_if_is_dirty=False)
        imports[path] = key
        save_imports(imports)
        log('imported %s: %s triangles, %s .. %s cm' % (path, [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())], bounds.min, bounds.max))


# --- Volumetric clouds -------------------------------------------------------------------

NOISE = '/Game/PlanetSim/Noise'


def write_png(file_path, width, height, rgba):
    """A tiny RGBA8 PNG without third-party modules (UE's Python has none)."""
    import struct
    import zlib
    raw = b''.join(b'\x00' + bytes(rgba) * width for _ in range(height))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)

    with open(file_path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


def import_noise_volumes():
    """The baked cloud noise (Tools/Content/make_noise.py) as volume textures, and a
    blank stand-in for the weather maps the game fills in."""
    derived = os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Noise')
    volumes = {}
    for name, file_name, tile in (('T_CloudShape', 'cloud_shape.png', 128), ('T_CloudDetail', 'cloud_detail.png', 32)):
        source = os.path.join(derived, file_name)
        volume_path = NOISE + '/' + name
        if os.path.exists(source):
            written = import_texture(source, NOISE, name + 'Tiles', False, unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
            if not written and assets.does_asset_exist(volume_path):
                volumes[name] = assets.load_asset(volume_path)
                continue
            tiles = assets.load_asset(NOISE + '/' + name + 'Tiles')
            if assets.does_asset_exist(volume_path):
                assets.delete_asset(volume_path)
            volume = tools.create_asset(name, NOISE, unreal.VolumeTexture, unreal.VolumeTextureFactory())
            volume.set_editor_property('srgb', False)
            volume.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
            # Explicitly trilinear (blends slices and mips whatever the texture group says).
            volume.set_editor_property('filter', unreal.TextureFilter.TF_TRILINEAR)
            # Each of these rebuilds the volume from the tiles (PostEditChangeProperty).
            volume.set_editor_property('source2d_texture', tiles)
            volume.set_editor_property('source2d_tile_size_x', tile)
            volume.set_editor_property('source2d_tile_size_y', tile)
            assets.save_asset(volume_path, only_if_is_dirty=False)
            log('volume ' + volume_path)
        volumes[name] = assets.load_asset(volume_path) if assets.does_asset_exist(volume_path) else None
    blank = os.path.join(PROJECT, 'Saved', 'T_WeatherBlank.png')
    write_png(blank, 4, 4, (0, 0, 128, 128))
    import_texture(blank, NOISE, 'T_WeatherBlank', False, unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
    return volumes


def weather_texture_object(material, name, x, y):
    expression = node(material, unreal.MaterialExpressionTextureObjectParameter, x, y, parameter_name=name,
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    blank = assets.load_asset(NOISE + '/T_WeatherBlank')
    if blank:
        expression.set_editor_property('texture', blank)
    return expression


def volume_texture_object(material, volume, x, y):
    expression = node(material, unreal.MaterialExpressionTextureObject, x, y, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if volume:
        expression.set_editor_property('texture', volume)
    return expression


def make_parameter_collection(keep=False):
    """keep: only add what is missing, so that the materials made earlier still find theirs."""
    path = FOLDER + '/MPC_PlanetSim'
    if assets.does_asset_exist(path) and not keep:
        assets.delete_asset(path)
    collection = assets.load_asset(path) if assets.does_asset_exist(path) else         tools.create_asset('MPC_PlanetSim', FOLDER, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = []
    for name, value in (('EarthRadiusKm', 6371.0), ('CloudTime', 0.0), ('CameraTwilight', 1.0), ('CloudShadowExtentKm', 40.0), ('CityLights', 1.0),
                        ('SunRadius', 0.00465), ('EclipseHere', 1.0)):
        parameter = unreal.CollectionScalarParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', value)
        scalars.append(parameter)
    vectors = []
    for name, value in (('EarthCentre', (0.0, 0.0, -637100000.0)), ('EarthAxisX', (1.0, 0.0, 0.0)), ('EarthAxisY', (0.0, 1.0, 0.0)),
                        ('EarthAxisZ', (0.0, 0.0, 1.0)), ('CloudDrift', (0.0, 0.0, 0.0)), ('CloudWindDir', (1.0, 0.0, 0.0)), ('CloudCyclone', (0.0, 0.0, 0.0)),
                        ('SunDirection', (0.0, 0.0, 1.0)), ('CloudShadowCentre', (0.0, 0.0, 0.0)),
                        # Planets and moons that take the Sun from some place in view, where the Earth is, and the light
                        # of the body in the sky at night (SunShadow.ush). Their fourth number is the default 0: none.
                        ('OccluderA', (0.0, 0.0, 0.0)), ('OccluderB', (0.0, 0.0, 0.0)), ('EarthBody', (0.0, 0.0, 0.0)),
                        ('MoonShine', (0.0, 0.0, 1.0)), ('EarthShine', (0.0, 0.0, 1.0))):
        parameter = unreal.CollectionVectorParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', unreal.LinearColor(value[0], value[1], value[2], 0.0))
        vectors.append(parameter)
    for group, parameters in (('scalar_parameters', scalars), ('vector_parameters', vectors)):
        old = list(collection.get_editor_property(group))
        names = [str(p.get_editor_property('parameter_name')) for p in old]
        new = [p for p in parameters if str(p.get_editor_property('parameter_name')) not in names]
        if new:
            collection.set_editor_property(group, old + new)
            log('parameters added: %d' % len(new))
    assets.save_asset(path, only_if_is_dirty=False)
    log('saved ' + path)
    return collection


def collection_parameter(material, collection, name, x, y, rgb=False):
    expression = node(material, unreal.MaterialExpressionCollectionParameter, x, y, collection=collection, parameter_name=name)
    if not rgb:
        return expression
    mask = node(material, unreal.MaterialExpressionComponentMask, x + 220, y, r=True, g=True, b=True, a=False)
    link(expression, '', mask, '')
    return mask


# At the planet's scale, on the cloud layer's field (Shaders/Public/CloudVolume.ush, Phase 17).
CLOUD_SHAPE_CALL = """return PlanetSimCloudShapeScaled(Pos, AxisX, AxisY, AxisZ, EarthRadiusKm, Time, Drift, WindDir, Cyclone, WeatherA, WeatherASampler, WeatherB,
    WeatherBSampler, ShapeNoise, ShapeNoiseSampler, Patterns, PatternsSampler, PixelKm);"""
CLOUD_VOLUME_INCLUDES = ['/PlanetSim/Public/Clouds.ush', '/PlanetSim/Public/CloudLayer.ush', '/PlanetSim/Public/CloudVolume.ush']
CLOUD_DETAIL_CALL = """return PlanetSimCloudDetailScaled(Bounds, Pos, AxisX, AxisY, AxisZ, EarthRadiusKm, Time, Drift, SunDir, CameraTwilight, ShadowCentre, ShadowExtentKm, Cyclone,
    ShapeNoise, ShapeNoiseSampler, DetailNoise, DetailNoiseSampler, PixelKm, ShadowKm);"""


def make_volumetric_clouds(collection, volumes):
    material, path = new_material('M_VolumetricClouds')
    material.set_editor_property('material_domain', unreal.MaterialDomain.MD_VOLUME)
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    # Without this usage flag the cloud shaders only compile when the game first draws
    # the clouds, and until then the engine's cloud shadow pass falls over.
    material.set_editor_property('used_with_volumetric_cloud', True)
    world = node(material, unreal.MaterialExpressionWorldPosition, -1800, -400)
    centre = collection_parameter(material, collection, 'EarthCentre', -1800, -280, rgb=True)
    position = node(material, unreal.MaterialExpressionSubtract, -1400, -350)
    link(world, '', position, 'A')
    link(centre, '', position, 'B')
    camera_distance = node(material, unreal.MaterialExpressionDistance, -1400, -500)
    link(world, '', camera_distance, 'A')
    link(node(material, unreal.MaterialExpressionCameraPositionWS, -1600, -520), '', camera_distance, 'B')
    # What a pixel of the cloud pass covers at the point (the director sets the angle).
    camera_km = node(material, unreal.MaterialExpressionMultiply, -1250, -500, const_b=1e-5)
    link(camera_distance, '', camera_km, 'A')
    pixel_km = multiply(material, camera_km, '', scalar(material, 'PixelAngle', 0.002, -1400, -620), '', -1100, -550)
    where = [('Pos', position, ''),
             ('AxisX', collection_parameter(material, collection, 'EarthAxisX', -1800, -150, rgb=True), ''),
             ('AxisY', collection_parameter(material, collection, 'EarthAxisY', -1800, -50, rgb=True), ''),
             ('AxisZ', collection_parameter(material, collection, 'EarthAxisZ', -1800, 50, rgb=True), ''),
             ('EarthRadiusKm', collection_parameter(material, collection, 'EarthRadiusKm', -1800, 150), ''),
             ('Drift', collection_parameter(material, collection, 'CloudDrift', -2100, 250, rgb=True), ''),
             ('Cyclone', collection_parameter(material, collection, 'CloudCyclone', -2100, 150), ''),
             ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -1800, 590), ''),
             ('PixelKm', pixel_km, '')]
    # First whether there may be cloud here: the renderer evaluates this output by itself and
    # passes it on (all four channels) to the rest of the material where it isn't zero.
    shape = custom_node(material, CLOUD_SHAPE_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, where + [
        ('WindDir', collection_parameter(material, collection, 'CloudWindDir', -2100, 350, rgb=True), ''),
        ('WeatherA', weather_texture_object(material, 'WeatherA', -1800, 350), ''),
        ('WeatherB', weather_texture_object(material, 'WeatherB', -1800, 470), ''),
        ('Time', collection_parameter(material, collection, 'CloudTime', -2100, 50), ''),
        ('Patterns', volume_texture_object(material, unreal.load_asset(NOISE + '/T_CloudPatterns'), -2100, 590), '')], -1000, 300, 'Cloud shape')
    shape.set_editor_property('include_file_paths', CLOUD_VOLUME_INCLUDES)
    passed_on = node(material, unreal.MaterialExpressionVolumetricAdvancedMaterialInput, -1400, 850)
    bounds = node(material, unreal.MaterialExpressionComponentMask, -1200, 850, r=True, g=True, b=True, a=False)
    link(passed_on, '', bounds, '')
    sample = node(material, unreal.MaterialExpressionCloudSampleAttribute, -1400, 950)
    shadow_km = node(material, unreal.MaterialExpressionMultiply, -1200, 950, const_b=1e-5)
    link(sample, 'ShadowSampleDistance', shadow_km, 'A')
    cloud = custom_node(material, CLOUD_DETAIL_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, where + [
        ('Bounds', bounds, ''),
        ('Time', collection_parameter(material, collection, 'CloudTime', -1800, 250), ''),
        ('SunDir', collection_parameter(material, collection, 'SunDirection', -2100, 450, rgb=True), ''),
        ('CameraTwilight', collection_parameter(material, collection, 'CameraTwilight', -2100, 550), ''),
        ('ShadowCentre', collection_parameter(material, collection, 'CloudShadowCentre', -2100, 650, rgb=True), ''),
        ('ShadowExtentKm', collection_parameter(material, collection, 'CloudShadowExtentKm', -2100, 750), ''),
        ('DetailNoise', volume_texture_object(material, volumes.get('T_CloudDetail'), -1800, 710), ''),
        ('ShadowKm', shadow_km, '')], -1000, 0, 'Cloud detail')
    cloud.set_editor_property('include_file_paths', CLOUD_VOLUME_INCLUDES)

    def channel(index, y):
        mask = node(material, unreal.MaterialExpressionComponentMask, -750, y, r=index == 0, g=index == 1, b=index == 2, a=index == 3)
        link(cloud, '', mask, '')
        return mask

    density, sky_light, lightning, twilight = channel(0, -100), channel(1, 50), channel(2, 200), channel(3, -450)
    extinction = multiply(material, density, '', scalar(material, 'Extinction', 0.05, -750, -250), '', -550, -150)
    extinction = multiply(material, extinction, '', scalar(material, 'Fade', 1.0, -750, -330), '', -400, -150)
    to_property(extinction, '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)  # extinction, in the volume domain
    sunlit = custom_node(material, SUNLIT_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                         sun_shadow_inputs(material, collection, -1300, -1300), -750, -1100, 'Sunlit')
    sunlit.set_editor_property('include_file_paths', ['/PlanetSim/Public/SunShadow.ush'])
    albedo = multiply(material, scalar(material, 'Albedo', 0.95, -600, -500), '', twilight, '', -400, -450)
    albedo = multiply(material, albedo, '', sunlit, '', -300, -500)
    to_property(albedo, '', unreal.MaterialProperty.MP_BASE_COLOR)
    # With this connected the renderer uses it for the sky light, instead of fading that with height.
    to_property(sky_light, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    flash = multiply(material, lightning, '', vector(material, 'LightningColor', unreal.LinearColor(4.0, 4.5, 6.0, 1.0), -750, 300), '', -400, 250)
    # Moonlight, as if every side of a cloud got it that sees the sky.
    moonlit = custom_node(material, 'return Extinction * SkyLight * MoonShine.w * saturate(0.15 + dot(normalize(Pos), MoonShine.xyz)) * float3(0.16, 0.19, 0.23);',
                          unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                          [('Extinction', extinction, ''), ('SkyLight', sky_light, ''), ('Pos', position, ''),
                           ('MoonShine', collection_parameter(material, collection, 'MoonShine', -800, 500), '')], -400, 400, 'Moonlight')
    emissive = node(material, unreal.MaterialExpressionAdd, -250, 300)
    link(flash, '', emissive, 'A')
    link(moonlit, '', emissive, 'B')
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    # Clouds scatter mostly forward with some back-scatter; multiple scattering
    # (approximated in octaves) brightens their insides.
    advanced = node(material, unreal.MaterialExpressionVolumetricAdvancedMaterialOutput, -200, 150,
                    const_phase_g=0.6, const_phase_g2=-0.3, const_phase_blend=0.5,
                    multi_scattering_approximation_octave_count=2, const_multi_scattering_contribution=0.5,
                    const_multi_scattering_occlusion=0.5, const_multi_scattering_eccentricity=0.6,
                    gray_scale_material=True)
    link(shape, '', advanced, 'ConservativeDensity')
    # Light scattered many times inside the cloud: what makes its shaded side grey instead
    # of the sky's blue. Parameters, so PsCloudParam can tune them live.
    link(scalar(material, 'MultiScattering', 0.5, -500, 420), '', advanced, 'MultiScatteringContribution')
    link(scalar(material, 'MultiScatteringOcclusion', 0.5, -500, 520), '', advanced, 'MultiScatteringOcclusion')
    link(scalar(material, 'MultiScatteringEccentricity', 0.5, -500, 620), '', advanced, 'MultiScatteringEccentricity')
    finish(material, path)


def cloud_cover(material, x, y):
    """RT_CloudCover: how much of the screen the clouds near the camera cover (PlanetSimShaders/CloudPass.cpp writes it)."""
    folder, name = '/Game/PlanetSim/Sky', 'RT_CloudCover'
    if assets.does_asset_exist(folder + '/' + name):
        target = assets.load_asset(folder + '/' + name)
    else:
        target = tools.create_asset(name, folder, unreal.TextureRenderTarget2D, unreal.TextureRenderTargetFactoryNew())
        target.set_editor_property('render_target_format', unreal.TextureRenderTargetFormat.RTF_R16F)
        target.set_editor_property('clear_color', unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
        target.set_editor_property('size_x', 960)
        target.set_editor_property('size_y', 540)
        assets.save_asset(folder + '/' + name, only_if_is_dirty=False)
    return node(material, unreal.MaterialExpressionTextureObject, x, y, texture=target, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)


def behind_clouds(material, source, x, y):
    """source, hidden where the clouds near the camera are."""
    gap = custom_node(material, 'return 1.0 - Cover.SampleLevel(CoverSampler, At, 0).r;', unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                      [('Cover', cloud_cover(material, x - 400, y + 150), ''),
                       ('At', node(material, unreal.MaterialExpressionScreenPosition, x - 400, y + 300), 'ViewportUV')], x - 200, y + 150, 'Gap in the clouds')
    return multiply(material, source, '', gap, '', x, y)


# How much of the Sun's disc shows through the clouds (the same for the whole glare).
SUN_GAP_HLSL = r"""
float4 clip = mul(float4(ToSun, 0.0), ResolvedView.TranslatedWorldToClip);
if (clip.w <= 0.0) return 1.0;
float2 uv = clip.xy / clip.w * float2(0.5, -0.5) + 0.5;
float gap = 0.0;
for (int i = 0; i < 8; ++i)
{
    float2 side;
    sincos(0.785398 * i, side.y, side.x);
    gap += 1.0 - Cover.SampleLevel(CoverSampler, saturate(uv + side * float2(0.0025, 0.0045) * (i & 1 ? 1.0 : 0.4)), 0).r;
}
gap *= 0.125;
return gap * gap;
"""


def make_sky():
    material, path = new_material('M_Sky')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    # Stars go behind clouds, and dim near the horizon.
    material.set_editor_property('use_translucency_vertex_fog', True)
    material.set_editor_property('compute_fog_per_pixel', True)
    material.set_editor_property('apply_cloud_fogging', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -900, -250)
    brightness = node(material, unreal.MaterialExpressionTextureCoordinate, -900, -50, coordinate_index=1)
    mask = node(material, unreal.MaterialExpressionComponentMask, -750, -50, r=True, g=False, b=False, a=False)
    link(brightness, '', mask, '')
    intensity = scalar(material, 'Intensity', 1.0, -900, 100)
    falloff = sprite_falloff(material, 2.0, -400, 300)
    lit = multiply(material, vertex, '', mask, '', -550, -150)
    lit = multiply(material, lit, '', intensity, '', -400, -100)
    emissive = behind_clouds(material, multiply(material, lit, '', falloff, '', -150, 0), 100, 0)
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


def make_sun_glare():
    """The Sun's starburst: the baked lens pattern, additive, over everything."""
    folder = '/Game/PlanetSim/Sky'
    import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Sky', 'sun_glare.png'), folder, 'T_SunGlare', False,
                   unreal.TextureCompressionSettings.TC_BC7)
    material, path = new_material('M_SunGlare')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('disable_depth_test', True)
    pattern = texture_parameter(material, 'Pattern', folder + '/T_SunGlare', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -900, 0)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -900, 250)
    strength = node(material, unreal.MaterialExpressionTextureCoordinate, -900, 400, coordinate_index=1)
    mask = node(material, unreal.MaterialExpressionComponentMask, -750, 400, r=True, g=False, b=False, a=False)
    link(strength, '', mask, '')
    squared = multiply(material, pattern, 'RGB', pattern, 'RGB', -700, 0)  # stored as a square root
    tinted = multiply(material, squared, '', vertex, '', -550, 50)
    tinted = multiply(material, tinted, '', mask, '', -400, 100)
    emissive = multiply(material, tinted, '', scalar(material, 'Intensity', 6.0, -550, 300), '', -200, 100)
    if assets.does_asset_exist(FOLDER + '/MPC_PlanetSim'):
        gap = custom_node(material, SUN_GAP_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                          [('Cover', cloud_cover(material, -500, 500), ''),
                           ('ToSun', collection_parameter(material, assets.load_asset(FOLDER + '/MPC_PlanetSim'), 'SunDirection', -500, 650, rgb=True), '')],
                          -200, 500, 'Sun through the clouds')
        emissive = multiply(material, emissive, '', gap, '', 0, 100)
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


MILKY_WAY_HLSL = r"""
// Which way this pixel looks, ecliptic J2000 (Unreal's y is mirrored), then equatorial J2000: the
// map has right ascension 0 in its middle, growing to the left.
float3 d = -normalize(ToCamera);
d.y = -d.y;
const float tilt = 0.4090928;
float3 q = float3(d.x, cos(tilt) * d.y - sin(tilt) * d.z, sin(tilt) * d.y + cos(tilt) * d.z);
float2 uv = float2(0.5 - atan2(q.y, q.x) / 6.2831853, 0.5 - asin(clamp(q.z, -1.0, 1.0)) / 3.14159265);
float2 dx = ddx(uv), dy = ddy(uv);
dx.x -= round(dx.x);  // where the map closes
dy.x -= round(dy.x);
float3 c = Map.SampleGrad(MapSampler, uv, dx, dy).rgb;
c *= c * Intensity;  // stored as a square root
// In a total eclipse: the sunlit air beyond the shadow, a sunset all along the horizon.
float h = max(dot(-normalize(ToCamera), Glow), 0.0);
c += GlowAmount * GlowBright * (float3(1.0, 0.42, 0.12) * exp(-h / 0.06) + float3(0.35, 0.3, 0.3) * exp(-h / 0.16));
return c;
"""


def make_milky_way():
    """The Milky Way on a sphere behind the stars (Tools/Content/make_milkyway.py)."""
    folder = '/Game/PlanetSim/Sky'
    import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Sky', 'milky_way.png'), folder, 'T_MilkyWay', False,
                   unreal.TextureCompressionSettings.TC_BC7, wrap=True)
    material, path = new_material('M_MilkyWay')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('use_translucency_vertex_fog', True)
    material.set_editor_property('compute_fog_per_pixel', True)
    material.set_editor_property('apply_cloud_fogging', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    sky = node(material, unreal.MaterialExpressionTextureObjectParameter, -900, -300, parameter_name='Map',
               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    texture = assets.load_asset(folder + '/T_MilkyWay')
    if texture:
        sky.set_editor_property('texture', texture)
    towards = node(material, unreal.MaterialExpressionTransform, -700, -100,
                   transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                   transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    link_input(node(material, unreal.MaterialExpressionCameraVectorWS, -900, -100), '', towards, ['', 'Input'])
    inputs = [('Map', sky, ''), ('ToCamera', towards, ''), ('Intensity', scalar(material, 'Intensity', 0.1, -900, 100), ''),
              ('Glow', vector(material, 'Glow', unreal.LinearColor(0.0, 0.0, 1.0, 0.0), -900, 200), ''), ('GlowAmount', scalar(material, 'GlowAmount', 0.0, -900, 270), ''), ('GlowBright', scalar(material, 'GlowBright', 0.18, -900, 350), '')]
    view = custom_node(material, MILKY_WAY_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Milky Way')
    view = behind_clouds(material, view, 0, 0)
    to_property(view, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


CORONA_HLSL = r"""
// The Sun's corona: light scattered by thin gas, brightest at the limb, drawn out into streamers
// near its equator (across) and fine plumes at its poles.
float2 p = (2.0 * UV - 1.0) * Size;  // solar radii
float r = length(p);
float a = atan2(p.y, p.x);
float bends = 0.5 * sin(3.0 * a + 0.7) + 0.3 * sin(7.0 * a + 2.1) + 0.2 * sin(13.0 * a + 4.4);
float fine = 0.5 * sin(41.0 * a + 1.3) + 0.5 * sin(67.0 * a + 5.0 + 0.5 * r);
float equator = pow(abs(cos(a)), 1.5);
float reach = lerp(1.15, 2.6, equator) * (1.0 + 0.35 * bends);  // how far out streamers stay bright
float inner = exp(-6.0 * max(r - 1.0, 0.0));
float outer = 0.22 * exp(-max(r - 1.0, 0.0) / max(0.45 * reach, 0.1)) * (1.0 + 0.25 * fine * saturate(r - 1.0));
float edge = saturate(1.0 - r / Size);
float3 rim = float3(1.0, 0.35, 0.3) * 0.5 * exp(-60.0 * max(r - 1.0, 0.0));  // the chromosphere
return (float3(0.92, 0.96, 1.0) * (inner + outer) + rim) * edge * Strength * Bright;
"""


ECLIPSE_AIR_HLSL = r"""
// The Moon's shadow on the Earth from above. The ground and the clouds have their own share of
// sunlight already (M_SunShadow), but the engine's air is lit as if there were no Moon.
float3 color = SceneTextureLookup(GetDefaultSceneTextureUV(Parameters, 14), 14, false).rgb;
float radius = EarthBody.w;
[branch] if (radius <= 0.0 || OccluderA.w + OccluderB.w <= 0.0) return color;
float3 d = -normalize(ToCamera);
float along = dot(EarthBody.xyz, d);
[branch] if (along <= 0.0) return color;
float far = Depth * 1e-5 / max(dot(d, ResolvedView.ViewForward), 1e-3);
float miss = length(cross(EarthBody.xyz, d));
float top = radius + 8.0;
float3 place = d * (along - sqrt(max(top * top - miss * miss, 0.0)));
float amount = exp(-max(miss - top, 0.0) / 12.0) * smoothstep(0.3, 0.9, far / max(length(place), 1.0));  // not the vessel
float share = PSSunlit(place, ToSun, SunRadius, OccluderA, OccluderB, Here);
// About half the light from below is the air's: with the ground's share put on already, this makes both right.
float both = max(share / (0.5 * share + 0.5), 0.015);
return color * lerp(1.0, both, amount);
"""


def make_eclipse_air(collection):
    material, path = new_material('M_EclipseAir')
    material.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_DOF)
    inputs = [i for i in sun_shadow_inputs(material, collection, -900, 0) if i[0] != 'FromCamera']
    inputs += [('EarthBody', collection_parameter(material, collection, 'EarthBody', -900, 700), ''),
               ('ToCamera', node(material, unreal.MaterialExpressionCameraVectorWS, -900, 800), ''),
               ('Depth', node(material, unreal.MaterialExpressionSceneDepth, -900, 900), '')]
    # (The custom code reads it: this makes the engine bind it.)
    scene = node(material, unreal.MaterialExpressionSceneTexture, -900, 1000, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    inputs += [('Bound', scene, 'Color')]
    shaded = custom_node(material, ECLIPSE_AIR_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Eclipse air')
    shaded.set_editor_property('include_file_paths', ['/PlanetSim/Public/SunShadow.ush'])
    to_property(shaded, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


def make_corona():
    material, path = new_material('M_Corona')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property('use_translucency_vertex_fog', True)
    material.set_editor_property('compute_fog_per_pixel', True)
    material.set_editor_property('apply_cloud_fogging', True)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    strength = node(material, unreal.MaterialExpressionTextureCoordinate, -900, 150, coordinate_index=1)
    mask = node(material, unreal.MaterialExpressionComponentMask, -750, 150, r=True, g=False, b=False, a=False)
    link(strength, '', mask, '')
    inputs = [('UV', node(material, unreal.MaterialExpressionTextureCoordinate, -900, 0), ''), ('Strength', mask, ''),
              ('Size', scalar(material, 'Size', 12.0, -900, 300), ''), ('Bright', scalar(material, 'Bright', 4.0, -900, 400), '')]
    view = custom_node(material, CORONA_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Corona')
    to_property(view, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


AURORA_TRACE_HLSL = r"""
// Which way this texel looks (the director sets the camera; Right and Up are as long as the
// tangents of half the fields of view).
float3 middle = normalize(Forward + Right * (2.0 * UV.x - 1.0) + Up * (1.0 - 2.0 * UV.y));
// Each frame through another place in the texel: rays finer than it would come out as rows of dots.
float2 texel = float2(abs(ddx(UV.x)), abs(ddy(UV.y)));
float2 within = UV + texel * (frac(Frame * float2(0.7548777, 0.5698403) + 0.5) - 0.5);
float3 d = normalize(Forward + Right * (2.0 * within.x - 1.0) + Up * (1.0 - 2.0 * within.y));
float2 pixel = Parameters.SvPosition.xy + 5.588238 * Frame;
float jitter = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
float3 light = PlanetSimAurora(CameraKm, d, 1e6, EarthRadiusKm, Pole, Sun, AuroraTime, Activity, Steps, jitter, 2.0 * texel.x * length(Right), ShapeNoise, ShapeNoiseSampler);
if (Airglow > 0.0)
{
    float2 ground = PSASphere(CameraKm, d, EarthRadiusKm);
    light += Airglow * AirglowBright * PSAAirglow(CameraKm, d, ground.x <= ground.y && ground.x > 0.0 ? ground.x : 1e6, EarthRadiusKm, Sun);
}
light = clamp(light, 0.0, 1000.0);
// The last picture, moved to this one: what the steps miss in one frame they find in the next.
if (Kept > 0.0)
{
    // Where this light mostly comes from (the curtains' lower half), seen from the last camera.
    float2 shell = PSASphere(CameraKm, middle, EarthRadiusKm + 130.0);
    float away = shell.x <= shell.y && shell.y > 0.0 ? (shell.x > 0.0 ? shell.x : shell.y) : max(-dot(CameraKm, middle), 1000.0);
    float3 before = normalize(CameraKm - LastCameraKm + middle * away);
    float forward = dot(before, LastForward);
    float2 uv = 0.5 + 0.5 * float2(dot(before, LastRight), -dot(before, LastUp)) / max(forward, 0.05);
    if (forward > 0.05 && all(uv > 0.002) && all(uv < 0.998))
    {
        light = lerp(light, clamp(Last.SampleLevel(LastSampler, uv, 0).rgb, 0.0, 1000.0), Kept);
    }
}
return light;
"""

AURORA_HLSL = r"""
// Where this direction is in the picture traced for the director's camera; nothing where the
// scene is in front.
float3 d = -normalize(ToCamera);
float forward = dot(d, Forward);
if (forward < 0.05 || SceneDepth / max(dot(d, View.ViewForward), 0.05) < BehindCm) return float3(0, 0, 0);
float2 uv = 0.5 + 0.5 * float2(dot(d, Right), -dot(d, Up)) / forward;
// Four taps between the texels: the neighbours have their steps elsewhere.
float2 size;
AuroraMap.GetDimensions(size.x, size.y);
float2 h = 0.5 / size;
float3 light = AuroraMap.SampleLevel(AuroraMapSampler, uv + h, 0).rgb + AuroraMap.SampleLevel(AuroraMapSampler, uv - h, 0).rgb +
    AuroraMap.SampleLevel(AuroraMapSampler, uv + float2(h.x, -h.y), 0).rgb + AuroraMap.SampleLevel(AuroraMapSampler, uv - float2(h.x, -h.y), 0).rgb;
return 0.25 * light * Bright;
"""


def make_aurora(volumes):
    """The aurora: M_AuroraTrace is drawn into a small texture, M_Aurora and M_AuroraSpace lay that over the sky."""
    material, path = new_material('M_AuroraTrace')
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    inputs = [('UV', node(material, unreal.MaterialExpressionTextureCoordinate, -900, -300), ''),
              ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -900, -150), '')]
    inputs += parameter_inputs(material, [('EarthRadiusKm', 6371.0), ('AuroraTime', 0.0), ('Activity', 0.4), ('Steps', 16.0), ('Frame', 0.0),
                                          ('Airglow', 0.0), ('AirglowBright', 0.02), ('Kept', 0.0)],
                               [('CameraKm', (6371.0, 0.0, 0.0)), ('Forward', (0.0, 0.0, 1.0)), ('Right', (0.0, 1.0, 0.0)), ('Up', (1.0, 0.0, 0.0)),
                                ('Sun', (-1.0, 0.0, 0.0)), ('Pole', (0.048, -0.1543, 0.9869)),
                                ('LastForward', (1.0, 0.0, 0.0)), ('LastRight', (0.0, 1.0, 0.0)), ('LastUp', (0.0, 0.0, 1.0)),
                                ('LastCameraKm', (6371.0, 0.0, 0.0))], -900, 0)
    last = node(material, unreal.MaterialExpressionTextureObjectParameter, -1300, 0, parameter_name='Last',
                sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if assets.load_asset(NOISE + '/T_WeatherBlank'):
        last.set_editor_property('texture', assets.load_asset(NOISE + '/T_WeatherBlank'))
    inputs.append(('Last', last, ''))
    trace = custom_node(material, AURORA_TRACE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Aurora')
    trace.set_editor_property('include_file_paths', ['/PlanetSim/Public/Aurora.ush'])
    to_property(trace, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)

    for name, below in (('M_Aurora', True), ('M_AuroraSpace', False)):
        material, path = new_volume_material(name)
        # From below, the volumetric clouds cover it (and the air dims it near the horizon).
        material.set_editor_property('use_translucency_vertex_fog', below)
        if below:
            material.set_editor_property('compute_fog_per_pixel', True)
            material.set_editor_property('apply_cloud_fogging', True)
        picture = node(material, unreal.MaterialExpressionTextureObjectParameter, -900, -300, parameter_name='AuroraMap',
                       sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        blank = assets.load_asset(NOISE + '/T_WeatherBlank')
        if blank:
            picture.set_editor_property('texture', blank)
        inputs = [('AuroraMap', picture, ''), ('ToCamera', node(material, unreal.MaterialExpressionCameraVectorWS, -900, -150), ''),
                  ('SceneDepth', node(material, unreal.MaterialExpressionSceneDepth, -900, -50), '')]
        inputs += parameter_inputs(material, [('Bright', 1.0), ('BehindCm', 1e12)],
                                   [('Forward', (1.0, 0.0, 0.0)), ('Right', (0.0, 1.0, 0.0)), ('Up', (0.0, 0.0, 1.0))], -900, 100)
        view = custom_node(material, AURORA_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Aurora over the sky')
        if below:
            view = behind_clouds(material, view, 0, 0)
        to_property(view, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        finish(material, path)


# PLANETSIM_ASSETS: only some of it, e.g. parts,fx (parts, site, trees, fx, smoke, sky, glare, terrain, clouds, cloudlayer, planets). Remaking M_VolumetricClouds means compiling its shaders
# again, about 25 minutes, so leave it alone when only something else changed.
ONLY = [name for name in os.environ.get('PLANETSIM_ASSETS', '').split(',') if name]

try:
    if not assets.does_directory_exist(FOLDER):
        assets.make_directory(FOLDER)
    if not ONLY or 'parts' in ONLY:
        import_surface_textures()
        make_part_instances(make_part())
        make_canopy()
        make_screen()
        import_part_models()
    if not ONLY or 'site' in ONLY:
        if ONLY:
            import_surface_textures()
        make_chain_link()
        make_leaves()
        make_part_instances(make_part(site=True), site=True)
        import_part_models(site=True)
    if not ONLY or 'trees' in ONLY:
        make_tree_materials()
        import_trees()
    if not ONLY or 'fx' in ONLY:
        make_fx_mesh()
        make_particle_additive()
        make_plume()
        make_plasma()
        if assets.does_asset_exist(FOLDER + '/MPC_PlanetSim'):
            make_vapor(assets.load_asset(FOLDER + '/MPC_PlanetSim'))
        make_haze()
        make_shock()
        make_particle_translucent()
    if 'smoke' in ONLY:
        make_particle_translucent()
    if not ONLY or 'sky' in ONLY:
        make_sky()
        make_sun_glare()
        make_milky_way()
        make_corona()
        if assets.does_asset_exist(FOLDER + '/MPC_PlanetSim'):
            make_eclipse_air(assets.load_asset(FOLDER + '/MPC_PlanetSim'))
        volumes = import_noise_volumes()
        make_aurora(volumes)
    if 'glare' in ONLY:
        make_sun_glare()
    if 'starsky' in ONLY:  # what shines behind the clouds near the camera
        make_sky()
        make_sun_glare()
        make_milky_way()
        make_aurora(import_noise_volumes())
    import_site_ground()
    if 'terrain' in ONLY:
        import_surface_textures()
        import_aerial_textures()
        make_terrain(assets.load_asset(FOLDER + '/MPC_PlanetSim'), import_noise_volumes())
    if 'clouds' in ONLY:
        collection, volumes = make_parameter_collection(keep=True), import_noise_volumes()
        make_clouds(collection, volumes)
        make_volumetric_clouds(collection, volumes)
    if 'planets' in ONLY:  # the bodies' colour, relief and light faces, no materials
        import_planet_textures()
    if not ONLY:
        import_planet_textures()
        make_rings()
        collection = make_parameter_collection()
        import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Sea', 'T_SeaWaves.png'), SEA, 'T_SeaWaves', False,
                       unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
        make_sun_shadow(collection)
        make_eclipse_air(collection)
        make_vapor(collection)
        import_aerial_textures()
        make_terrain(collection, volumes)
        make_clouds(collection, volumes)
        make_volumetric_clouds(collection, volumes)
    if not ONLY or 'cloudlayer' in ONLY or 'cloudgrid' in ONLY:  # the clouds seen from high up, and near the camera: Tools/Content/make_clouds.py
        import sys
        sys.path.insert(0, os.path.join(PROJECT, 'Tools', 'Content'))
        import make_clouds as cloud_layer
        if not ONLY or 'cloudlayer' in ONLY:
            cloud_layer.make_all(globals())
        cloud_layer.make_grid(globals())
    log('done')
except Exception as error:  # report clearly in the log; ue.ps1 looks for "done"
    unreal.log_error('PlanetSimAssets: failed: %s' % error)
