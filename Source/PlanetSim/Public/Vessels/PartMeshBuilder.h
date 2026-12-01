#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"
#include "Vessel/PartDefinition.h"

namespace PlanetSim
{
	// Triangle mesh of a part's surface of revolution, already in the vessel's
	// Unreal component space (craft space mirrored, centimetres).
	struct FPartMesh
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<int32> Triangles;
		// Points of the convex hull used for collision.
		TArray<FVector> HullPoints;
	};

	// Builds the lathe mesh of a part placed at Position/Rotation in craft space.
	PLANETSIM_API FPartMesh BuildPartMesh(const vessel::PartDefinition& Definition, const astro::Vec3d& Position,
		const astro::Quatd& Rotation, int32 Segments = 32);
}
