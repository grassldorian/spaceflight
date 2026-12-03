#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

namespace PlanetSim
{
	// A round parachute canopy as a procedural mesh: gores that bulge between their seams, a vent at
	// the crown, a scalloped skirt and the lines down to where they meet. Section 0 is the coloured
	// cloth, 1 the white cloth (every other gore) and 2 the lines.
	//
	// Component space in cm: the lines meet at the origin, the crown is up +Z. Radius is that of the
	// skirt when open. Inflation goes from 0 (a streamer) to 1 (open); only the vertices change with
	// it, so call it again (about 2 ms) to fill the canopy.
	PLANETSIM_API void BuildCanopy(UProceduralMeshComponent& Mesh, double RadiusMeters, double LineMeters, double Inflation);
}
