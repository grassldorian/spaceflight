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

	// Limits how far auto exposure brightens a dark scene (scene luminance, cd/m^2),
	// so a vessel in a planet's shadow doesn't brighten until every glow saturates
	// to white.
	inline void ClampExposure(FPostProcessSettings& Settings)
	{
		Settings.bOverride_AutoExposureMinBrightness = true;
		Settings.AutoExposureMinBrightness = 0.35f;
		Settings.bOverride_AutoExposureMaxBrightness = true;
		Settings.AutoExposureMaxBrightness = 20.0f;
	}
}
