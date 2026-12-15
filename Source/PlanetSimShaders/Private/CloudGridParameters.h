#pragma once

#include "GlobalShader.h"
#include "RenderGraphResources.h"
#include "ShaderParameterStruct.h"

// What the shaders of CloudPass and CloudMaps know about the clouds (Shaders/Private/CloudGrid.usf).
namespace PlanetSimClouds
{
	constexpr int32 MaxLevels = 6;  // PC_MAX_LEVELS
	constexpr double TopKm = 8.0;  // no cloud is higher
}

BEGIN_SHADER_PARAMETER_STRUCT(FCloudGridParameters, )
	SHADER_PARAMETER_TEXTURE(Texture3D, PcShape)
	SHADER_PARAMETER_TEXTURE(Texture3D, PcBillows)
	SHADER_PARAMETER_TEXTURE(Texture2D, PcFeathers)
	SHADER_PARAMETER_TEXTURE(Texture2D, PcWeatherA)
	SHADER_PARAMETER_TEXTURE(Texture2D, PcWeatherB)
	SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float2>, PcClouds)
	SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float2>, PcLit)
	SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float>, PcGaps)
	SHADER_PARAMETER_SAMPLER(SamplerState, PcWrap)
	SHADER_PARAMETER_SAMPLER(SamplerState, PcLatLon)
	SHADER_PARAMETER_SAMPLER(SamplerState, PcClamp)
	SHADER_PARAMETER(FVector4f, PcCamera)
	SHADER_PARAMETER(FVector4f, PcSun)
	SHADER_PARAMETER(FVector4f, PcGrid)
	SHADER_PARAMETER(FVector4f, PcGrid2)
	SHADER_PARAMETER_ARRAY(FVector4f, PcEast, [PlanetSimClouds::MaxLevels])
	SHADER_PARAMETER_ARRAY(FVector4f, PcNorth, [PlanetSimClouds::MaxLevels])
	SHADER_PARAMETER_ARRAY(FVector4f, PcZenith, [PlanetSimClouds::MaxLevels])
	SHADER_PARAMETER_ARRAY(FVector4f, PcBox, [PlanetSimClouds::MaxLevels])
	SHADER_PARAMETER_ARRAY(FVector4f, PcToBody, [3])
	SHADER_PARAMETER(FVector4f, PcCyclone)
END_SHADER_PARAMETER_STRUCT()
