"""The cloud layer seen from high up (Phase 17): its pattern texture, its material and its shadows.

Run from make_assets.py (group 'cloudlayer', and in a full run), which passes its own helpers:

    PLANETSIM_ASSETS=cloudlayer powershell -ExecutionPolicy Bypass -File Tools\\ue.ps1 content

- T_CloudPatterns: the cloud patterns (Tools/Content/make_cloud_patterns.py) as a 128^3 volume texture.
- M_CloudLayer: the clouds, drawn per pixel by Shaders/Public/CloudLayer.ush on a sphere outside the
  highest cloud tops (ACelestialBodyActor::BuildClouds). Unlit and premultiplied: the shader works out
  the sunlight, the sky light and the air in front itself.
- M_SunClouds: a light function for the Sun, the layer's shadows on the ground, sea and craft, and the
  eclipses of M_SunShadow (AUniverseDirector uses it instead of M_SunShadow while the layer is drawn).
"""
import os
import types

import unreal

LAYER_INCLUDES = ['/PlanetSim/Public/Clouds.ush', '/PlanetSim/Public/CloudLayer.ush']

CLOUD_LAYER_HLSL = r"""
// Local space is body-fixed with Unreal's mirrored y, cm. The mesh only says which pixels to shade.
float3 cam = float3(Cam.x, -Cam.y, Cam.z) * 1e-5;
float3 toPos = float3(Pos.x, -Pos.y, Pos.z) * 1e-5 - cam;
float meshKm = length(toPos);
FPslView v = (FPslView)0;
v.camera = cam;
v.dir = toPos / meshKm;
// The ground or a craft in front of the clouds ends the ray.
v.tMax = meshKm * SceneDepth / max(PixelDepth, 1e-3);
v.radius = EarthRadiusKm;
v.sun = normalize(float3(LocalSun.x, -LocalSun.y, LocalSun.z));
v.drift = Drift;
v.time = Time;
v.cyclone = Cyclone;
v.pixel = max(length(ddx(v.dir)), length(ddy(v.dir)));  // the angle a pixel covers
v.steps = Steps;
v.shadowSteps = ShadowSteps;
v.haze = 1.0;
v.hidden = 0;
float4 c = PlanetSimCloudLayer(v, WeatherMap, WeatherWind, WeatherMapSampler, Patterns, PatternsSampler);
// Per unit of sunlight to luminance: the Sun's illuminance above the air (eclipses included), / pi.
float3 sun = ResolvedView.AtmosphereLightIlluminanceOuterSpace[0].rgb * 0.3183;
return float4(c.rgb * sun, c.a) * Fade;
"""

SUN_CLOUDS_HLSL = r"""
float lit = PSSunlit(FromCamera, ToSun, SunRadius, OccluderA, OccluderB, Here);
if (Fade <= 0.0 || lit <= 0.0)
{
    return lit;
}
// Where the lit pixel is: body-fixed, km (EarthAxis* are the body's axes in the world).
float3 rel = FromCamera + (CameraWS - EarthCentre) * 1e-5;
float3 p = float3(dot(rel, AxisX), -dot(rel, AxisY), dot(rel, AxisZ));
FPslView v = (FPslView)0;
v.radius = EarthRadiusKm;
v.sun = normalize(float3(dot(ToSun, AxisX), -dot(ToSun, AxisY), dot(ToSun, AxisZ)));
v.drift = Drift;
v.time = Time;
v.cyclone = Cyclone;
// The clouds near the camera have their shadows in a picture; farther away, and from high up, it is the far layer's.
float known = 0.0, near = 1.0, shade = 1.0;
BRANCH if (Near > 0.0)
{
    near = PlanetSimNearCloudShade(p, v.sun, v.radius, CloudTurn.xy, NearShade, NearShadeSampler, NearFrames, known);
    known *= Near;
}
BRANCH if (known < 0.999)
{
    shade = PlanetSimCloudShadow(p, v, WeatherMap, WeatherWind, WeatherMapSampler, Patterns, PatternsSampler);
}
shade = lerp(shade, near, known);
return lit * lerp(1.0, shade, Fade);
"""


def import_patterns(g, file='cloud_patterns.png', name='T_CloudPatterns'):
    """16 x 8 tiles of 128 x 128 as a volume texture."""
    source = os.path.join(g.PROJECT, 'Data', 'Raw', 'derived', 'Noise', file)
    path = g.NOISE + '/' + name
    written = g.import_texture(source, g.NOISE, name + 'Tiles', False, unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP, wrap=True)
    if not written and g.assets.does_asset_exist(path):
        return g.assets.load_asset(path)
    if not g.assets.does_asset_exist(g.NOISE + '/' + name + 'Tiles'):
        return None
    tiles = g.assets.load_asset(g.NOISE + '/' + name + 'Tiles')
    if g.assets.does_asset_exist(path):
        g.assets.delete_asset(path)
    volume = g.tools.create_asset(name, g.NOISE, unreal.VolumeTexture, unreal.VolumeTextureFactory())
    volume.set_editor_property('srgb', False)
    volume.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    volume.set_editor_property('filter', unreal.TextureFilter.TF_TRILINEAR)
    # Each of these rebuilds the volume from the tiles (PostEditChangeProperty).
    volume.set_editor_property('source2d_texture', tiles)
    volume.set_editor_property('source2d_tile_size_x', 128)
    volume.set_editor_property('source2d_tile_size_y', 128)
    g.assets.save_asset(path, only_if_is_dirty=False)
    g.log('volume ' + path)
    return volume


def import_feathers(g):
    """The high clouds' feathers. All of it stays in memory: no material asks for it, so nothing would stream it in."""
    path = g.NOISE + '/T_CloudFeathers'
    source = os.path.join(g.PROJECT, 'Data', 'Raw', 'derived', 'Noise', 'cloud_feathers.png')
    g.import_texture(source, g.NOISE, 'T_CloudFeathers', False, unreal.TextureCompressionSettings.TC_BC7, wrap=True)
    texture = g.assets.load_asset(path) if g.assets.does_asset_exist(path) else None
    if texture and not texture.get_editor_property('never_stream'):
        texture.set_editor_property('never_stream', True)
        g.assets.save_asset(path, only_if_is_dirty=False)


def weather_inputs(g, material, collection, x, y):
    """What CloudLayer.ush reads about the weather and the clouds' drift."""
    return [('EarthRadiusKm', g.collection_parameter(material, collection, 'EarthRadiusKm', x, y), ''),
            ('Time', g.collection_parameter(material, collection, 'CloudTime', x, y + 100), ''),
            ('Drift', g.collection_parameter(material, collection, 'CloudDrift', x, y + 200, rgb=True), ''),
            ('Cyclone', g.collection_parameter(material, collection, 'CloudCyclone', x, y + 300), ''),
            ('WeatherMap', g.weather_texture_object(material, 'WeatherMap', x, y + 400), ''),
            ('WeatherWind', g.weather_texture_object(material, 'WeatherWind', x, y + 550), '')]


def make_cloud_layer(g, collection, patterns):
    material, path = g.new_material('M_CloudLayer')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ALPHA_COMPOSITE)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    # The shader draws the air in front of the clouds itself.
    material.set_editor_property('use_translucency_vertex_fog', False)
    world = g.node(material, unreal.MaterialExpressionWorldPosition, -1900, -400)
    camera = g.node(material, unreal.MaterialExpressionCameraPositionWS, -1900, -250)
    local_sun = g.node(material, unreal.MaterialExpressionTransform, -1600, 0,
                       transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                       transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    g.link_input(g.collection_parameter(material, collection, 'SunDirection', -1900, 0, rgb=True), '', local_sun, ['', 'Input'])
    inputs = [('Pos', g.to_local(material, world, -1600, -400), ''),
              ('Cam', g.to_local(material, camera, -1600, -250), ''),
              ('SceneDepth', g.node(material, unreal.MaterialExpressionSceneDepth, -1600, -150), ''),
              ('PixelDepth', g.node(material, unreal.MaterialExpressionPixelDepth, -1600, -80), ''),
              ('LocalSun', local_sun, '')]
    inputs += weather_inputs(g, material, collection, -1600, 100)
    inputs += [('Patterns', g.volume_texture_object(material, patterns, -1600, 750), ''),
               ('Steps', g.scalar(material, 'Steps', 6.0, -1600, 900), ''),
               ('ShadowSteps', g.scalar(material, 'ShadowSteps', 2.0, -1600, 1000), ''),
               ('Fade', g.scalar(material, 'Fade', 1.0, -1600, 1100), '')]
    layer = g.custom_node(material, CLOUD_LAYER_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs, -1000, 0, 'Cloud layer')
    layer.set_editor_property('include_file_paths', LAYER_INCLUDES)
    light = g.node(material, unreal.MaterialExpressionComponentMask, -700, -100, r=True, g=True, b=True, a=False)
    g.link(layer, '', light, '')
    cover = g.node(material, unreal.MaterialExpressionComponentMask, -700, 100, r=False, g=False, b=False, a=True)
    g.link(layer, '', cover, '')
    g.to_property(light, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    g.to_property(cover, '', unreal.MaterialProperty.MP_OPACITY)
    g.finish(material, path)


def make_sun_clouds(g, collection, patterns):
    material, path = g.new_material('M_SunClouds')
    material.set_editor_property('material_domain', unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    inputs = g.sun_shadow_inputs(material, collection, -1600, -600)
    inputs += [('CameraWS', g.node(material, unreal.MaterialExpressionCameraPositionWS, -1600, 0), ''),
               ('EarthCentre', g.collection_parameter(material, collection, 'EarthCentre', -1600, 100, rgb=True), ''),
               ('AxisX', g.collection_parameter(material, collection, 'EarthAxisX', -1600, 200, rgb=True), ''),
               ('AxisY', g.collection_parameter(material, collection, 'EarthAxisY', -1600, 300, rgb=True), ''),
               ('AxisZ', g.collection_parameter(material, collection, 'EarthAxisZ', -1600, 400, rgb=True), '')]
    inputs += weather_inputs(g, material, collection, -1600, 500)
    inputs += [('Patterns', g.volume_texture_object(material, patterns, -1600, 1150), ''),
               ('Fade', g.scalar(material, 'Fade', 1.0, -1600, 1300), ''),
               ('Near', g.scalar(material, 'Near', 0.0, -1600, 1400), ''),
               ('CloudTurn', g.node(material, unreal.MaterialExpressionVectorParameter, -1600, 1500, parameter_name='CloudTurn',
                                    default_value=unreal.LinearColor(1.0, 0.0, 0.0, 0.0)), ''),
               ('NearShade', g.weather_texture_object(material, 'NearShade', -1600, 1650), ''),
               ('NearFrames', g.weather_texture_object(material, 'NearFrames', -1600, 1800), '')]
    sunlit = g.custom_node(material, SUN_CLOUDS_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -900, 0, 'Sunlit under the clouds')
    sunlit.set_editor_property('include_file_paths', ['/PlanetSim/Public/SunShadow.ush', '/PlanetSim/Public/CloudShade.ush'] + LAYER_INCLUDES)
    g.to_property(sunlit, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    g.finish(material, path)


def make_grid(namespace):
    """What the clouds near the camera need (Shaders/Private/CloudGrid.ush): T_CloudBillows and T_CloudFeathers, baked by
    Tools/Content/make_cloud_billows.py and make_cloud_feathers.py, and their shadows in M_SunClouds."""
    g = types.SimpleNamespace(**namespace)
    import_patterns(g, 'cloud_billows.png', 'T_CloudBillows')
    import_feathers(g)
    make_sun_clouds(g, g.make_parameter_collection(keep=True), import_patterns(g))


def make_all(namespace):
    """namespace: make_assets.py's globals (its helpers and paths)."""
    g = types.SimpleNamespace(**namespace)
    collection = g.make_parameter_collection(keep=True)
    patterns = import_patterns(g)
    make_cloud_layer(g, collection, patterns)
