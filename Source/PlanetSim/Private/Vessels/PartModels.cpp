#include "Vessels/PartModels.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

UStaticMesh* PlanetSim::FindPartModel(const vessel::PartDefinition& Definition, const TCHAR* Piece)
{
	// Parts without a model are asked for again and again (every tank of every vessel).
	static TSet<FString> Missing;
	const FString Id = FString(UTF8_TO_TCHAR(Definition.id.c_str())) + Piece;
	if (Definition.id.empty() || Definition.procedural || Missing.Contains(Id))
	{
		return nullptr;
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
		if (!Base)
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
