// Conversions between AstroCore space and Unreal space.
//
// AstroCore: right-handed axes, metres, double precision.
// Unreal:    left-handed axes (X forward, Y right, Z up), centimetres.
//
// The mapping flips Y and scales by 100. That keeps the physical picture
// the same: an orbit that is counter-clockwise seen from +Z in AstroCore is
// still counter-clockwise seen from above in the editor.
//
// Rules:
//  - Do all orbital maths (cross products, orbit normals, angular momentum) in
//    AstroCore space. Because of the mirror, a cross product taken in Unreal
//    space points the opposite way.
//  - Subtract the floating origin in AstroCore doubles first, then convert the
//    small relative vector. Never convert heliocentric positions directly.
#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"

namespace PlanetSim
{
	// Unreal units per metre.
	inline constexpr double UnrealUnitsPerMeter = 100.0;

	inline FVector ToUnreal(const astro::Vec3d& Meters)
	{
		return FVector(Meters.x, -Meters.y, Meters.z) * UnrealUnitsPerMeter;
	}

	inline astro::Vec3d ToAstro(const FVector& UnrealUnits)
	{
		const FVector Meters = UnrealUnits / UnrealUnitsPerMeter;
		return astro::Vec3d(Meters.X, -Meters.Y, Meters.Z);
	}

	// Directions and velocities use the same axis flip and scale as positions.
	inline FVector ToUnrealVelocity(const astro::Vec3d& MetersPerSecond) { return ToUnreal(MetersPerSecond); }
	inline astro::Vec3d ToAstroVelocity(const FVector& UnrealUnitsPerSecond) { return ToAstro(UnrealUnitsPerSecond); }

	// Mirroring Y turns a rotation about axis n into a rotation about (-nx, ny, -nz).
	inline FQuat ToUnreal(const astro::Quatd& Q)
	{
		return FQuat(-Q.x, Q.y, -Q.z, Q.w);
	}

	inline astro::Quatd ToAstro(const FQuat& Q)
	{
		return astro::Quatd(Q.W, -Q.X, Q.Y, -Q.Z);
	}
}
