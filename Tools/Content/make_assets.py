# Generates PlanetSim's material assets in Content/PlanetSim/Materials.
#
# Run through the editor (no window):
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 content
#
# Every asset is rebuilt from scratch, so this script is the source of truth:
# change it and rerun rather than editing the materials by hand. The game code
# loads these by path and falls back to engine materials when they're missing.
#
#   M_Part               lit, opaque: Color, Emissive (heat glow), Roughness, Metallic
#   M_FxMesh             additive, unlit: plumes, plasma sheath, vapour cone.
#                        Emissive = vertex colour x vertex alpha x Intensity, shaped
#                        between "bright where facing the camera" and "rim glow" by RimMix
#   M_ParticleAdditive   additive sprites (fire, sparks, glow) for instanced quads:
#                        per-instance custom data 0-2 = colour, 3 = brightness
#   M_ParticleTranslucent  translucent sprites (smoke, steam): custom data 0-2 = colour, 3 = opacity
#   M_Terrain            lit planet surface: ColorMap (face texture, alpha = water on
#                        Earth), Tint, WaterAmount, LandRoughness, WaterRoughness
#   M_Clouds             lit translucent cloud shell: CloudMap, Opacity, Fade
#   M_Sky                additive star and planet points: vertex colour x UV1.x
#                        (brightness) x Intensity, soft round falloff over UV0
#
# Planet textures are imported from Data/Raw/derived (made by
# Tools/Terrain/make_tiles.py) into Content/PlanetSim/Bodies/<Body>. When that
# folder is missing (no raw downloads) the existing textures are kept.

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


def make_part():
    material, path = new_material('M_Part')
    color = vector(material, 'Color', unreal.LinearColor(0.8, 0.8, 0.8, 1.0), -500, -200)
    emissive = vector(material, 'Emissive', unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -500, 0)
    roughness = scalar(material, 'Roughness', 0.55, -500, 200)
    metallic = scalar(material, 'Metallic', 0.15, -500, 300)
    to_property(color, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(roughness, '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(metallic, '', unreal.MaterialProperty.MP_METALLIC)
    finish(material, path)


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


def make_particle_translucent():
    material, path = new_material('M_ParticleTranslucent')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('used_with_instanced_static_meshes', True)
    rgb, opacity = instance_color(material, -1000, -300)
    falloff = sprite_falloff(material, 1.2, -400, 300)
    alpha = multiply(material, opacity, '', falloff, '', -150, 200)
    to_property(rgb, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    to_property(alpha, '', unreal.MaterialProperty.MP_OPACITY)
    finish(material, path)


BODIES = '/Game/PlanetSim/Bodies'
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())


def import_texture(source, folder, name, srgb, compression):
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
    texture.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    assets.save_asset(path, only_if_is_dirty=False)
    log('imported ' + path)


def import_planet_textures():
    derived = os.path.join(PROJECT, 'Data', 'Raw', 'derived')
    for body in ('Moon', 'Earth', 'Mars', 'Venus', 'Jupiter', 'Saturn', 'Neptune'):
        for face in range(6):
            import_texture(os.path.join(derived, body, 'color_f%d.png' % face), BODIES + '/' + body, 'T_%s_Color_F%d' % (body, face),
                           True, unreal.TextureCompressionSettings.TC_DEFAULT)
    for face in range(6):
        import_texture(os.path.join(derived, 'Earth', 'clouds_f%d.png' % face), BODIES + '/Earth', 'T_Earth_Clouds_F%d' % face,
                       False, unreal.TextureCompressionSettings.TC_GRAYSCALE)


def texture_parameter(material, name, default_path, sampler, x, y):
    texture = assets.load_asset(default_path) if assets.does_asset_exist(default_path) else None
    if texture is None:
        texture = unreal.load_asset('/Engine/EngineResources/DefaultTexture')
        sampler = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    return node(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y, parameter_name=name, texture=texture,
                sampler_type=sampler)


def make_terrain():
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

    roughness = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 350)
    link(land_rough, '', roughness, 'A')
    link(water_rough, '', roughness, 'B')
    link(water, '', roughness, 'Alpha')
    specular = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 550)
    link(node(material, unreal.MaterialExpressionConstant, -500, 600, r=0.3), '', specular, 'A')
    link(node(material, unreal.MaterialExpressionConstant, -500, 700, r=0.7), '', specular, 'B')
    link(water, '', specular, 'Alpha')
    to_property(final, '', unreal.MaterialProperty.MP_BASE_COLOR)
    to_property(roughness, '', unreal.MaterialProperty.MP_ROUGHNESS)
    to_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
    finish(material, path)


def make_clouds():
    material, path = new_material('M_Clouds')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    sampler = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE
    cloud = texture_parameter(material, 'CloudMap', BODIES + '/Earth/T_Earth_Clouds_F0', sampler, -1000, -100)
    # Finer structure: the same map, much smaller, breaking up the soft edges.
    uv = node(material, unreal.MaterialExpressionTextureCoordinate, -1400, 150, u_tiling=13.7, v_tiling=11.3)
    detail = texture_parameter(material, 'CloudMap', BODIES + '/Earth/T_Earth_Clouds_F0', sampler, -1000, 150)
    link(uv, '', detail, 'UVs')
    detail_mix = node(material, unreal.MaterialExpressionLinearInterpolate, -750, 150)
    link(node(material, unreal.MaterialExpressionConstant, -900, 300, r=0.85), '', detail_mix, 'A')
    link(node(material, unreal.MaterialExpressionConstant, -900, 380, r=1.1), '', detail_mix, 'B')
    link(detail, 'R', detail_mix, 'Alpha')
    opacity = scalar(material, 'Opacity', 0.95, -1000, 450)
    fade = scalar(material, 'Fade', 1.0, -1000, 550)
    alpha = multiply(material, cloud, 'R', detail_mix, '', -600, 0)
    alpha = multiply(material, alpha, '', opacity, '', -450, 100)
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
    make_terrain()
    make_clouds()
    make_sky()
    make_rings()
    make_part()
    make_fx_mesh()
    make_particle_additive()
    make_particle_translucent()
    log('done')
except Exception as error:  # report clearly in the log; ue.ps1 looks for "done"
    unreal.log_error('PlanetSimAssets: failed: %s' % error)
