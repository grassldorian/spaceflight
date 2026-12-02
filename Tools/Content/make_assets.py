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
#   M_ParticleTranslucent  translucent sprites (smoke, steam): custom data 0-2 = colour, 3 = opacity
#   M_Terrain            lit planet surface: ColorMap (face texture, alpha = water on
#                        Earth), Tint, WaterAmount, LandRoughness, WaterRoughness;
#                        ReliefMap (normal deviations, see make_tiles.py) for relief
#                        from afar; triplanar ground and rock detail (GroundColor/
#                        Normal, RockColor/Normal) by slope, fading with distance;
#                        snow above SnowLine; waves and coastal foam (Waves)
#   M_Clouds             lit translucent far cloud shell (seen from beyond ~2000 km):
#                        WeatherMap (WeatherCore map A, set at run time), Opacity, Fade
#   M_VolumetricClouds   Earth's volumetric cloud layer (volume domain, for the
#                        VolumetricCloud component): Shaders/Public/Clouds.ush reads
#                        WeatherA/WeatherB (WeatherCore maps, set at run time) and the
#                        baked noise volumes; Earth's centre and axes come from
#                        MPC_PlanetSim
#   MPC_PlanetSim        EarthCentre, EarthAxisX/Y/Z (world), EarthRadiusKm, CloudTime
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

import json
import os

import unreal

FOLDER = '/Game/PlanetSim/Materials'
mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(message):
    unreal.log('PlanetSimAssets: ' + message)


def new_material(name):
    path = FOLDER + '/' + name
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        raise RuntimeError('could not create ' + path)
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
              ('LightDir', light_local, ''),
              ('LightColor', node(material, unreal.MaterialExpressionAtmosphericLightColor, -1400, 600), ''),
              ('Random', node(material, unreal.MaterialExpressionPerInstanceRandom, -1400, 700), ''),
              ('Time', node(material, unreal.MaterialExpressionTime, -1400, 800), '')]
    smoke = custom_node(material, SMOKE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -800, 400, 'Lit smoke puff')
    light = node(material, unreal.MaterialExpressionComponentMask, -550, 300, r=True, g=True, b=True, a=False)
    link(smoke, '', light, '')
    shape = node(material, unreal.MaterialExpressionComponentMask, -550, 450, r=False, g=False, b=False, a=True)
    link(smoke, '', shape, '')
    emissive = multiply(material, rgb, '', light, '', -350, -100)
    alpha = multiply(material, opacity, '', shape, '', -350, 300)
    fade = node(material, unreal.MaterialExpressionDepthFade, -200, 300, fade_distance_default=400.0)
    link_input(alpha, '', fade, ['Opacity', 'InOpacity'])
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(fade, '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


BODIES = '/Game/PlanetSim/Bodies'
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())


def import_texture(source, folder, name, srgb, compression, wrap=False, lod_group=unreal.TextureGroup.TEXTUREGROUP_WORLD):
    path = folder + '/' + name
    if not os.path.exists(source):
        log('no %s, keeping %s' % (source, path))
        return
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
    log('imported ' + path)


def import_planet_textures():
    derived = os.path.join(PROJECT, 'Data', 'Raw', 'derived')
    for body in ('Moon', 'Earth', 'Mars', 'Venus', 'Jupiter', 'Saturn', 'Neptune'):
        for face in range(6):
            import_texture(os.path.join(derived, body, 'color_f%d.png' % face), BODIES + '/' + body, 'T_%s_Color_F%d' % (body, face),
                           True, unreal.TextureCompressionSettings.TC_DEFAULT)
    for body in ('Moon', 'Earth', 'Mars'):
        for face in range(6):
            import_texture(os.path.join(derived, body, 'normal_f%d.png' % face), BODIES + '/' + body, 'T_%s_Relief_F%d' % (body, face),
                           False, unreal.TextureCompressionSettings.TC_BC7)


SURFACES = '/Game/PlanetSim/Surfaces'
SURFACE_SETS = ['Ground091', 'Rock030', 'Ground097', 'Rock029', 'Grass004', 'Ground054', 'Snow006',
                'MetalPlates017A', 'Metal009', 'Styrofoam004', 'Tiles140', 'Concrete034']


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
             'Tiles140': 0.0748, 'Concrete034': 0.4819}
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

// Water: crossing swell and chop (wavelengths that divide the detail period, so the
// pattern continues across chunks), and foam where the sea is shallow.
if (Waves > 0.5 && Water > 0.0)
{
    float t = fmod(Time, 4096.0);
    float3 grad = float3(0, 0, 0);
    float3 axes[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    float lengths[3] = { 32.0, 8.0, 2.0 };
    [unroll] for (int i = 0; i < 3; i++)
    {
        [unroll] for (int j = 0; j < 3; j++)
        {
            float k = 6.2831853 / lengths[j];
            float speed = sqrt(9.81 * k) * (j == 1 ? -1.0 : 1.0);
            float phase = dot(P, axes[i]) * k - t * speed + i * 1.7;
            float3 along = axes[i] - N * dot(axes[i], N);
            // Each wavelength fades before it is too small to resolve (no moire far away).
            float fade = 1.0 - smoothstep(lengths[j] * 25.0, lengths[j] * 120.0, dist);
            grad += along * (0.07 / (1.0 + j * 0.6)) * cos(phase) * fade;
        }
    }
    float waveFade = 1.0 - smoothstep(2000.0, 30000.0, dist);
    outN = normalize(lerp(outN, normalize(N - grad * waveFade), Water));
    // Coast: the vertex water flag blends between land and sea along the shore.
    float shore = saturate(1.0 - abs(Coast * 2.0 - 1.0));
    float foam = Water * shore * saturate(lumM * 1.5 - 0.6 + 0.4 * sin(t * 0.7 + dot(P, float3(0.11, 0.07, 0.05))));
    albedo = lerp(albedo, float3(0.75, 0.78, 0.8), foam * 0.35 * (1.0 - smoothstep(500.0, 6000.0, dist)));
}
NormalOut = outN;
return albedo;
"""


def terrain_surface(material, macro, water, vertex):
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

    def texture_object(name, set_name, kind, sampler, y):
        texture = assets.load_asset(surface_path(set_name, kind)) if assets.does_asset_exist(surface_path(set_name, kind)) else None
        expression = node(material, unreal.MaterialExpressionTextureObjectParameter, -2400, y, parameter_name=name, sampler_type=sampler)
        if texture:
            expression.set_editor_property('texture', texture)
        return expression

    luminance = surface_luminance()
    inputs = [('Macro', macro, ''), ('Water', water, ''), ('Near', vertex, 'G'), ('MeshNormal', normal_local, ''), ('Radial', radial_local, ''),
              ('LocalPos', to_local(material, world, -2400, 1550), ''), ('ChunkOffset', chunk_offset, ''), ('RadialWorld', radial_world, ''),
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
              ('Waves', scalar(material, 'Waves', 0.0, -2000, 3000), '')]
    surface = custom_node(material, TERRAIN_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [], -1200, 1500, 'Terrain surface')
    output = unreal.CustomOutput()
    output.set_editor_property('output_name', 'NormalOut')
    output.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    surface.set_editor_property('additional_outputs', [output])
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


def make_terrain(collection):
    """Planet surface. Vertex colour: R water and G 'vertices finer than the data' from
    the chunk mesh, B brightness variation. Close up (G = 1) the vertices decide
    water, so coastlines follow the smooth heights instead of the texture's texels."""
    material, path = new_material('M_Terrain')
    color = texture_parameter(material, 'ColorMap', BODIES + '/Moon/T_Moon_Color_F0', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1400, -300)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -1400, 100)
    tint = vector(material, 'Tint', unreal.LinearColor(1.0, 1.0, 1.0, 1.0), -1400, 300)
    water_amount = scalar(material, 'WaterAmount', 0.0, -1400, 450)
    land_rough = scalar(material, 'LandRoughness', 0.92, -1400, 550)
    water_rough = scalar(material, 'WaterRoughness', 0.22, -1400, 650)
    shade_amount = scalar(material, 'ShadeAmount', 0.35, -1400, 750)
    saturation = scalar(material, 'Saturation', 1.0, -1400, 850)
    water_color = vector(material, 'WaterColor', unreal.LinearColor(0.012, 0.035, 0.07, 1.0), -1400, 950)

    # Water mask: texture far away, vertices close up, then sharpened.
    mask = node(material, unreal.MaterialExpressionLinearInterpolate, -1100, 300)
    link(color, 'A', mask, 'A')
    link(vertex, 'R', mask, 'B')
    link(vertex, 'G', mask, 'Alpha')
    mask = multiply(material, mask, '', water_amount, '', -950, 300)
    offset = node(material, unreal.MaterialExpressionSubtract, -800, 300, const_b=0.35)
    link(mask, '', offset, 'A')
    sharp = node(material, unreal.MaterialExpressionMultiply, -650, 300, const_b=3.3)
    link(offset, '', sharp, 'A')
    water = node(material, unreal.MaterialExpressionSaturate, -500, 300)
    link(sharp, '', water, '')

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
    near_water = multiply(material, water, '', vertex, 'G', -500, 450)
    final = node(material, unreal.MaterialExpressionLinearInterpolate, -350, -150)
    link(desaturated, '', final, 'A')
    link(water_color, '', final, 'B')
    link(near_water, '', final, 'Alpha')

    # Relief, ground detail, waves: see TERRAIN_HLSL.
    surface = terrain_surface(material, final, near_water, vertex)
    to_property(surface, '', unreal.MaterialProperty.MP_BASE_COLOR)
    normal_world = node(material, unreal.MaterialExpressionTransform, 200, 200,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link_input(surface, 'NormalOut', normal_world, ['', 'Input'])
    to_property(normal_world, '', unreal.MaterialProperty.MP_NORMAL)
    material.set_editor_property('tangent_space_normal', False)
    twilight = custom_node(material, TWILIGHT_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                           [('N', normal_world, ''), ('S', collection_parameter(material, collection, 'SunDirection', 0, 500, rgb=True), ''),
                            ('CameraTwilight', collection_parameter(material, collection, 'CameraTwilight', 0, 650), '')], 400, 450, 'Twilight')
    to_property(twilight, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    roughness = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 350)
    link(land_rough, '', roughness, 'A')
    link(water_rough, '', roughness, 'B')
    link(water, '', roughness, 'Alpha')
    specular = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 550)
    link(node(material, unreal.MaterialExpressionConstant, -500, 600, r=0.3), '', specular, 'A')
    link(node(material, unreal.MaterialExpressionConstant, -500, 700, r=0.7), '', specular, 'B')
    link(water, '', specular, 'Alpha')
    to_property(roughness, '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)
    make_terrain_instances(material)


SHELL_HLSL = r"""
// Local space is body-fixed with Unreal's mirrored y; cm.
float3 bf = float3(LocalPos.x, -LocalPos.y, LocalPos.z);
float3 d = normalize(bf);
float lat = asin(clamp(d.z, -1.0, 1.0));
float lon = atan2(d.y, d.x);
float4 A = WeatherMap.SampleLevel(WeatherMapSampler, float2(lon / 6.2831853 + 0.5, 0.5 - lat / 3.14159265), 0);
float cover = 1.0 - (1.0 - A.r) * (1.0 - A.b) * (1.0 - A.a);
// Texture finer than the map from the cloud noise (60 km tiles).
float n = ShapeNoise.SampleLevel(ShapeNoiseSampler, bf * 1e-5 / 60.0, 0).r;
return saturate(cover * (0.7 + 0.6 * n));
"""


def make_clouds(volumes):
    material, path = new_material('M_Clouds')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    world = node(material, unreal.MaterialExpressionWorldPosition, -1600, -100)
    inputs = [('LocalPos', to_local(material, world, -1350, -100), ''),
              ('WeatherMap', weather_texture_object(material, 'WeatherMap', -1350, 50), ''),
              ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -1350, 200), '')]
    cloud = custom_node(material, SHELL_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -900, 0, 'Shell cover')
    opacity = scalar(material, 'Opacity', 0.95, -1000, 450)
    fade = scalar(material, 'Fade', 1.0, -1000, 550)
    alpha = multiply(material, cloud, '', opacity, '', -450, 100)
    alpha = multiply(material, alpha, '', fade, '', -300, 150)
    clamped = node(material, unreal.MaterialExpressionSaturate, -150, 150)
    link(alpha, '', clamped, '')
    white = vector(material, 'Color', unreal.LinearColor(0.9, 0.9, 0.92, 1.0), -700, -250)
    to_property(white, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(clamped, '', unreal.MaterialProperty.MP_OPACITY)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 300, r=1.0), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -500, 400, r=0.0), '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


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
    if (rn >= 1.6) continue;
    // Turbulence flowing downstream, breaking up the edge more and more.
    float3 nq = float3(x / (1.7 * R0) - time * FlowSpeed, q.y / (0.9 * R0), q.z / (0.9 * R0)) + Seed;
    float turb = 0.65 * F.Noise(nq) + 0.35 * F.Noise(nq * 2.3 + 7.1);
    float edge = saturate(1.0 - rn + Turb * (turb - 0.5) * (0.35 + 0.9 * s));
    float body = edge * edge * (3.0 - 2.0 * edge);
    float along = pow(1.0 - s, 1.4) * saturate(s * 30.0 + 0.2);
    float glow = 0.3 * exp(-rn * rn * 1.4) * (0.6 + 0.8 * turb);
    float flame = FlameK * (body + glow) * along * (0.55 + 0.9 * turb);
    // The hot core right behind the nozzle.
    float core = 1.3 * exp(-x / (3.5 * R0)) * exp(-rn * rn * 3.0);
    // Shock cells: a thin bright Mach disk, then a diamond of recompressed gas.
    float shock = 0.0;
    if (Cells > 0.5)
    {
        float u = x / Lambda;
        float k = floor(u);
        if (k < Cells)
        {
            float f = u - k;
            float fade = exp(-0.4 * k) * CellVis;
            float w = Rj * (1.0 - 0.1 * k);
            float tri = saturate(1.0 - abs(f - 0.62) / 0.32);
            float dia = saturate(1.0 - r / max(0.8 * w * tri, 1e-3));
            float md = exp(-pow((f - 0.42) * Lambda / (0.07 * Lambda + 0.05 * R0), 2.0)) * saturate(1.5 - r / max(0.6 * w, 1e-3));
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
// Local space of the unit collar mesh: x 0..100 downstream, radius ~100.
float3 p = Pos * 0.01;
float time = fmod(Time, 600.0);
float3 nq = float3(p.y * 4.0, p.z * 4.0, p.x * 3.0 - time * 1.5) + Seed;
float n = 0.6 * F.Noise(nq) + 0.4 * F.Noise(nq * 2.7 + 5.1);
// Solid at the sharp leading edge, wispy and torn further back.
float erosion = (1.0 - n) * (0.15 + 0.95 * saturate(p.x));
return saturate(Alpha * 1.5 - erosion) * Intensity;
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
               ('Soot', 0.0), ('Steps', 8.0), ('Seed', 0.0), ('FlowSpeed', 6.0)]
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


def make_vapor():
    material, path = new_material('M_Vapor')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property('two_sided', True)
    world = node(material, unreal.MaterialExpressionWorldPosition, -1400, 0)
    vertex = node(material, unreal.MaterialExpressionVertexColor, -1400, 200)
    inputs = [('Pos', to_local(material, world, -1150, 0), ''),
              ('Time', node(material, unreal.MaterialExpressionTime, -1400, 350), ''),
              ('Alpha', vertex, 'A'),
              ('Intensity', scalar(material, 'Intensity', 0.0, -1400, 450), ''),
              ('Seed', scalar(material, 'Seed', 0.0, -1400, 550), '')]
    opacity = custom_node(material, VAPOR_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -600, 200, 'Vapour erosion')
    to_property(vector(material, 'Color', unreal.LinearColor(0.92, 0.93, 0.95, 1.0), -600, -200), '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(opacity, '', unreal.MaterialProperty.MP_OPACITY)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 400, r=1.0), '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(node(material, unreal.MaterialExpressionConstant, -400, 500, r=0.0), '', unreal.MaterialProperty.MP_SPECULAR)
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
// Soot and char: patchy at first (darker texture areas go first), then all over.
float grime = saturate(Char * 1.5 - 0.3 + (1.0 - saturate(rel)) * 0.5 * Char);
// Even white paint reflects at most about 85%.
return lerp(min(albedo, 0.85), float3(0.028, 0.024, 0.02), grime);
"""


def make_part():
    material, path = new_material('M_Part')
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
              ('Char', char, '')]
    base = custom_node(material, PART_COLOR_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -500, -300, 'Part colour')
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
    metal_clamped = node(material, unreal.MaterialExpressionSaturate, -550, 800)
    link(metal, '', metal_clamped, '')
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
    to_property(ao, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    to_property(vector(material, 'Emissive', unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -400, 1400), '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path)
    return material


PART_FINISHES = {
    # finish: texture set, tiles per metre, contrast, roughness scale/bias, metal scale/bias, normal strength, seams
    'Paint': ('Styrofoam004', 0.5, 0.25, 0.5, 0.25, 0.0, 0.0, 0.3, 1.0),
    'Foam': ('Styrofoam004', 1.0, 0.7, 0.5, 0.5, 0.0, 0.0, 1.0, 0.0),
    'Metal': ('Metal009', 1.0, 0.35, 1.0, 0.0, 1.0, 0.0, 0.5, 0.0),
    'Ablator': ('Rock030', 0.75, 0.6, 0.3, 0.65, 0.0, 0.0, 1.0, 0.0),
    'Tiles': ('Tiles140', 1.0, 1.0, 0.6, 0.35, 0.0, 0.0, 0.8, 0.0),
    'Concrete': ('Concrete034', 0.25, 0.6, 0.4, 0.55, 0.0, 0.0, 0.7, 0.0),
}


def make_part_instances(parent):
    folder = FOLDER + '/Parts'
    if not assets.does_directory_exist(folder):
        assets.make_directory(folder)
    luminance = surface_luminance()
    for finish_name, (texture_set, tiles, contrast, rough_scale, rough_bias, metal_scale, metal_bias, normal_strength, seams) in PART_FINISHES.items():
        name = 'MI_Part_' + finish_name
        path = folder + '/' + name
        if assets.does_asset_exist(path):
            assets.delete_asset(path)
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
        mel.update_material_instance(instance)
        assets.save_asset(path, only_if_is_dirty=False)
        log('saved ' + path)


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
            import_texture(source, NOISE, name + 'Tiles', False, unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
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
    for name, value in (('EarthRadiusKm', 6371.0), ('CloudTime', 0.0), ('CameraTwilight', 1.0), ('CloudShadowExtentKm', 40.0)):
        parameter = unreal.CollectionScalarParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', value)
        scalars.append(parameter)
    vectors = []
    for name, value in (('EarthCentre', (0.0, 0.0, -637100000.0)), ('EarthAxisX', (1.0, 0.0, 0.0)), ('EarthAxisY', (0.0, 1.0, 0.0)),
                        ('EarthAxisZ', (0.0, 0.0, 1.0)), ('CloudDrift', (0.0, 0.0, 0.0)), ('CloudWindDir', (1.0, 0.0, 0.0)),
                        ('SunDirection', (0.0, 0.0, 1.0)), ('CloudShadowCentre', (0.0, 0.0, 0.0))):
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


CLOUD_CALL = """return PlanetSimCloudDensity(Pos, AxisX, AxisY, AxisZ, EarthRadiusKm, Time, Drift, WindDir, SunDir, CameraTwilight, ShadowCentre, ShadowExtentKm, WeatherA, WeatherASampler, WeatherB, WeatherBSampler,
    ShapeNoise, ShapeNoiseSampler, DetailNoise, DetailNoiseSampler, ShapeTileKm, DetailTileKm, DetailStrength, CameraKm);"""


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
    camera_km = node(material, unreal.MaterialExpressionMultiply, -1250, -500, const_b=1e-5)
    link(camera_distance, '', camera_km, 'A')
    inputs = [('Pos', position, ''),
              ('AxisX', collection_parameter(material, collection, 'EarthAxisX', -1800, -150, rgb=True), ''),
              ('AxisY', collection_parameter(material, collection, 'EarthAxisY', -1800, -50, rgb=True), ''),
              ('AxisZ', collection_parameter(material, collection, 'EarthAxisZ', -1800, 50, rgb=True), ''),
              ('EarthRadiusKm', collection_parameter(material, collection, 'EarthRadiusKm', -1800, 150), ''),
              ('Time', collection_parameter(material, collection, 'CloudTime', -1800, 250), ''),
              ('Drift', collection_parameter(material, collection, 'CloudDrift', -2100, 250, rgb=True), ''),
              ('WindDir', collection_parameter(material, collection, 'CloudWindDir', -2100, 350, rgb=True), ''),
              ('SunDir', collection_parameter(material, collection, 'SunDirection', -2100, 450, rgb=True), ''),
              ('CameraTwilight', collection_parameter(material, collection, 'CameraTwilight', -2100, 550), ''),
              ('ShadowCentre', collection_parameter(material, collection, 'CloudShadowCentre', -2100, 650, rgb=True), ''),
              ('ShadowExtentKm', collection_parameter(material, collection, 'CloudShadowExtentKm', -2100, 750), ''),
              ('WeatherA', weather_texture_object(material, 'WeatherA', -1800, 350), ''),
              ('WeatherB', weather_texture_object(material, 'WeatherB', -1800, 470), ''),
              ('ShapeNoise', volume_texture_object(material, volumes.get('T_CloudShape'), -1800, 590), ''),
              ('DetailNoise', volume_texture_object(material, volumes.get('T_CloudDetail'), -1800, 710), ''),
              ('ShapeTileKm', scalar(material, 'ShapeTileKm', 18.0, -1500, 590), ''),
              ('DetailTileKm', scalar(material, 'DetailTileKm', 2.4, -1500, 690), ''),
              ('DetailStrength', scalar(material, 'DetailStrength', 0.35, -1500, 790), ''),
              ('CameraKm', camera_km, '')]
    cloud = custom_node(material, CLOUD_CALL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -1000, 0, 'Cloud density')
    cloud.set_editor_property('include_file_paths', ['/PlanetSim/Public/Clouds.ush'])

    def channel(index, y):
        mask = node(material, unreal.MaterialExpressionComponentMask, -750, y, r=index == 0, g=index == 1, b=index == 2, a=False)
        link(cloud, '', mask, '')
        return mask

    density, conservative, lightning = channel(0, -100), channel(1, 50), channel(2, 200)
    twilight = node(material, unreal.MaterialExpressionComponentMask, -750, -450, r=False, g=False, b=False, a=True)
    link(cloud, '', twilight, '')
    extinction = multiply(material, density, '', scalar(material, 'Extinction', 0.05, -750, -250), '', -550, -150)
    extinction = multiply(material, extinction, '', scalar(material, 'Fade', 1.0, -750, -330), '', -400, -150)
    to_property(extinction, '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)  # extinction, in the volume domain
    albedo = multiply(material, vector(material, 'Albedo', unreal.LinearColor(0.95, 0.95, 0.96, 1.0), -600, -500), '', twilight, '', -400, -450)
    to_property(albedo, '', unreal.MaterialProperty.MP_BASE_COLOR)
    flash = multiply(material, lightning, '', vector(material, 'LightningColor', unreal.LinearColor(4.0, 4.5, 6.0, 1.0), -750, 300), '', -400, 250)
    to_property(flash, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    # Clouds scatter mostly forward with some back-scatter; multiple scattering
    # (approximated in octaves) brightens their insides.
    advanced = node(material, unreal.MaterialExpressionVolumetricAdvancedMaterialOutput, -200, 150,
                    const_phase_g=0.6, const_phase_g2=-0.3, const_phase_blend=0.5,
                    multi_scattering_approximation_octave_count=2, const_multi_scattering_contribution=0.5,
                    const_multi_scattering_occlusion=0.5, const_multi_scattering_eccentricity=0.6)
    link(conservative, '', advanced, 'ConservativeDensity')
    # Light scattered many times inside the cloud: what makes its shaded side grey instead
    # of the sky's blue. Parameters, so PsCloudParam can tune them live.
    link(scalar(material, 'MultiScattering', 0.5, -500, 420), '', advanced, 'MultiScatteringContribution')
    link(scalar(material, 'MultiScatteringOcclusion', 0.25, -500, 520), '', advanced, 'MultiScatteringOcclusion')
    link(scalar(material, 'MultiScatteringEccentricity', 0.5, -500, 620), '', advanced, 'MultiScatteringEccentricity')
    finish(material, path)


def make_sky():
    material, path = new_material('M_Sky')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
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


try:
    if not assets.does_directory_exist(FOLDER):
        assets.make_directory(FOLDER)
    import_planet_textures()
    import_surface_textures()
    make_sky()
    make_rings()
    make_part_instances(make_part())
    make_fx_mesh()
    make_particle_additive()
    make_plume()
    make_plasma()
    make_vapor()
    make_particle_translucent()
    collection = make_parameter_collection()
    make_terrain(collection)
    volumes = import_noise_volumes()
    make_clouds(volumes)
    make_volumetric_clouds(collection, volumes)
    log('done')
except Exception as error:  # report clearly in the log; ue.ps1 looks for "done"
    unreal.log_error('PlanetSimAssets: failed: %s' % error)
