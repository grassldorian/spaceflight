#include "Vessels/PartModels.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "Universe/AstroConversions.h"
#include "Vessels/CustomEngines.h"

UStaticMesh* PlanetSim::FindPartModel(const vessel::PartDefinition& Definition, const TCHAR* Piece)
{
	// Parts without a model are asked for again and again (every tank of every vessel).
	static TSet<FString> Missing;
	const FString Id = FString(UTF8_TO_TCHAR(Definition.id.c_str())) + Piece;
	if (Definition.id.empty() || Definition.procedural || Missing.Contains(Id))
	{
		return nullptr;
	}
	if (FindEngine(UTF8_TO_TCHAR(Definition.id.c_str())))
	{
		return GetEngineModel(UTF8_TO_TCHAR(Definition.id.c_str()), Piece);
	}
	const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Parts/SM_%s.SM_%s"), *Id, *Id);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh)
	{
		Missing.Add(Id);
	}
	return Mesh;
}

UStaticMeshComponent* PlanetSim::AddPartModel(AActor& Owner, USceneComponent& Parent, const vessel::PartDefinition& Definition,
	const FVector& RelativeLocation, const FQuat& RelativeRotation, TArray<UMaterialInstanceDynamic*>& OutMaterials, const TCHAR* Piece)
{
	UStaticMesh* Model = FindPartModel(Definition, Piece);
	if (!Model)
	{
		return nullptr;
	}
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(&Owner);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->SetStaticMesh(Model);
	Component->SetupAttachment(&Parent);
	Component->SetRelativeLocationAndRotation(RelativeLocation, RelativeRotation);
	Component->RegisterComponent();
	const FLinearColor Color(Definition.color[0], Definition.color[1], Definition.color[2]);
	const TArray<FStaticMaterial>& Slots = Model->GetStaticMaterials();
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		UMaterialInterface* Base = Component->GetMaterial(Slot);
		// Lamps, screens and glass neither heat up nor get dirty.
		const FString SlotName = Slots[Slot].MaterialSlotName.ToString();
		if (!Base || SlotName.StartsWith(TEXT("Lamp")) || SlotName.StartsWith(TEXT("Screen")) || SlotName == TEXT("CabinGlass"))
		{
			continue;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, &Owner);
		if (Slots[Slot].MaterialSlotName == TEXT("Paint") || Slots[Slot].MaterialSlotName == TEXT("Ablator"))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
		Component->SetMaterial(Slot, Material);
		OutMaterials.Add(Material);
	}
	return Component;
}

TArray<UStaticMeshComponent*> PlanetSim::FPartPieces::All() const
{
	TArray<UStaticMeshComponent*> Pieces = Nozzles;
	if (Foot)
	{
		Pieces.Add(Foot);
	}
	return Pieces;
}

PlanetSim::FPartPieces PlanetSim::AddPartPieces(AActor& Owner, UStaticMeshComponent& Main, const vessel::PartDefinition& Definition,
	TArray<UMaterialInstanceDynamic*>& OutMaterials)
{
	FPartPieces Pieces;
	if (Definition.leg)
	{
		Pieces.Foot = AddPartModel(Owner, Main, Definition, FVector::ZeroVector, FQuat::Identity, OutMaterials, TEXT("_foot"));
	}
	if (Definition.engine && Definition.engine->gimbalDeg > 0.0)
	{
		for (const astro::Vec3d& Axis : Definition.engine->NozzleAxes())
		{
			TArray<UMaterialInstanceDynamic*> Own;
			UStaticMeshComponent* Nozzle = AddPartModel(Owner, Main, Definition, ToUnreal(Axis), FQuat::Identity, Own, TEXT("_gimbal"));
			if (!Nozzle)
			{
				break;
			}
			if (Pieces.Nozzles.IsEmpty())
			{
				OutMaterials.Append(Own);
			}
			else
			{
				// The same heat and soot for all of them.
				for (int32 Slot = 0; Slot < Nozzle->GetNumMaterials(); ++Slot)
				{
					Nozzle->SetMaterial(Slot, Pieces.Nozzles[0]->GetMaterial(Slot));
				}
			}
			Pieces.Nozzles.Add(Nozzle);
		}
	}
	return Pieces;
}

void PlanetSim::TurnNozzles(const FPartPieces& Pieces, const vessel::EngineModule& Engine, const FQuat& Turn)
{
	const FVector Pivot = ToUnreal(astro::Vec3d(0.0, 0.0, Engine.gimbalZ));
	const std::vector<astro::Vec3d> Axes = Engine.NozzleAxes();
	for (int32 Index = 0; Index < Pieces.Nozzles.Num() && Index < static_cast<int32>(Axes.size()); ++Index)
	{
		if (Pieces.Nozzles[Index])
		{
			Pieces.Nozzles[Index]->SetRelativeLocationAndRotation(ToUnreal(Axes[Index]) + Pivot - Turn.RotateVector(Pivot), Turn);
		}
	}
}
