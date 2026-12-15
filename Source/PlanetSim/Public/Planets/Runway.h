// The runway south-west of the launch pad: where it is and what of the ground is paved.
#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"

namespace PlanetSim::Runway
{
	// Its middle, metres east and north of the pad; it runs east-west (09/27).
	inline constexpr double East = -2600.0, North = -4600.0;
	inline constexpr double Height = 1.5;     // m above the sea, all along
	inline constexpr double Length = 3000.0, Width = 45.0;
	inline constexpr double Section = 100.0;  // m, one model
	inline constexpr double Lift = 0.05;      // m the paving stands above the ground under it
	// The ground is level this far from its middle line and its ends, and back to the land's own shape here.
	inline constexpr double LevelAside = 150.0, LevelBeyond = 400.0, BlendAside = 450.0;

	// Body-fixed direction of a place on or by it: metres along it (east of its middle) and left of it (north).
	PLANETSIM_API astro::Vec3d Place(double Along, double Left = 0.0);
	PLANETSIM_API astro::Vec3d Middle();
	PLANETSIM_API astro::Vec3d AlongIt();  // unit, the way it runs (east)
	// The reverse: where a direction is along and left of it (m).
	PLANETSIM_API void Locate(const astro::Vec3d& Direction, double& OutAlong, double& OutLeft);
	PLANETSIM_API bool IsPaved(const astro::Vec3d& Direction);
}
