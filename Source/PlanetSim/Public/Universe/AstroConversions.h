// Conversions between AstroCore space and Unreal space.
//
// AstroCore: right-handed axes, metres, double precision.
// Unreal:    left-handed axes (X forward, Y right, Z up), centimetres.
//
// The mapping flips Y and scales positions by 100. That keeps the physical
// picture the same: an orbit that is counter-clockwise seen from +Z in AstroCore
// is still counter-clockwise seen from above in the editor.
//
// Rules:
//  - Do all orbital maths (cross products, orbit normals, angular momentum) in
//    AstroCore space. Because of the mirror, a cross product taken in Unreal
//    space points the opposite way.
//  - Express things relative to the reference frame first (frame-local, in
//    AstroCore doubles), then convert the small vector. Never convert
//    heliocentric positions directly.
//  - Angular velocities and rotation axes are pseudovectors: under the mirror
//    they map as (-x, y, -z), unlike positions and directions.
#pragma once

#include "CoreMinimal.h"
#include "Engine/Scene.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

namespace PlanetSim
{
	// Unreal units per metre.
	inline constexpr double UnrealUnitsPerMeter = 100.0;

	// Positions, velocities and accelerations (metres -> centimetres).
	inline FVector ToUnreal(const astro::Vec3d& Meters)
	{
		return FVector(Meters.x, -Meters.y, Meters.z) * UnrealUnitsPerMeter;
	}

	inline astro::Vec3d ToAstro(const FVector& UnrealUnits)
	{
		const FVector Meters = UnrealUnits / UnrealUnitsPerMeter;
		return astro::Vec3d(Meters.X, -Meters.Y, Meters.Z);
	}

	inline FVector ToUnrealVelocity(const astro::Vec3d& MetersPerSecond) { return ToUnreal(MetersPerSecond); }
	inline astro::Vec3d ToAstroVelocity(const FVector& UnrealUnitsPerSecond) { return ToAstro(UnrealUnitsPerSecond); }

	// Unit directions (no scaling).
	inline FVector DirectionToUnreal(const astro::Vec3d& Direction)
	{
		return FVector(Direction.x, -Direction.y, Direction.z);
	}

	inline astro::Vec3d DirectionToAstro(const FVector& Direction)
	{
		return astro::Vec3d(Direction.X, -Direction.Y, Direction.Z);
	}

	// Angular velocity in rad/s (pseudovector, no scaling).
	inline FVector AngularVelocityToUnreal(const astro::Vec3d& Omega)
	{
		return FVector(-Omega.x, Omega.y, -Omega.z);
	}

	inline astro::Vec3d AngularVelocityToAstro(const FVector& Omega)
	{
		return astro::Vec3d(-Omega.X, Omega.Y, -Omega.Z);
	}

	// Mirroring Y turns a rotation about axis n into a rotation about (-nx, ny, -nz).
	inline FQuat ToUnreal(const astro::Quatd& Q)
	{
		return FQuat(-Q.x, Q.y, -Q.z, Q.w);
	}

	inline astro::Quatd ToAstro(const FQuat& Q)
	{
		return astro::Quatd(Q.W, -Q.X, Q.Y, -Q.Z);
	}

	inline FQuat RotationToUnreal(const astro::Mat3d& Rotation)
	{
		return ToUnreal(astro::Quatd::FromMatrix(Rotation));
	}
}

namespace PlanetSim
{
	inline FString BodyName(astro::BodyId Body) { return UTF8_TO_TCHAR(astro::GetBody(Body).name); }

	// The game's camera: a photoreal image shot through a cinematic lens.
	//  - Auto exposure within a daylight-to-dusk range (EV100; the Sun here is 10 lux), so a
	//    vessel in a planet's shadow doesn't brighten until every glow saturates;
	//    local exposure keeps a bright plume and a dark sky readable together.
	//  - A little bloom round bright sources (sun, plumes, plasma): every pixel bleeds by it, so more
	//    than this veils the whole picture.
	//  - A filmic grade: a touch of contrast and saturation, a soft vignette, a hint
	//    of chromatic fringing, gentle motion blur.
	// The darkest picture the exposure opens up for. A black sky round a sunlit ship is no reason to:
	// a camera in space is set for the ship (SpaceSunlight 1), one in the dark opens up.
	inline float DarkestExposure(double SpaceSunlight)
	{
		return static_cast<float>(0.35 + 0.55 * SpaceSunlight);
	}

	// The light that looks white (K): the Sun's own in space; on the ground by day what the air
	// leaves of it, as with a camera set to daylight (clouds looked brown otherwise). It isn't
	// followed into the evening, or sunsets would lose their colour.
	inline float WhiteBalance(double AirSunlight)
	{
		return static_cast<float>(6500.0 - 900.0 * AirSunlight);
	}

	inline void ApplyCameraLook(FPostProcessSettings& S)
	{
		S.bOverride_AutoExposureMinBrightness = true;
		S.AutoExposureMinBrightness = DarkestExposure(0.0);
		S.bOverride_AutoExposureMaxBrightness = true;
		S.AutoExposureMaxBrightness = 2.5f;  // daylight: a view full of sunlit cloud stays white instead of going grey
		// The engine's own setting is one stop brighter than the meter, which whites out painted tanks.
		S.bOverride_AutoExposureBias = true;
		S.AutoExposureBias = 0.4f;
		S.bOverride_AutoExposureSpeedUp = true;
		S.AutoExposureSpeedUp = 2.5f;
		S.bOverride_AutoExposureSpeedDown = true;
		S.AutoExposureSpeedDown = 1.2f;
		S.bOverride_LocalExposureHighlightContrastScale = true;
		S.LocalExposureHighlightContrastScale = 0.75f;
		S.bOverride_LocalExposureShadowContrastScale = true;
		S.LocalExposureShadowContrastScale = 0.85f;
		S.bOverride_LocalExposureDetailStrength = true;
		S.LocalExposureDetailStrength = 1.0f;

		S.bOverride_BloomIntensity = true;
		S.BloomIntensity = 0.4f;
		S.bOverride_LensFlareIntensity = true;
		S.LensFlareIntensity = 0.0f;  // its ghosts are flat discs; the starburst (M_SunGlare) replaces them
		S.bOverride_LensFlareThreshold = true;
		S.LensFlareThreshold = 6.0f;
		S.bOverride_LensFlareBokehSize = true;
		S.LensFlareBokehSize = 1.5f;

		S.bOverride_WhiteTemp = true;
		S.WhiteTemp = WhiteBalance(0.0);
		S.bOverride_ColorSaturation = true;
		S.ColorSaturation = FVector4(1.06, 1.06, 1.06, 1.0);
		S.bOverride_ColorContrast = true;
		S.ColorContrast = FVector4(1.05, 1.05, 1.05, 1.0);
		S.bOverride_VignetteIntensity = true;
		S.VignetteIntensity = 0.22f;
		S.bOverride_SceneFringeIntensity = true;
		S.SceneFringeIntensity = 0.05f;

		S.bOverride_AmbientOcclusionIntensity = true;
		S.AmbientOcclusionIntensity = 0.65f;
		S.bOverride_AmbientOcclusionRadius = true;
		S.AmbientOcclusionRadius = 150.0f;
		S.bOverride_MotionBlurAmount = true;
		S.MotionBlurAmount = 0.2f;
		S.bOverride_MotionBlurMax = true;
		S.MotionBlurMax = 2.0f;
	}
}
