#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"
#include "ProceduralMeshComponent.h"
#include "Vessel/PartDefinition.h"

class UMaterialInterface;

namespace PlanetSim
{
	// Triangle mesh of a part's surface of revolution, already in the vessel's
	// Unreal component space (craft space mirrored, centimetres).
	struct FPartMesh
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		// Texture coordinates in metres: u around (a whole, even number of metres per
		// turn, so textures tiling every 2, 1 or 0.5 m wrap without a seam), v along
		// the profile. End caps are mapped flat.
		TArray<FVector2D> UVs;
		TArray<FProcMeshTangent> Tangents;  // along +u
		TArray<int32> Triangles;
		// Points of the convex hull used for collision.
		TArray<FVector> HullPoints;
	};

	// Builds the lathe mesh of a part placed at Position/Rotation in craft space.
	PLANETSIM_API FPartMesh BuildPartMesh(const vessel::PartDefinition& Definition, const astro::Vec3d& Position,
		const astro::Quatd& Rotation, int32 Segments = 32);

	// The part's finish: its own, or one picked from its category and modules.
	PLANETSIM_API FString PartFinish(const vessel::PartDefinition& Definition);
	// The material for a part's finish (MI_Part_<Finish>, falling back to M_Part and
	// then the engine's basic material). Tint it with the "Color" parameter.
	PLANETSIM_API UMaterialInterface* PartMaterial(const vessel::PartDefinition& Definition);
}
