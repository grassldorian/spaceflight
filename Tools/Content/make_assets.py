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
#                        snow above SnowLine; the sea, with waves from the wind (Waves)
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
#   M_Plume              ray-marched engine plume inside a capped cone (local +X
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
float3 light = LightColor / 3.14159 * (0.22 + 0.9 * diffuse) + 0.02;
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
    with open(IMPORTS_FILE, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(imports, f, indent=1, sort_keys=True)
        f.write('\n')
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
float wNear = 1.0 - smoothstep(60.0, 1500.0, dist);
float wMid = 1.0 - smoothstep(800.0, 25000.0, dist);

// Triplanar ground and rock textures in body-fixed axes.
float3 w = pow(abs(N), 4.0);
w /= (w.x + w.y + w.z);
float s1 = 1.0 / TileSize;
float s2 = s1 / 8.0;
float2 uvX = P.zy * s1, uvY = P.xz * s1, uvZ = P.xy * s1;
float3 groundC = Texture2DSample(GroundColor, GroundColorSampler, uvX).rgb * w.x + Texture2DSample(GroundColor, GroundColorSampler, uvY).rgb * w.y
               + Texture2DSample(GroundColor, GroundColorSampler, uvZ).rgb * w.z;
float3 rockC = Texture2DSample(RockColor, RockColorSampler, uvX).rgb * w.x + Texture2DSample(RockColor, RockColorSampler, uvY).rgb * w.y
             + Texture2DSample(RockColor, RockColorSampler, uvZ).rgb * w.z;
float3 midC = Texture2DSample(GroundColor, GroundColorSampler, P.zy * s2).rgb * w.x + Texture2DSample(GroundColor, GroundColorSampler, P.xz * s2).rgb * w.y
            + Texture2DSample(GroundColor, GroundColorSampler, P.xy * s2).rgb * w.z;
float lumG = dot(groundC, lumw) / max(GroundMean, 0.01);
float lumR = dot(rockC, lumw) / max(RockMean, 0.01);
float lumM = dot(midC, lumw) / max(GroundMean, 0.01);
// Bare rock on steep slopes (about 25-40 degrees), its edge broken up by the texture.
float rockW = smoothstep(0.1, 0.24, Slope + (lumR - 1.0) * 0.04) * (1.0 - Water);
float3 grey = dot(Macro, lumw) * RockTint;
float3 groundAlbedo = Macro * lerp(1.0, lumG, DetailStrength);
float3 rockAlbedo = lerp(Macro, grey, 0.55) * lerp(1.0, lumR, 0.9);
float3 nearAlbedo = lerp(groundAlbedo, rockAlbedo, rockW) * lerp(1.0, lumM, 0.25 * DetailStrength);
float3 midAlbedo = Macro * lerp(1.0, lumM, 0.45 * DetailStrength);
float3 albedo = lerp(lerp(Macro, midAlbedo, wMid * (1.0 - Water)), nearAlbedo, wNear * (1.0 - Water));
// Large patches (the ground texture 64 times larger): fields, scree, dust from afar.
float s3 = s1 / 64.0;
float3 farC = Texture2DSample(GroundColor, GroundColorSampler, P.zy * s3).rgb * w.x + Texture2DSample(GroundColor, GroundColorSampler, P.xz * s3).rgb * w.y
            + Texture2DSample(GroundColor, GroundColorSampler, P.xy * s3).rgb * w.z;
float wFar = 1.0 - smoothstep(5000.0, 60000.0, dist);
albedo *= lerp(1.0, dot(farC, lumw) / max(GroundMean, 0.01), 0.4 * DetailStrength * wFar * (1.0 - Water));
// Snow above the snow line, except on cliffs.
float snow = saturate((Height - SnowLine) / 700.0) * (1.0 - smoothstep(0.12, 0.3, Slope)) * (1.0 - Water);
albedo = lerp(albedo, float3(0.8, 0.82, 0.86) * lerp(1.0, lumG, 0.15 * wNear), snow);

// Detail normals: whiteout-blended triplanar maps, ground and rock mixed by slope.
float4 gx = Texture2DSample(GroundNormal, GroundNormalSampler, uvX), gy = Texture2DSample(GroundNormal, GroundNormalSampler, uvY);
float4 gz = Texture2DSample(GroundNormal, GroundNormalSampler, uvZ);
float4 rx = Texture2DSample(RockNormal, RockNormalSampler, uvX), ry = Texture2DSample(RockNormal, RockNormalSampler, uvY);
float4 rz = Texture2DSample(RockNormal, RockNormalSampler, uvZ);
float2 tx = lerp(gx.rg, rx.rg, rockW) * 2.0 - 1.0;
float2 ty = lerp(gy.rg, ry.rg, rockW) * 2.0 - 1.0;
float2 tz = lerp(gz.rg, rz.rg, rockW) * 2.0 - 1.0;
float3 nx = float3(tx + N.zy, sqrt(saturate(1.0 - dot(tx, tx))) * N.x);
float3 ny = float3(ty + N.xz, sqrt(saturate(1.0 - dot(ty, ty))) * N.y);
float3 nz = float3(tz + N.xy, sqrt(saturate(1.0 - dot(tz, tz))) * N.z);
float3 detailN = normalize(nx.zyx * w.x + ny.xzy * w.y + nz.xyz * w.z);
float3 outN = normalize(lerp(N, detailN, wNear * NormalStrength * (1.0 - Water)));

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
float3 wide = ddx(P), tall = ddy(P);
float3 lawn = albedo;
[branch] if (Waves > 0.5 && dist < 30000.0 && Water < 1.0)
{
    float open = (1.0 - smoothstep(4000.0, 30000.0, dist)) * (1.0 - Water) * (1.0 - snow) * (1.0 - rockW);
    float3 big = WindNoise.SampleGrad(WindNoiseSampler, P / 1024.0, wide / 1024.0, tall / 1024.0).rgb;
    float3 small_ = WindNoise.SampleGrad(WindNoiseSampler, P / 128.0, wide / 128.0, tall / 128.0).rgb;
    albedo *= 1.0 + 0.5 * open;
    albedo *= lerp(1.0, float3(1.4, 1.14, 0.9), open * 0.8 * smoothstep(0.42, 0.62, 0.6 * big.r + 0.4 * small_.g));
    lawn = albedo;
    albedo *= 1.0 - 0.45 * open * smoothstep(0.48, 0.62, 0.55 * big.g + 0.45 * small_.r);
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
        // How far inside each surface (m): asphalt, gravel, concrete, mown grass.
        float4 inside = (SiteGround.SampleGrad(GroundColorSampler, float2(map.x + 0.5, 0.5 - map.y), atX * float2(1, -1) / SiteSize, atY * float2(1, -1) / SiteSize) - 0.5) * (2.0 * SiteReach);
        float px = clamp(max(length(atX), length(atY)), 0.02, SiteReach);  // the map says no more than "that far in or out"
        float rag = (lumG - 1.0) * wNear;
        float4 cover = saturate((inside + rag * float4(0.15, 0.8, 0.03, 2.5)) / max(px, float4(0.06, 0.35, 0.05, 9.0)) + 0.5);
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
                    // White lines along the edges.
                    float line_ = saturate((0.06 - abs(inside.r - 0.45)) / px + 0.5) * saturate(0.12 / px);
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


def terrain_surface(material, macro, water, vertex, wind_noise, uv, land_rough):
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
    # Detail position: the pixel in the chunk (full float precision) plus the chunk's
    # offset from its snapped detail origin (custom primitive data 0-2, metres).
    chunk_offset = node(material, unreal.MaterialExpressionVectorParameter, -2600, 1650, parameter_name='ChunkOffset',
                        use_custom_primitive_data=True, primitive_data_index=0)
    relief = texture_parameter(material, 'ReliefMap', BODIES + '/Moon/T_Moon_Relief_F0', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -2400, 1850)
    link_input(uv, '', relief, ['Coordinates', 'UVs'])

    def texture_object(name, set_name, kind, sampler, y):
        texture = assets.load_asset(surface_path(set_name, kind)) if assets.does_asset_exist(surface_path(set_name, kind)) else None
        expression = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, y, parameter_name=name, sampler_type=sampler)
        if texture:
            expression.set_editor_property('texture', texture)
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
    inputs = [('Macro', macro, ''), ('Water', water, ''), ('Near', vertex, 'G'), ('MeshNormal', normal_local, ''), ('Radial', radial_local, ''),
              ('LocalPos', to_local(material, world, -2400, 1550), ''), ('ChunkOffset', chunk_offset, ''),
              ('ShoreWidth', chunk_offset, 'A'), ('RadialWorld', radial_world, ''),
              ('Coast', vertex, 'R'), ('BodyRadius', scalar(material, 'BodyRadius', 1737400.0, -2600, 1750), ''),
              ('ReliefRGB', relief, 'RGB'),
              ('Dist', node(material, unreal.MaterialExpressionPixelDepth, -2600, 2000), ''),
              ('Time', node(material, unreal.MaterialExpressionTime, -2600, 2100), ''),
              ('GroundColor', texture_object('GroundColor', 'Ground054', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2200), ''),
              ('GroundNormal', texture_object('GroundNormal', 'Ground054', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2300), ''),
              ('RockColor', texture_object('RockColor', 'Rock030', 'Color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 2400), ''),
              ('RockNormal', texture_object('RockNormal', 'Rock030', 'Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 2500), ''),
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
    surface = custom_node(material, TERRAIN_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [], -1200, 1500, 'Terrain surface')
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
    G 'vertices finer than the data', B brightness variation, A whether R or the colour
    map's alpha draws the waterline."""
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
    link(vertex, 'B', shade, 'Alpha')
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
    surface = terrain_surface(material, final, water, vertex, volumes.get('T_CloudShape'), uv, land_rough)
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
return PlanetSimCloudShell(bf, EarthRadiusKm, Time, Drift, sun, CameraTwilight, WeatherMap, WeatherMapSampler, ShapeNoise, ShapeNoiseSampler, pixelKm);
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

PLUME_HLSL = FX_HLSL + r"""
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float B = (Rb1 - Rb0) / Len;
float t0, t1;
if (!F.Cone(o, d, Rb0, B, Len, t0, t1)) return float3(0, 0, 0);
if (tp < 0.5 * (t0 + t1)) return float3(0, 0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float3(0, 0, 0);
int n = max((int)Steps, 1);
float dt = (tb - ta) / n;
float jitter = F.Jitter(Parameters.SvPosition.xy);
float time = fmod(Time, 600.0);
float3 sum = float3(0, 0, 0);
[loop] for (int i = 0; i < n; i++)
{
    float3 q = o + (ta + (i + jitter) * dt) * d;
    float x = q.x;
    float s = x / Len;
    if (s <= 0.0 || s >= 1.0) continue;
    float r = length(q.yz);
    // R is the jet column; the glowing mixing layer around it reaches 1.6 R.
    float R = min(R0 + (R1 - R0) * pow(s, Expo), (Rb0 + B * x) / 1.6);
    float rn = r / R;
    // A cluster: each jet on its own near the nozzles, then one. The ring is folded onto one jet.
    float size = R0, rs = r, Rs = R;
    if (RingCount > 0.5)
    {
        float sector = 6.2831853 / RingCount;
        float a = atan2(q.z, q.y);
        a -= sector * round(a / sector);
        float nearest = min(length(r * float2(cos(a), sin(a)) - float2(RingRadius, 0.0)), r);
        float join = smoothstep(0.0, 1.0, x / JoinLength);
        float own = NozzleRadius * (1.0 + 0.35 * x / JoinLength);
        rn = lerp(min(nearest / own, 2.0), rn, join);
        size = lerp(NozzleRadius, R0, join);
        rs = lerp(nearest, r, join);
        Rs = lerp(own, R, join);
    }
    if (rn >= 1.6) continue;
    // Turbulence flowing downstream, breaking up the edge more and more.
    float noiseSize = RingCount > 0.5 ? 0.6 * R0 : R0;
    float3 nq = float3(x / (1.7 * noiseSize) - time * FlowSpeed, q.y / (0.9 * noiseSize), q.z / (0.9 * noiseSize)) + Seed;
    float turb = 0.65 * F.Noise(nq) + 0.35 * F.Noise(nq * 2.3 + 7.1);
    float edge = saturate(1.0 - rn + Turb * (turb - 0.5) * (0.35 + 0.9 * s));
    // With no air around there is no edge: the gas thins out sideways, and along as it spreads.
    float body = lerp(edge * edge * (3.0 - 2.0 * edge), exp(-3.2 * rn * rn) * (0.8 + 0.4 * turb), Vacuum);
    float thin = lerp(1.0, pow(saturate(R0 / R), 2.4), Vacuum);
    // It leaves at the nozzle's lip, at most so far outwards.
    thin *= smoothstep(-0.25, 0.1, (2.2 * x - (r - 1.02 * R0)) / R0);
    float along = pow(1.0 - s, 1.4) * saturate(s * 30.0 + 0.2 + 0.8 * Vacuum);
    float glow = 0.3 * exp(-rn * rn * 1.4) * (0.6 + 0.8 * turb) * (1.0 - 0.7 * Vacuum);
    float flame = FlameK * (body + glow) * along * (0.55 + 0.9 * turb) * thin;
    // The hot core right behind the nozzle.
    float core = 1.3 * exp(-x / (3.5 * (RingCount > 0.5 ? 1.6 * NozzleRadius : R0))) * exp(-rn * rn * 3.0) * thin;
    // Shock cells: a thin bright Mach disk, then a diamond of recompressed gas.
    float shock = 0.0;
    if (Cells > 0.5)
    {
        // A cluster's cells are as small as its nozzles.
        float cell = RingCount > 0.5 ? Lambda * NozzleRadius / R0 : Lambda;
        float jet = Rj * cell / Lambda;
        float u = x / cell;
        float k = floor(u);
        if (k < Cells)
        {
            float f = u - k;
            float fade = exp(-0.4 * k) * CellVis;
            float w = jet * (1.0 - 0.1 * k);
            float tri = saturate(1.0 - abs(f - 0.62) / 0.32);
            float dia = saturate(1.0 - rs / max(0.8 * w * tri, 1e-3));
            float md = exp(-pow((f - 0.42) * cell / (0.07 * cell + 0.05 * size), 2.0)) * saturate(1.5 - rs / max(0.6 * w, 1e-3));
            shock = fade * (0.6 * dia * dia + 2.5 * MachDisk * md);
        }
    }
    float3 flameColour = lerp(FlameColor, FlameColor * float3(1.0, 0.45, 0.25), Soot * saturate(s * 2.0) * saturate(rn * 1.4));
    sum += (flameColour * flame + CoreColor * core + ShockColor * (shock * ShockK)) * (dt / R0);
}
return sum * Bright;
"""

PLASMA_HLSL = FX_HLSL + r"""
float3 o = Cam * 0.01;
float3 pp = Pos * 0.01;
float3 d = pp - o;
float tp = length(d);
d /= max(tp, 1e-6);
float tScene = SceneDepth * tp / max(PixelDepth, 1e-3);
float t0, t1;
if (!F.Cone(o, d, Shell, 0.0, Total, t0, t1)) return float3(0, 0, 0);
if (tp < 0.5 * (t0 + t1)) return float3(0, 0, 0);
float ta = max(t0, 0.0);
float tb = min(t1, tScene);
if (tb <= ta) return float3(0, 0, 0);
float jitter = F.Jitter(Parameters.SvPosition.xy);
float time = fmod(Time, 600.0);
float hw = max(HalfWidth, 0.2);
float xRear = Standoff + 2.0 * Extent;
float wakeLength = max(Total - xRear, 1.0);
float rs = 1.4 * hw + 0.3;
float xSplit = min(xRear + hw, Total);
float3 sum = float3(0, 0, 0);
// Two slabs: the shock layer and body (sampled finely), then the long wake.
[loop] for (int pass = 0; pass < 2; pass++)
{
    float xa = pass == 0 ? 0.0 : xSplit;
    float xb = pass == 0 ? xSplit : Total;
    float sa = ta;
    float sb = tb;
    if (abs(d.x) > 1e-6)
    {
        float u0 = (xa - o.x) / d.x;
        float u1 = (xb - o.x) / d.x;
        sa = max(sa, min(u0, u1));
        sb = min(sb, max(u0, u1));
    }
    else if (o.x < xa || o.x > xb)
    {
        continue;
    }
    if (sb <= sa) continue;
    int n = max((int)(Steps * (pass == 0 ? 1.5 : 1.0)), 1);
    float dt = (sb - sa) / n;
    [loop] for (int i = 0; i < n; i++)
    {
        float3 q = o + (sa + (i + jitter) * dt) * d;
        float x = q.x;
        float r = length(q.yz);
        if (x < 0.0 || x > Total || r > Shell) continue;
        // Everything fades out before the edge of the bounding cylinder.
        float edgeFade = saturate((Shell - r) / (0.25 * Shell));
        float3 c = float3(0, 0, 0);
        // The shock layer: gas heated to thousands of kelvin just behind the bow
        // shock, white-hot at the stagnation point, orange towards the shoulder.
        float behind = x - r * r / (2.0 * rs);
        if (behind > 0.0 && x < xSplit)
        {
            float axis = exp(-r * r / (1.2 * hw * hw));
            float layer = exp(-behind / (0.35 * Standoff + 0.12)) * (0.6 + 1.6 * axis);
            c += lerp(MidColor, HotColor, axis) * layer;
        }
        // The sheath along the body, with flame tongues licking back off the shoulder.
        if (x > Standoff && x < xRear + 0.5 * hw)
        {
            float rb = hw * sqrt(saturate((x - Standoff) / max(0.6 * hw, 0.05)));
            float gap = (r - rb) / (0.18 * hw + 0.08);
            float3 nq = float3(q.y / (0.3 * hw), q.z / (0.3 * hw), (x - time * 18.0) / hw) + Seed;
            float tongue = F.Noise(nq);
            tongue = 4.0 * tongue * tongue * tongue;
            c += MidColor * (exp(-gap * gap) * (0.5 + tongue) * 0.8);
        }
        // The wake: a glowing column streaked by turbulence, a ring of shoulder
        // flow filling in behind the body, fading downstream.
        if (x > xRear - 0.5 * hw)
        {
            float w = x - xRear;
            float rw = hw * (0.95 - 0.35 * saturate(w / wakeLength));
            float falloff = exp(-max(w, 0.0) / (0.3 * wakeLength + 1.0));
            float3 nq = float3(q.y / (0.22 * hw), q.z / (0.22 * hw), (x - time * 45.0) / (5.0 * hw)) + 1.7 * Seed;
            float streak = 0.7 * F.Noise(nq) + 0.3 * F.Noise(nq * float3(2.1, 2.1, 1.3) + 3.3);
            streak = 2.2 * streak * streak;
            float column = exp(-r * r / (rw * rw));
            float ring = exp(-pow((r - rw) / (0.3 * rw), 2.0)) * (1.0 - saturate(w / (6.0 * hw)));
            float near = exp(-max(w, 0.0) / (2.0 * hw));
            c += lerp(WakeColor, MidColor, 0.6 * near) * ((0.45 * column + 0.8 * ring) * streak * falloff);
        }
        sum += c * (edgeFade * dt / hw);
    }
}
return sum * Bright;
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
    scalars = [('R0', 1.0), ('R1', 1.15), ('Len', 24.0), ('Expo', 1.0), ('Rb0', 1.1), ('Rb1', 1.25), ('Lambda', 4.8), ('Cells', 0.0),
               ('CellVis', 0.0), ('MachDisk', 0.0), ('Rj', 0.8), ('Bright', 1.0), ('FlameK', 1.0), ('ShockK', 1.0), ('Turb', 0.5),
               ('Soot', 0.0), ('Steps', 8.0), ('Seed', 0.0), ('FlowSpeed', 6.0), ('RingCount', 0.0), ('RingRadius', 1.0), ('NozzleRadius', 1.0),
               ('JoinLength', 10.0), ('Vacuum', 0.0)]
    vectors = [('FlameColor', (1.0, 0.5, 0.16)), ('CoreColor', (1.0, 0.82, 0.55)), ('ShockColor', (1.0, 0.78, 0.5))]
    inputs = ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, vectors, -900, -400)
    plume = custom_node(material, PLUME_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Plume ray march')
    to_property(plume, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)


def make_plasma():
    material, path = new_volume_material('M_Plasma')
    scalars = [('Total', 30.0), ('Shell', 3.0), ('Standoff', 0.8), ('HalfWidth', 2.0), ('Extent', 2.0), ('Bright', 1.0), ('Steps', 8.0),
               ('Seed', 0.0)]
    vectors = [('HotColor', (1.0, 0.92, 0.75)), ('MidColor', (1.0, 0.45, 0.12)), ('WakeColor', (1.0, 0.42, 0.12))]
    inputs = ray_inputs(material, -1600, -400) + parameter_inputs(material, scalars, vectors, -900, -400)
    plasma = custom_node(material, PLASMA_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -300, 0, 'Plasma ray march')
    to_property(plasma, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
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
// Soot and char: patchy at first (darker texture areas go first), then all over.
float burnt = Char * lerp(0.35, 1.4, Shade.b);
float grime = saturate(burnt * 1.5 - 0.3 + (1.0 - saturate(rel)) * 0.5 * burnt);
// Even white paint reflects at most about 85%.
return lerp(min(albedo, 0.85), float3(0.028, 0.024, 0.02), grime);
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
        mel.update_material_instance(instance)
        assets.save_asset(path, only_if_is_dirty=False)
        log('saved ' + path)


# --- Part models ------------------------------------------------------------------------

PART_MODELS = '/Game/PlanetSim/Parts'
SITE_MODELS = '/Game/PlanetSim/Site'
MODEL_LODS = ((1.0, 1.0), (0.45, 0.3), (0.16, 0.1), (0.04, 0.03))  # share of the triangles, screen size from which it is used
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
            lods = PLANT_LODS if name.endswith(('Palmetto', 'ScrubOak', 'CabbagePalm', 'SlashPine')) else MODEL_LODS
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
                look = assets.load_asset('%s/Parts/MI_Part_%s' % (FOLDER, 'Skin' if slot_name == 'Paint' else slot_name))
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
        with open(IMPORTS_FILE, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(imports, f, indent=1, sort_keys=True)
            f.write('\n')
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


def make_parameter_collection():
    path = FOLDER + '/MPC_PlanetSim'
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    collection = tools.create_asset('MPC_PlanetSim', FOLDER, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = []
    for name, value in (('EarthRadiusKm', 6371.0), ('CloudTime', 0.0), ('CameraTwilight', 1.0), ('CloudShadowExtentKm', 40.0), ('CityLights', 1.0),
                        ('SunRadius', 0.00465), ('EclipseHere', 1.0)):
        parameter = unreal.CollectionScalarParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', value)
        scalars.append(parameter)
    vectors = []
    for name, value in (('EarthCentre', (0.0, 0.0, -637100000.0)), ('EarthAxisX', (1.0, 0.0, 0.0)), ('EarthAxisY', (0.0, 1.0, 0.0)),
                        ('EarthAxisZ', (0.0, 0.0, 1.0)), ('CloudDrift', (0.0, 0.0, 0.0)), ('CloudWindDir', (1.0, 0.0, 0.0)),
                        ('SunDirection', (0.0, 0.0, 1.0)), ('CloudShadowCentre', (0.0, 0.0, 0.0)),
                        # Planets and moons that take the Sun from some place in view, where the Earth is, and the light
                        # of the body in the sky at night (SunShadow.ush). Their fourth number is the default 0: none.
                        ('OccluderA', (0.0, 0.0, 0.0)), ('OccluderB', (0.0, 0.0, 0.0)), ('EarthBody', (0.0, 0.0, 0.0)),
                        ('MoonShine', (0.0, 0.0, 1.0)), ('EarthShine', (0.0, 0.0, 1.0))):
        parameter = unreal.CollectionVectorParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', unreal.LinearColor(value[0], value[1], value[2], 0.0))
        vectors.append(parameter)
    collection.set_editor_property('scalar_parameters', scalars)
    collection.set_editor_property('vector_parameters', vectors)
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


CLOUD_SHAPE_CALL = """return PlanetSimCloudShape(Pos, AxisX, AxisY, AxisZ, EarthRadiusKm, Drift, WindDir, WeatherA, WeatherASampler, WeatherB, WeatherBSampler,
    ShapeNoise, ShapeNoiseSampler, PixelKm);"""
CLOUD_DETAIL_CALL = """return PlanetSimCloudDetail(Bounds, Pos, AxisX, AxisY, AxisZ, EarthRadiusKm, Time, Drift, SunDir, CameraTwilight, ShadowCentre, ShadowExtentKm,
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
             ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -1800, 590), ''),
             ('PixelKm', pixel_km, '')]
    # First whether there may be cloud here: the renderer evaluates this output by itself and
    # passes it on (all four channels) to the rest of the material where it isn't zero.
    shape = custom_node(material, CLOUD_SHAPE_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, where + [
        ('WindDir', collection_parameter(material, collection, 'CloudWindDir', -2100, 350, rgb=True), ''),
        ('WeatherA', weather_texture_object(material, 'WeatherA', -1800, 350), ''),
        ('WeatherB', weather_texture_object(material, 'WeatherB', -1800, 470), '')], -1000, 300, 'Cloud shape')
    shape.set_editor_property('include_file_paths', ['/PlanetSim/Public/Clouds.ush'])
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
    cloud.set_editor_property('include_file_paths', ['/PlanetSim/Public/Clouds.ush'])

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
    emissive = multiply(material, lit, '', falloff, '', -150, 0)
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
// The last picture, turned to this one: what the steps miss in one frame they find in the next.
if (Kept > 0.0)
{
    float forward = dot(middle, LastForward);
    float2 uv = 0.5 + 0.5 * float2(dot(middle, LastRight), -dot(middle, LastUp)) / max(forward, 0.05);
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
                                ('LastForward', (1.0, 0.0, 0.0)), ('LastRight', (0.0, 1.0, 0.0)), ('LastUp', (0.0, 0.0, 1.0))], -900, 0)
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
        to_property(view, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        finish(material, path)


# PLANETSIM_ASSETS: only some of it, e.g. parts,fx (parts, site, fx, sky, terrain). Remaking M_VolumetricClouds means compiling its shaders
# again, about 25 minutes, so leave it alone when only something else changed.
ONLY = [name for name in os.environ.get('PLANETSIM_ASSETS', '').split(',') if name]

try:
    if not assets.does_directory_exist(FOLDER):
        assets.make_directory(FOLDER)
    if not ONLY or 'parts' in ONLY:
        import_surface_textures()
        make_part_instances(make_part())
        import_part_models()
    if not ONLY or 'site' in ONLY:
        if ONLY:
            import_surface_textures()
        make_chain_link()
        make_leaves()
        make_part_instances(make_part(site=True), site=True)
        import_part_models(site=True)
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
    if not ONLY or 'sky' in ONLY:
        make_sky()
        make_sun_glare()
        make_milky_way()
        make_corona()
        if assets.does_asset_exist(FOLDER + '/MPC_PlanetSim'):
            make_eclipse_air(assets.load_asset(FOLDER + '/MPC_PlanetSim'))
        volumes = import_noise_volumes()
        make_aurora(volumes)
    import_site_ground()
    if 'terrain' in ONLY:
        import_surface_textures()
        make_terrain(assets.load_asset(FOLDER + '/MPC_PlanetSim'), import_noise_volumes())
    if not ONLY:
        import_planet_textures()
        make_rings()
        collection = make_parameter_collection()
        import_texture(os.path.join(PROJECT, 'Data', 'Raw', 'derived', 'Sea', 'T_SeaWaves.png'), SEA, 'T_SeaWaves', False,
                       unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
        make_sun_shadow(collection)
        make_eclipse_air(collection)
        make_vapor(collection)
        make_terrain(collection, volumes)
        make_clouds(collection, volumes)
        make_volumetric_clouds(collection, volumes)
    log('done')
except Exception as error:  # report clearly in the log; ue.ps1 looks for "done"
    unreal.log_error('PlanetSimAssets: failed: %s' % error)
