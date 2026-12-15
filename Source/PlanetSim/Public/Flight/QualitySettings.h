#pragma once

#include "CoreMinimal.h"

// Graphics presets: Low, Medium (the default, 60 fps on a GTX 1060 at 1080p), High
// and Epic. Each sets the engine's scalability groups and PlanetSim's own effect
// budgets. Set with the console variable `ps.Quality 0-3`, `PsQuality 0-3` in
// flight, or the menu's settings page; saved in GameUserSettings.ini. Single options
// (EQualityOption) can have a level of their own.
//
//   Low     engine Medium; TAA; plumes 6 ray steps; clouds 128 samples a ray (256 under a deck), 4 towards the Sun
//   Medium  engine High;   TAA; plumes 8 steps; clouds 192 (480) / 5
//   High    engine Epic;   TSR; plumes 16 steps; clouds 384 (720) / 10; heat haze
//   Epic    engine Epic with 4K shadow maps; TSR; plumes 24 steps; clouds always traced at half resolution, 768 (1024) / 16
// Low and Medium trace clouds at quarter resolution, High at half from below 30 km, Epic always.
enum class EQualityOption : uint8
{
	Resolution,    // per cent of the screen's, 50 to 100; 0 to 3 don't occur
	Clouds,        // the rest: 0 to 3
	Shadows,
	Effects,       // plumes, plasma, aurora, heat haze
	Textures,
	Landscape,     // boulders, plants, how far details are drawn
	AntiAliasing,  // 0 TAA, 1 TSR
	Count
};

namespace PlanetSimQuality
{
	PLANETSIM_API int32 GetLevel();
	// Choosing a preset drops every option's own level.
	PLANETSIM_API void SetLevel(int32 Level);
	PLANETSIM_API const TCHAR* LevelName(int32 Level);

	// An option's own level, or -1: the preset's.
	PLANETSIM_API int32 GetOwn(EQualityOption Option);
	PLANETSIM_API void SetOwn(EQualityOption Option, int32 Level);
	// What is in effect.
	PLANETSIM_API int32 GetLevel(EQualityOption Option);
	PLANETSIM_API int32 PresetLevel(EQualityOption Option, int32 Preset);
	PLANETSIM_API bool IsCustom();
	// Reads the saved preset and applies it (engine settings only in a game, never in the editor).
	PLANETSIM_API void ApplySaved();

	// Ray-march samples through a plume or plasma volume.
	PLANETSIM_API int32 VolumeSteps();
	// Refraction behind engines and around supersonic shocks.
	PLANETSIM_API bool HeatHaze();
	// Boulders per fine terrain chunk, relative to High.
	PLANETSIM_API float RockDensity();
	// The most octaves of gullies the terrain shader draws where a chunk's vertices are too far apart
	// (0: none). ps.GullyOctaves overrides it.
	PLANETSIM_API int32 GullyOctaves();
	// And how far from the camera it draws them (m).
	PLANETSIM_API float GullyDistance();
	// Volumetric cloud samples along view rays (x 96) and towards the Sun (x 10).
	// UnderDeck (0..1): under a deck of low clouds. Its underside fills the sky and rays end in it
	// soon, so they are traced finer and not as far.
	PLANETSIM_API float CloudSampleScale(double UnderDeck = 0.0);
	// The aurora is traced at this share of the screen's resolution, with so many steps a ray.
	PLANETSIM_API float AuroraResolution();
	PLANETSIM_API int32 AuroraSteps();
	PLANETSIM_API float CloudShadowSampleScale();
	// How far the clouds trace towards the Sun for their own shadowing, km.
	PLANETSIM_API float CloudShadowTraceKm();
	// The transmittance at which a cloud ray stops.
	PLANETSIM_API float CloudStopTransmittance();
	// How far rays are traced through the cloud layer, km (distant towers and the horizon).
	PLANETSIM_API float CloudTraceDistanceKm(double UnderDeck = 0.0);
	// The volumetric render target mode for clouds seen from near the ground or from high up.
	PLANETSIM_API int32 CloudRenderTargetMode(double AltitudeKm);
	// Sets that mode, and how the haze in front of clouds is drawn, for the camera's height (when it
	// changes; nothing in the editor).
	PLANETSIM_API void UpdateCloudView(double AltitudeKm);
	// How far the engine's table of the air in front of things reaches (km), for a camera this high over a
	// planet of that radius, and from what height that air is traced for each pixel instead.
	PLANETSIM_API double AirTableKm(double AltitudeKm, double RadiusKm);
	PLANETSIM_API bool TracesAir(double AltitudeKm);
	PLANETSIM_API void UpdateAirView(double AltitudeKm, double RadiusKm);
	// How strong the Sun's shafts are this high (0..1, in eighths): they are sunlight in haze.
	PLANETSIM_API double SunShafts(double AltitudeKm);
}
