#pragma once

#include "CoreMinimal.h"

#include "Vessel/PartDefinition.h"

class AActor;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

// The fixed parts' models (made by Tools/Blender/build_parts.py, imported by
// Tools/Content/make_assets.py). They are only looked at: collision, mass and drag
// stay with the part's profile.
namespace PlanetSim
{
	// Null for parts without one (procedural parts, tanks). Piece: a moving part of it, modelled
	// where it is when out (a leg's "_foot") or straight (one "_gimbal" nozzle, on the part's axis).
	// Engines from the Engine Lab get models made on the spot.
	PLANETSIM_API UStaticMesh* FindPartModel(const vessel::PartDefinition& Definition, const TCHAR* Piece = TEXT(""));

	// Shows a part's model under Parent, which must already be registered (or be about to be,
	// with its actor). The part's colour goes to its painted slots; all its materials are
	// returned. Null, and nothing added, if the part has no model.
	PLANETSIM_API UStaticMeshComponent* AddPartModel(AActor& Owner, USceneComponent& Parent, const vessel::PartDefinition& Definition,
		const FVector& RelativeLocation, const FQuat& RelativeRotation, TArray<UMaterialInstanceDynamic*>& OutMaterials, const TCHAR* Piece = TEXT(""));

	// What moves on a part.
	struct FPartPieces
	{
		UStaticMeshComponent* Foot = nullptr;
		TArray<UStaticMeshComponent*> Nozzles;
		TArray<UStaticMeshComponent*> All() const;
	};
	// Adds them to its main model, in part space.
	PLANETSIM_API FPartPieces AddPartPieces(AActor& Owner, UStaticMeshComponent& Main, const vessel::PartDefinition& Definition,
		TArray<UMaterialInstanceDynamic*>& OutMaterials);
	// Turns the nozzles about their pivots (part space).
	PLANETSIM_API void TurnNozzles(const FPartPieces& Pieces, const vessel::EngineModule& Engine, const FQuat& Turn);
}
