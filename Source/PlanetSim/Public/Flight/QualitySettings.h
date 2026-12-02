#pragma once

#include "CoreMinimal.h"

// Graphics presets: Low, Medium (the default, 60 fps on a GTX 1060 at 1080p), High
// and Epic. Each sets the engine's scalability groups and PlanetSim's own effect
// budgets. Set with the console variable `ps.Quality 0-3`, `PsQuality 0-3` in
// flight, or the button on the main menu; saved in GameUserSettings.ini.
//
//   Low     engine Medium; TAA; plumes 6 ray steps; clouds 80 samples a ray, 4 towards the Sun
//   Medium  engine High;   TAA; plumes 8 steps; clouds 128 / 6
//   High    engine Epic;   TSR; plumes 16 steps; clouds 256 / 10
//   Epic    engine Epic with 4K shadow maps; TSR; plumes 24 steps; clouds always traced at half resolution, 512 / 16
// Low and Medium trace clouds at quarter resolution, High at half from high up, Epic always at half.
namespace PlanetSimQuality
{
	PLANETSIM_API int32 GetLevel();
	PLANETSIM_API void SetLevel(int32 Level);
	PLANETSIM_API const TCHAR* LevelName(int32 Level);
	// Reads the saved preset and applies it (engine settings only in a game, never in the editor).
	PLANETSIM_API void ApplySaved();

	// Ray-march samples through a plume or plasma volume.
	PLANETSIM_API int32 VolumeSteps();
	// Refraction behind engines and around supersonic shocks.
	PLANETSIM_API bool HeatHaze();
	// Boulders per fine terrain chunk, relative to High.
	PLANETSIM_API float RockDensity();
	// Volumetric cloud samples along view rays (x 96) and towards the Sun (x 10).
	PLANETSIM_API float CloudSampleScale();
	PLANETSIM_API float CloudShadowSampleScale();
	// How far the clouds trace towards the Sun for their own shadowing, km.
	PLANETSIM_API float CloudShadowTraceKm();
	// The transmittance at which a cloud ray stops.
	PLANETSIM_API float CloudStopTransmittance();
	// How far rays are traced through the cloud layer, km (distant towers and the horizon).
	PLANETSIM_API float CloudTraceDistanceKm();
	// The volumetric render target mode for clouds seen from near the ground or from high up.
	PLANETSIM_API int32 CloudRenderTargetMode(bool bFromAbove);
	// Sets that mode for the camera's height (when it changes; nothing in the editor).
	PLANETSIM_API void UpdateCloudView(bool bFromAbove);
}
