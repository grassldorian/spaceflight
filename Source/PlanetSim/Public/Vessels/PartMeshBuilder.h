#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"
#include "ProceduralMeshComponent.h"
#include "Vessel/Craft.h"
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
		// What M_Part reads: R how open a place is (0 a crease), G bare metal, B where soot and heat collect.
		TArray<FColor> Colors;
		TArray<int32> Triangles;
		// Points of the convex hull used for collision.
		TArray<FVector> HullPoints;
	};

	// Builds the surface of a part placed at Position/Rotation in craft space: its profile turned
	// round its axis, and on tanks, adapters and noses the structure they have (flanges, domes,
	// stringers, a cable tunnel, a feed line). Segments: of plain profiles, 0 for enough to look round.
	PLANETSIM_API FPartMesh BuildPartMesh(const vessel::PartDefinition& Definition, const astro::Vec3d& Position,
		const astro::Quatd& Rotation, int32 Segments = 0);
	// The interstage a part carries (CraftPart::shroudLength above 0), in the same space.
	PLANETSIM_API FPartMesh BuildShroudMesh(const vessel::PartDefinition& Definition, const vessel::CraftPart& Part, const astro::Vec3d& Position,
		const astro::Quatd& Rotation);

	// What an interstage is painted like (its colour and finish are all that counts).
	PLANETSIM_API const vessel::PartDefinition& ShroudLook();

	// The part's finish: its own, or one picked from its category and modules.
	PLANETSIM_API FString PartFinish(const vessel::PartDefinition& Definition);
	// The material for a part's finish (MI_Part_<Finish>, falling back to M_Part and
	// then the engine's basic material). Tint it with the "Color" parameter.
	PLANETSIM_API UMaterialInterface* PartMaterial(const vessel::PartDefinition& Definition);
}
