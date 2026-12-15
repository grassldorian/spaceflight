#include "Hangar/HangarDirector.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Flight/PlanetSimGameMode.h"
#include "Hangar/SHangarPanel.h"
#include "Planets/SiteActor.h"
#include "PlanetSim.h"
#include "Universe/AstroConversions.h"
#include "Vessel/CraftEditing.h"
#include "Vessels/PartMeshBuilder.h"
#include "Vessels/PartModels.h"
#include "Vessels/VesselData.h"

namespace HangarDirectorPrivate
{
	constexpr float SnapPixels = 40.0f;
	constexpr double FloorClearance = 0.1;   // m between the craft's lowest point and the floor
	constexpr double MinOriginHeight = 5.0;  // m
	constexpr int32 MaxUndo = 100;
	const int32 SymmetryChoices[] = {1, 2, 3, 4, 6, 8};

	const vessel::PartCatalog& EmptyCatalog()
	{
		static const vessel::PartCatalog Catalog;
		return Catalog;
	}

	// The craft left open while the player is in the Engine Lab.
	bool bCraftWaits = false;

	FString WaitingCraftPath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EngineLab"), TEXT("hangar.craft.json"));
	}

	double EarthSurfaceGravity()
	{
		const astro::BodyInfo& Earth = astro::GetBody(astro::BodyId::Earth);
		return Earth.mu / (Earth.meanRadius * Earth.meanRadius);
	}
}

AHangarDirector::AHangarDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

const vessel::PartCatalog& AHangarDirector::GetCatalog() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UPartCatalogSubsystem* Parts = GameInstance ? GameInstance->GetSubsystem<UPartCatalogSubsystem>() : nullptr;
	return Parts ? Parts->GetCatalog() : HangarDirectorPrivate::EmptyCatalog();
}

vessel::PartDefinition AHangarDirector::GetPartDefinition(int32 PartIndex) const
{
	if (!Craft.parts.empty() && PartIndex >= 0 && PartIndex < static_cast<int32>(Craft.parts.size()))
	{
		if (const vessel::PartDefinition* Base = GetCatalog().Find(Craft.parts[PartIndex].definition))
		{
			return vessel::EffectiveDefinition(*Base, Craft.parts[PartIndex]);
		}
	}
	return vessel::PartDefinition();
}

void AHangarDirector::InitializeHangar(const FString& CraftName)
{
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	GhostMaterial = MakeMaterial(FLinearColor(0.3f, 0.9f, 0.4f));
	BuildScene();
	Craft = vessel::Craft();
	Craft.name = "Untitled";
	FString Error;
	vessel::Craft Waiting;
	if (HangarDirectorPrivate::bCraftWaits && PlanetSim::LoadCraftFile(HangarDirectorPrivate::WaitingCraftPath(), GetCatalog(), Waiting, Error))
	{
		Craft = MoveTemp(Waiting);
		bUnsaved = true;  // perhaps: it wasn't written to the player's file
	}
	else if (!CraftName.IsEmpty() && !LoadCraft(CraftName, Error))
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("Hangar: %s"), *Error);
	}
	ForgetWaitingCraft();
	UndoStack.Reset();
	OnCraftChanged();
}

UMaterialInstanceDynamic* AHangarDirector::MakeMaterial(const FLinearColor& Color)
{
	if (!BaseMaterial)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Material->SetVectorParameterValue(TEXT("Color"), Color);
	return Material;
}

// The assembly building's high bay (Tools/Blender/launch_site.py), its door open towards the pad.
bool AHangarDirector::BuildBay()
{
	constexpr double Half = 30.0, High = 120.0;
	auto Add = [this](const TCHAR* Model, const FVector& Place, double Yaw) -> UStaticMeshComponent* {
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/PlanetSim/Site/SM_Site_%s.SM_Site_%s"), Model, Model), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			return nullptr;
		}
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetStaticMesh(Mesh);
		Component->SetupAttachment(Root);
		Component->SetRelativeTransform(ASiteActor::PieceTransform(Place, Yaw));
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->bCastShadowAsTwoSided = true;  // the walls only have an inside
		Component->bCastHiddenShadow = true;
		Component->RegisterComponent();
		return Component;
	};
	// Seen from the default camera (at Unreal's -y, site north) the door is behind the craft.
	UStaticMeshComponent* Walls[] = {Add(TEXT("BayWall"), FVector(0.0, Half, 0.0), 0.0), Add(TEXT("BayWall"), FVector(-Half, 0.0, 0.0), 90.0),
		Add(TEXT("BayDoorWall"), FVector(0.0, -Half, 0.0), 180.0), Add(TEXT("BayWall"), FVector(Half, 0.0, 0.0), 270.0)};
	for (UStaticMeshComponent* Wall : Walls)
	{
		if (!Wall)
		{
			return false;
		}
		BayWalls.Add(Wall);
	}
	Add(TEXT("BayFloor"), FVector::ZeroVector, 0.0);
	if (UStaticMeshComponent* Ground = Add(TEXT("BayGround"), FVector::ZeroVector, 0.0))
	{
		Ground->SetCastShadow(false);
	}
	if (UStaticMeshComponent* Roof = Add(TEXT("BayRoof"), FVector::ZeroVector, 0.0))
	{
		BayWalls.Add(Roof);
	}

	// Floodlights on the galleries: two in front that cast shadows, two behind for the edges, one from the roof.
	auto Lamp = [this](const FVector& Place, const FVector& Target, float Candelas, float Cone, const FLinearColor& Color, bool bShadows) {
		USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRelativeLocation(Place * 100.0);
		Light->SetRelativeRotation((Target - Place).Rotation());
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(16000.0f);
		Light->SetInnerConeAngle(0.5f * Cone);
		Light->SetOuterConeAngle(Cone);
		Light->SetSourceRadius(80.0f);
		Light->SetCastShadows(bShadows);
		Light->RegisterComponent();
	};
	const FLinearColor Warm(1.0f, 0.93f, 0.82f), Cool(0.86f, 0.93f, 1.0f);
	Lamp(FVector(-26.0, -26.0, 62.0), FVector(0.0, 0.0, 22.0), 14000.0f, 58.0f, Warm, true);
	Lamp(FVector(26.0, -26.0, 38.0), FVector(0.0, 0.0, 25.0), 7000.0f, 58.0f, Cool, true);
	Lamp(FVector(-26.0, 25.0, 86.0), FVector(0.0, 0.0, 25.0), 9000.0f, 50.0f, Cool, false);
	Lamp(FVector(26.0, 25.0, 62.0), FVector(0.0, 0.0, 20.0), 9000.0f, 50.0f, Warm, false);
	Lamp(FVector(0.0, 0.0, High - 6.0), FVector(0.1, 0.0, 0.0), 26000.0f, 40.0f, Warm, false);

	// Outside the door: the pad, 2.6 km off, where the site's east is the door's way (Unreal's +y).
	FActorSpawnParameters Params;
	Params.Owner = this;
	if (ASiteActor* Site = GetWorld()->SpawnActor<ASiteActor>(Params))
	{
		Site->Setup(astro::BodyId::Earth, FMath::DegreesToRadians(APlanetSimGameMode::LaunchLatitudeDeg), FMath::DegreesToRadians(APlanetSimGameMode::LaunchLongitudeDeg));
		Site->HideModel(TEXT("Vab"));
		Site->SetActorLocationAndRotation(GetActorLocation() + FVector(0.0, 2630.0, 0.0) * 100.0, FRotator(0.0, 90.0, 0.0));
	}
	return true;
}

void AHangarDirector::UpdateBay()
{
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	if (BayWalls.IsEmpty() || !PlayerController || !PlayerController->PlayerCameraManager)
	{
		return;
	}
	const FVector Camera = PlayerController->PlayerCameraManager->GetCameraLocation();
	for (UStaticMeshComponent* Wall : BayWalls)
	{
		// Each wall looks along its site -y, Unreal's +y; the roof looks down.
		const bool bRoof = Wall == BayWalls.Last();
		const FVector Inwards = bRoof ? FVector(0.0, 0.0, -1.0) : Wall->GetComponentTransform().GetUnitAxis(EAxis::Y);
		const FVector On = Wall->GetComponentLocation() + (bRoof ? FVector(0.0, 0.0, 11000.0) : Inwards * 250.0);
		Wall->SetVisibility(FVector::DotProduct(Camera - On, Inwards) > 0.0);
	}
}

void AHangarDirector::BuildScene()
{
	const bool bBay = BuildBay();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto AddBox = [&](const FVector& CentreMeters, const FVector& SizeMeters, const FLinearColor& Color) {
		UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
		Box->SetStaticMesh(Cube);
		Box->SetupAttachment(Root);
		Box->SetRelativeLocation(CentreMeters * 100.0);
		Box->SetRelativeScale3D(SizeMeters);  // the engine cube is 1 m on a side
		Box->SetMaterial(0, MakeMaterial(Color));
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->RegisterComponent();
	};
	if (!bBay)
	{
		// Apron large enough to reach the horizon from any camera distance.
		AddBox(FVector(0.0, 0.0, -0.5), FVector(4000.0, 4000.0, 1.0), FLinearColor(0.10f, 0.10f, 0.11f));
		AddBox(FVector(0.0, 0.0, 0.02), FVector(30.0, 30.0, 0.05), FLinearColor(0.30f, 0.28f, 0.16f));   // assembly pad marking
		// Service towers behind the craft as seen from the default camera (which sits at -y).
		AddBox(FVector(-24.0, 26.0, 45.0), FVector(5.0, 5.0, 90.0), FLinearColor(0.35f, 0.12f, 0.08f));
		AddBox(FVector(24.0, 26.0, 45.0), FVector(5.0, 5.0, 90.0), FLinearColor(0.35f, 0.12f, 0.08f));
		AddBox(FVector(0.0, 26.0, 88.0), FVector(53.0, 4.0, 4.0), FLinearColor(0.35f, 0.12f, 0.08f));
	}

	UDirectionalLightComponent* Sun = NewObject<UDirectionalLightComponent>(this);
	Sun->SetupAttachment(Root);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->bAtmosphereSunLight = true;
	// In the bay: in through the door, across the floor. Without it, from over the left shoulder of the default camera.
	Sun->SetRelativeRotation(bBay ? FRotator(-34.0, -118.0, 0.0) : FRotator(-38.0, 42.0, 0.0));
	if (bBay)
	{
		Sun->SetDynamicShadowDistanceMovableLight(25000.0f);
	}
	Sun->LightSourceAngle = 0.5357f;
	Sun->ContactShadowLength = 0.03f;
	Sun->RegisterComponent();

	USkyAtmosphereComponent* Sky = NewObject<USkyAtmosphereComponent>(this);
	Sky->SetupAttachment(Root);
	Sky->RegisterComponent();

	USkyLightComponent* Ambient = NewObject<USkyLightComponent>(this);
	Ambient->SetupAttachment(Root);
	Ambient->SetMobility(EComponentMobility::Movable);
	Ambient->bRealTimeCapture = true;
	Ambient->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	Ambient->SetLightColor(FLinearColor(1.0f, 0.88f, 0.74f));  // a greyer shade than the blue sky alone gives
	Ambient->SetIntensity(bBay ? 0.4f : 1.0f);
	Ambient->RegisterComponent();
}

void AHangarDirector::BeginPlay()
{
	Super::BeginPlay();
	if (GEngine && GEngine->GameViewport)
	{
		Panel = SNew(SHangarPanel).Director(this);
		GEngine->GameViewport->AddViewportWidgetContent(Panel.ToSharedRef(), 10);
	}
}

void AHangarDirector::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Panel.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
	}
	Panel.Reset();
	Super::EndPlay(EndPlayReason);
}

// --- Coordinates -----------------------------------------------------------------

FVector AHangarDirector::CraftToWorld(const astro::Vec3d& CraftPosition) const
{
	return GetActorLocation() + FVector(0.0, 0.0, OriginHeight * PlanetSim::UnrealUnitsPerMeter) + PlanetSim::ToUnreal(CraftPosition);
}

astro::Vec3d AHangarDirector::WorldToCraft(const FVector& World) const
{
	return PlanetSim::ToAstro(World - GetActorLocation() - FVector(0.0, 0.0, OriginHeight * PlanetSim::UnrealUnitsPerMeter));
}

FVector AHangarDirector::GetCameraPivot() const
{
	return CraftToWorld(astro::Vec3d(0.0, 0.0, MidZ));
}

// --- Change handling -------------------------------------------------------------

void AHangarDirector::PushUndo()
{
	bUnsaved = true;
	UndoStack.Add(Craft);
	if (UndoStack.Num() > HangarDirectorPrivate::MaxUndo)
	{
		UndoStack.RemoveAt(0);
	}
	RedoStack.Reset();
}

void AHangarDirector::OnCraftChanged()
{
	using namespace HangarDirectorPrivate;
	const vessel::PartCatalog& Catalog = GetCatalog();
	if (!bManualStaging)
	{
		vessel::AutoStage(Craft, Catalog);
	}
	StagesVacuum.Reset();
	StagesSeaLevel.Reset();
	Warnings.Reset();
	TotalMass = CraftHeight = MidZ = FirstStageThrust = 0.0;
	OriginHeight = MinOriginHeight;

	std::string Error;
	if (!Craft.parts.empty() && vessel::ResolveAttachments(Craft, Catalog, &Error))
	{
		vessel::FillTanks(Craft, Catalog);
		const vessel::VesselModel Model(Catalog, Craft);
		const vessel::MassProperties Props = Model.ComputeMassProperties();
		TotalMass = Props.mass;
		CentreOfMass = Props.centerOfMass;
		CraftHeight = Model.MaxZ() - Model.MinZ();
		MidZ = 0.5 * (Model.MaxZ() + Model.MinZ());
		OriginHeight = FMath::Max(MinOriginHeight, FloorClearance - Model.MinZ());
		for (const vessel::StageInfo& Stage : Model.AnalyzeStages(0.0))
		{
			StagesVacuum.Add(Stage);
		}
		for (const vessel::StageInfo& Stage : Model.AnalyzeStages(astro::kStandardAtmosphere))
		{
			StagesSeaLevel.Add(Stage);
		}

		// Combined thrust point and direction of the first engines to fire.
		int32 FirstStage = INT32_MAX;
		for (int32 Index = 0; Index < Model.PartCount(); ++Index)
		{
			if (Model.Definition(Index).engine && Craft.parts[Index].stage >= 0)
			{
				FirstStage = FMath::Min(FirstStage, Craft.parts[Index].stage);
			}
		}
		astro::Vec3d Moment, Direction;
		for (int32 Index = 0; Index < Model.PartCount(); ++Index)
		{
			const vessel::PartDefinition& Def = Model.Definition(Index);
			const vessel::CraftPart& Part = Craft.parts[Index];
			if (Def.engine && Part.stage == FirstStage)
			{
				const double Thrust = Def.engine->thrustVacuum;
				Moment += (Part.position + Part.rotation.Rotate(Def.engine->thrustPoint)) * Thrust;
				Direction += Part.rotation.Rotate(Def.engine->thrustDirection) * Thrust;
				FirstStageThrust += Thrust;
			}
		}
		if (FirstStageThrust > 0.0)
		{
			ThrustPoint = Moment / FirstStageThrust;
			ThrustDirection = Direction.Normalized();
		}
	}
	else if (!Craft.parts.empty())
	{
		Warnings.Add(UTF8_TO_TCHAR(Error.c_str()));
	}
	for (const std::string& Warning : vessel::DesignWarnings(Craft, Catalog, EarthSurfaceGravity(), astro::kStandardAtmosphere))
	{
		Warnings.Add(UTF8_TO_TCHAR(Warning.c_str()));
	}
	if (SelectedPart >= static_cast<int32>(Craft.parts.size()))
	{
		SelectedPart = INDEX_NONE;
	}
	++Revision;
	RebuildPartMeshes();
}

void AHangarDirector::RebuildPartMeshes()
{
	for (UProceduralMeshComponent* Mesh : PartMeshes)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	for (UMeshComponent* Mesh : Dressing)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	PartMeshes.Reset();
	Dressing.Reset();
	Shrouds.Reset();
	PartMaterials.Reset();
	MaterialParts.Reset();
	MaterialColors.Reset();
	ComponentToPart.Reset();
	vessel::RebuildShrouds(Craft, GetCatalog());
	auto AddMaterial = [this](UMaterialInstanceDynamic* Material, int32 Index) {
		PartMaterials.Add(Material);
		MaterialParts.Add(Index);
		MaterialColors.Add(Material->K2_GetVectorParameterValue(TEXT("Color")));
	};
	auto Paint = [this, &AddMaterial](UMeshComponent* Mesh, const vessel::PartDefinition& Look, int32 Index) {
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(PlanetSim::PartMaterial(Look), this);
		Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(Look.color[0], Look.color[1], Look.color[2]));
		Mesh->SetMaterial(0, Material);
		AddMaterial(Material, Index);
	};

	for (int32 Index = 0; Index < static_cast<int32>(Craft.parts.size()); ++Index)
	{
		const vessel::CraftPart& Part = Craft.parts[Index];
		const vessel::PartDefinition Def = GetPartDefinition(Index);
		const FVector Location = CraftToWorld(Part.position);
		const FQuat Rotation = PlanetSim::RotationToUnreal(Part.rotation.ToMatrix());
		TArray<UMaterialInstanceDynamic*> ModelMaterials;
		UStaticMeshComponent* PartModel = PlanetSim::AddPartModel(*this, *Root, Def, FVector::ZeroVector, FQuat::Identity, ModelMaterials);
		const PlanetSim::FPartMesh Built = PlanetSim::BuildPartMesh(Def, astro::Vec3d(), astro::Quatd(), PartModel ? 12 : 0);

		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
		Mesh->SetupAttachment(Root);
		Mesh->bUseComplexAsSimpleCollision = false;
		Mesh->bUseAsyncCooking = false;
		Mesh->RegisterComponent();
		Mesh->CreateMeshSection(0, Built.Vertices, Built.Triangles, Built.Normals, Built.UVs, Built.Colors, Built.Tangents, false);
		Mesh->SetCollisionConvexMeshes({Built.HullPoints});
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionResponseToAllChannels(ECR_Block);
		Mesh->SetWorldLocationAndRotation(Location, Rotation);
		if (PartModel)
		{
			for (UStaticMeshComponent* Piece : PlanetSim::AddPartPieces(*this, *PartModel, Def, ModelMaterials).All())
			{
				Dressing.Add(Piece);
			}
			Mesh->SetMeshSectionVisible(0, false);  // only there to be clicked on
			PartModel->SetWorldLocationAndRotation(Location, Rotation);
			Dressing.Add(PartModel);
			for (UMaterialInstanceDynamic* Material : ModelMaterials)
			{
				AddMaterial(Material, Index);
			}
		}
		else
		{
			Paint(Mesh, Def, Index);
		}
		PartMeshes.Add(Mesh);
		ComponentToPart.Add(Mesh, Index);

		if (Part.shroudLength > 0.0)
		{
			const PlanetSim::FPartMesh Shape = PlanetSim::BuildShroudMesh(Def, Part, astro::Vec3d(), astro::Quatd());
			UProceduralMeshComponent* Shroud = NewObject<UProceduralMeshComponent>(this);
			Shroud->SetupAttachment(Root);
			Shroud->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Shroud->RegisterComponent();
			Shroud->CreateMeshSection(0, Shape.Vertices, Shape.Triangles, Shape.Normals, Shape.UVs, Shape.Colors, Shape.Tangents, false);
			Shroud->SetWorldLocationAndRotation(Location, Rotation);
			Paint(Shroud, PlanetSim::ShroudLook(), INDEX_NONE);
			Dressing.Add(Shroud);
			int32 Engine = INDEX_NONE;
			for (int32 Other = 0; Other < static_cast<int32>(Craft.parts.size()); ++Other)
			{
				const vessel::CraftPart& There = Craft.parts[Other];
				const bool bStandsOnIt = There.parent == Index && !There.surfaceAttached && There.parentNode == Part.shroudNode;
				const bool bCarriesIt = Part.parent == Other && !Part.surfaceAttached && Part.node == Part.shroudNode;
				Engine = bStandsOnIt || bCarriesIt ? Other : Engine;
			}
			Shrouds.Add({Shroud, Index, Engine});
		}
	}
}

void AHangarDirector::ClearGhosts()
{
	for (UMeshComponent* Mesh : GhostMeshes)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	GhostMeshes.Reset();
	for (UMeshComponent* Piece : GhostPieces)
	{
		if (Piece)
		{
			Piece->DestroyComponent();
		}
	}
	GhostPieces.Reset();
}

void AHangarDirector::ClearHover()
{
	Placement = EPlacement::None;
	TrialFirstNewPart = INDEX_NONE;
	ClearGhosts();
	GhostSignature.Reset();
}

// --- Placement -----------------------------------------------------------------

void AHangarDirector::HoldNewPart(const FString& DefinitionId)
{
	const vessel::PartDefinition* Def = GetCatalog().Find(TCHAR_TO_UTF8(*DefinitionId));
	if (!Def)
	{
		return;
	}
	vessel::Craft Part;
	vessel::CraftPart Single;
	Single.definition = Def->id;
	Part.parts.push_back(Single);
	ClearHover();
	Held = MoveTemp(Part);
	HeldRoll = 0.0;
	SelectedPart = INDEX_NONE;
	StatusMessage.Reset();
	++Revision;
}

void AHangarDirector::CancelHeld()
{
	Held.Reset();
	ClearHover();
	++Revision;
}

int32 AHangarDirector::PartUnderCursor() const
{
	return HoverPart;
}

void AHangarDirector::UpdateHover(const FVector& RayOrigin, const FVector& RayDirection, const FVector2D& MouseScreen,
	APlayerController* Controller)
{
	using namespace HangarDirectorPrivate;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HangarPick), false);
	bHoverHit = GetWorld()->LineTraceSingleByChannel(HoverHit, RayOrigin, RayOrigin + RayDirection * 1.0e6, ECC_Visibility, Params);
	const int32* Found = bHoverHit ? ComponentToPart.Find(HoverHit.GetComponent()) : nullptr;
	HoverPart = Found ? *Found : INDEX_NONE;

	if (!Held)
	{
		Placement = EPlacement::None;
		return;
	}
	const vessel::PartCatalog& Catalog = GetCatalog();
	GhostFloatLocation = RayOrigin + RayDirection * (GetCameraPivot() - RayOrigin).Size();
	Placement = EPlacement::None;
	std::string Error;

	if (Craft.parts.empty())
	{
		Trial = Craft;
		TrialFirstNewPart = vessel::AttachStack(Trial, Catalog, INDEX_NONE, "", *Held, "", &Error);
		Placement = TrialFirstNewPart >= 0 ? EPlacement::Root : EPlacement::None;
		UpdateGhost();
		return;
	}

	const vessel::PartDefinition* HeldBase = Catalog.Find(Held->parts[0].definition);
	if (!HeldBase)
	{
		return;
	}
	const vessel::PartDefinition HeldDef = vessel::EffectiveDefinition(*HeldBase, Held->parts[0]);

	// 1. Snap to the free node nearest the cursor on screen.
	const vessel::FreeNode* Best = nullptr;
	float BestDistance = SnapPixels;
	const std::vector<vessel::FreeNode> FreeNodes = vessel::FindFreeNodes(Craft, Catalog);
	for (const vessel::FreeNode& Node : FreeNodes)
	{
		FVector2D Screen;
		if (Controller && Controller->ProjectWorldLocationToScreen(CraftToWorld(Node.position), Screen))
		{
			const float Distance = FVector2D::Distance(Screen, MouseScreen);
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				Best = &Node;
			}
		}
	}
	if (Best)
	{
		// Use the held part's node that faces the free node most directly.
		const vessel::AttachNode* HeldNode = nullptr;
		double BestFacing = -2.0;
		for (const vessel::AttachNode& Node : HeldDef.nodes)
		{
			const double Facing = -astro::Dot(Node.direction, Best->direction);
			if (Node.id != "srf" && Facing > BestFacing)
			{
				BestFacing = Facing;
				HeldNode = &Node;
			}
		}
		if (HeldNode)
		{
			Trial = Craft;
			TrialFirstNewPart = vessel::AttachStack(Trial, Catalog, Best->part, Best->node, *Held, HeldNode->id, &Error);
			if (TrialFirstNewPart >= 0)
			{
				Placement = EPlacement::Node;
				UpdateGhost();
				return;
			}
		}
	}

	// 2. Surface attach where the cursor touches a part.
	if (HoverPart != INDEX_NONE && HeldDef.FindNode("srf"))
	{
		Trial = Craft;
		const std::vector<int> Roots = vessel::AttachSurface(Trial, Catalog, HoverPart, WorldToCraft(HoverHit.ImpactPoint),
			PlanetSim::DirectionToAstro(HoverHit.ImpactNormal), *Held, Symmetry, HeldRoll, &Error);
		if (!Roots.empty())
		{
			Placement = EPlacement::Surface;
			TrialFirstNewPart = Roots[0];
			UpdateGhost();
			return;
		}
	}
	UpdateGhost();
}

void AHangarDirector::UpdateGhost()
{
	struct FGhostPart
	{
		vessel::PartDefinition Def;
		FVector Location;
		FQuat Rotation;
	};
	TArray<FGhostPart> Parts;
	const vessel::PartCatalog& Catalog = GetCatalog();
	FString Signature;

	if (Placement != EPlacement::None && TrialFirstNewPart >= 0)
	{
		for (int32 Index = TrialFirstNewPart; Index < static_cast<int32>(Trial.parts.size()); ++Index)
		{
			const vessel::CraftPart& Part = Trial.parts[Index];
			if (const vessel::PartDefinition* Base = Catalog.Find(Part.definition))
			{
				Parts.Add({vessel::EffectiveDefinition(*Base, Part), CraftToWorld(Part.position), PlanetSim::RotationToUnreal(Part.rotation.ToMatrix())});
				Signature += FString::Printf(TEXT("%hs:%g:%g:%g;"), Part.definition.c_str(), Part.diameter, Part.length, Part.topDiameter);
			}
		}
	}
	else if (Held)
	{
		const astro::Vec3d RootPosition = Held->parts[0].position;
		for (const vessel::CraftPart& Part : Held->parts)
		{
			if (const vessel::PartDefinition* Base = Catalog.Find(Part.definition))
			{
				Parts.Add({vessel::EffectiveDefinition(*Base, Part), GhostFloatLocation + PlanetSim::ToUnreal(Part.position - RootPosition),
					PlanetSim::RotationToUnreal(Part.rotation.ToMatrix())});
				Signature += FString::Printf(TEXT("%hs:%g:%g:%g;"), Part.definition.c_str(), Part.diameter, Part.length, Part.topDiameter);
			}
		}
	}

	if (Signature != GhostSignature)
	{
		ClearGhosts();
		for (const FGhostPart& Part : Parts)
		{
			TArray<UMaterialInstanceDynamic*> Unused;
			if (UStaticMeshComponent* PartModel = PlanetSim::AddPartModel(*this, *Root, Part.Def, FVector::ZeroVector, FQuat::Identity, Unused))
			{
				TArray<UStaticMeshComponent*> Pieces = PlanetSim::AddPartPieces(*this, *PartModel, Part.Def, Unused).All();
				for (UStaticMeshComponent* Piece : Pieces)
				{
					GhostPieces.Add(Piece);
				}
				Pieces.Add(PartModel);
				for (UStaticMeshComponent* Piece : Pieces)
				{
					for (int32 Slot = 0; Slot < Piece->GetNumMaterials(); ++Slot)
					{
						Piece->SetMaterial(Slot, GhostMaterial);
					}
				}
				GhostMeshes.Add(PartModel);
				continue;
			}
			const PlanetSim::FPartMesh Built = PlanetSim::BuildPartMesh(Part.Def, astro::Vec3d(), astro::Quatd());
			UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
			Mesh->SetupAttachment(Root);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->RegisterComponent();
			Mesh->CreateMeshSection(0, Built.Vertices, Built.Triangles, Built.Normals, Built.UVs, Built.Colors, Built.Tangents, false);
			Mesh->SetMaterial(0, GhostMaterial);
			GhostMeshes.Add(Mesh);
		}
		GhostSignature = Signature;
	}
	for (int32 Index = 0; Index < Parts.Num() && Index < GhostMeshes.Num(); ++Index)
	{
		GhostMeshes[Index]->SetWorldLocationAndRotation(Parts[Index].Location, Parts[Index].Rotation);
	}
	if (GhostMaterial)
	{
		GhostMaterial->SetVectorParameterValue(TEXT("Color"),
			Placement != EPlacement::None ? FLinearColor(0.3f, 0.9f, 0.4f) : FLinearColor(0.9f, 0.3f, 0.25f));
	}
}

void AHangarDirector::Click()
{
	if (Held)
	{
		if (Placement == EPlacement::None)
		{
			StatusMessage = TEXT("Move the part onto a free node (green dots) or onto a part's surface.");
			return;
		}
		PushUndo();
		Craft = Trial;
		Held.Reset();
		ClearHover();
		StatusMessage.Reset();
		OnCraftChanged();
		return;
	}
	if (HoverPart != INDEX_NONE)
	{
		PushUndo();
		Held = vessel::Detach(Craft, HoverPart);
		HeldRoll = 0.0;
		SelectedPart = INDEX_NONE;
		HoverPart = INDEX_NONE;
		OnCraftChanged();
	}
}

void AHangarDirector::SelectUnderCursor()
{
	SelectPart(HoverPart);
}

void AHangarDirector::CycleSymmetry(int32 Direction)
{
	using namespace HangarDirectorPrivate;
	const int32 Count = UE_ARRAY_COUNT(SymmetryChoices);
	int32 Index = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		if (SymmetryChoices[I] == Symmetry)
		{
			Index = I;
		}
	}
	Symmetry = SymmetryChoices[(Index + Direction + Count) % Count];
	++Revision;
}

void AHangarDirector::RotateHeld(double Degrees)
{
	HeldRoll += FMath::DegreesToRadians(Degrees);
}

bool AHangarDirector::AttachHeldToNode(int32 PartIndex, const FString& PartNode, const FString& HeldNode)
{
	if (!Held)
	{
		return false;
	}
	std::string Error;
	vessel::Craft Result = Craft;
	const int Index = vessel::AttachStack(Result, GetCatalog(), PartIndex, TCHAR_TO_UTF8(*PartNode), *Held, TCHAR_TO_UTF8(*HeldNode), &Error);
	if (Index < 0)
	{
		StatusMessage = UTF8_TO_TCHAR(Error.c_str());
		return false;
	}
	PushUndo();
	Craft = MoveTemp(Result);
	Held.Reset();
	ClearHover();
	OnCraftChanged();
	return true;
}

bool AHangarDirector::AttachHeldToSurface(int32 PartIndex, const FVector& WorldPoint, const FVector& WorldNormal)
{
	if (!Held)
	{
		return false;
	}
	std::string Error;
	vessel::Craft Result = Craft;
	const std::vector<int> Roots = vessel::AttachSurface(Result, GetCatalog(), PartIndex, WorldToCraft(WorldPoint),
		PlanetSim::DirectionToAstro(WorldNormal), *Held, Symmetry, HeldRoll, &Error);
	if (Roots.empty())
	{
		StatusMessage = UTF8_TO_TCHAR(Error.c_str());
		return false;
	}
	PushUndo();
	Craft = MoveTemp(Result);
	Held.Reset();
	ClearHover();
	OnCraftChanged();
	return true;
}

void AHangarDirector::DeleteSelected()
{
	if (Held)
	{
		CancelHeld();
		return;
	}
	if (SelectedPart != INDEX_NONE)
	{
		PushUndo();
		vessel::Detach(Craft, SelectedPart);
		SelectedPart = INDEX_NONE;
		OnCraftChanged();
	}
}

void AHangarDirector::Undo()
{
	if (UndoStack.Num() > 0)
	{
		bUnsaved = true;
		RedoStack.Add(Craft);
		Craft = UndoStack.Pop();
		SelectedPart = INDEX_NONE;
		OnCraftChanged();
	}
}

void AHangarDirector::Redo()
{
	if (RedoStack.Num() > 0)
	{
		bUnsaved = true;
		UndoStack.Add(Craft);
		Craft = RedoStack.Pop();
		SelectedPart = INDEX_NONE;
		OnCraftChanged();
	}
}

// --- Selection and properties ---------------------------------------------------

void AHangarDirector::SelectPart(int32 PartIndex)
{
	SelectedPart = (PartIndex >= 0 && PartIndex < static_cast<int32>(Craft.parts.size())) ? PartIndex : INDEX_NONE;
	SizeEditBase.Reset();
	++Revision;
}

void AHangarDirector::SetSelectedSize(double Diameter, double Length, double TopDiameter, bool bCommit)
{
	if (SelectedPart == INDEX_NONE)
	{
		return;
	}
	const vessel::PartDefinition* Base = GetCatalog().Find(Craft.parts[SelectedPart].definition);
	if (!Base || !Base->procedural)
	{
		return;
	}
	if (!SizeEditBase)
	{
		SizeEditBase = Craft;
	}
	const int Group = Craft.parts[SelectedPart].symmetryGroup;
	for (int32 Index = 0; Index < static_cast<int32>(Craft.parts.size()); ++Index)
	{
		vessel::CraftPart& Part = Craft.parts[Index];
		if (Index == SelectedPart || (Group >= 0 && Part.symmetryGroup == Group))
		{
			Part.diameter = Diameter;
			Part.length = Length;
			Part.topDiameter = TopDiameter;
		}
	}
	if (bCommit)
	{
		UndoStack.Add(*SizeEditBase);
		RedoStack.Reset();
		SizeEditBase.Reset();
	}
	OnCraftChanged();
}

void AHangarDirector::MovePartStage(int32 PartIndex, int32 Delta)
{
	if (PartIndex < 0 || PartIndex >= static_cast<int32>(Craft.parts.size()))
	{
		return;
	}
	PushUndo();
	const int Group = Craft.parts[PartIndex].symmetryGroup;
	const int NewStage = FMath::Max(0, Craft.parts[PartIndex].stage + Delta);
	for (int32 Index = 0; Index < static_cast<int32>(Craft.parts.size()); ++Index)
	{
		if (Index == PartIndex || (Group >= 0 && Craft.parts[Index].symmetryGroup == Group))
		{
			Craft.parts[Index].stage = NewStage;
		}
	}
	bManualStaging = true;
	OnCraftChanged();
}

void AHangarDirector::AutoStage()
{
	PushUndo();
	bManualStaging = false;
	OnCraftChanged();
}

// --- Files ---------------------------------------------------------------------

void AHangarDirector::NewCraft()
{
	PushUndo();
	Craft = vessel::Craft();
	Craft.name = "Untitled";
	Held.Reset();
	ClearHover();
	SelectedPart = INDEX_NONE;
	bManualStaging = false;
	OnCraftChanged();
}

void AHangarDirector::SetCraftName(const FString& Name)
{
	bUnsaved |= GetCraftName() != Name;
	Craft.name = TCHAR_TO_UTF8(*Name);
	++Revision;
}

FString AHangarDirector::GetCraftName() const
{
	return UTF8_TO_TCHAR(Craft.name.c_str());
}

FString AHangarDirector::GetCraftFileName() const
{
	FString Name;
	for (const TCHAR Char : GetCraftName())
	{
		Name.AppendChar(FChar::IsAlnum(Char) || Char == TEXT('-') || Char == TEXT('_') ? Char : TEXT('_'));
	}
	return Name.IsEmpty() ? FString(TEXT("Untitled")) : Name;
}

bool AHangarDirector::SaveCraft(FString& OutError)
{
	if (Craft.parts.empty())
	{
		OutError = TEXT("Nothing to save: the craft is empty.");
		StatusMessage = OutError;
		return false;
	}
	const FString Path = PlanetSim::GetCraftPath(GetCraftFileName());
	if (!PlanetSim::SaveCraftFile(Path, Craft, OutError))
	{
		StatusMessage = OutError;
		return false;
	}
	bUnsaved = false;
	StatusMessage = FString::Printf(TEXT("Saved %s"), *FPaths::GetCleanFilename(Path));
	return true;
}

bool AHangarDirector::LoadCraft(const FString& Name, FString& OutError)
{
	vessel::Craft Loaded;
	if (!PlanetSim::LoadCraftFile(PlanetSim::GetCraftPath(Name), GetCatalog(), Loaded, OutError))
	{
		StatusMessage = OutError;
		return false;
	}
	PushUndo();
	Craft = MoveTemp(Loaded);
	Held.Reset();
	ClearHover();
	SelectedPart = INDEX_NONE;
	bManualStaging = true;  // keep the stages the file was saved with
	bUnsaved = false;
	StatusMessage = FString::Printf(TEXT("Loaded %s"), *Name);
	OnCraftChanged();
	return true;
}

void AHangarDirector::Launch()
{
	FString Error;
	if (!SaveCraft(Error))
	{
		return;
	}
	APlanetSimGameMode::TravelToFlight(this, GetCraftFileName());
}

void AHangarDirector::VisitEngineLab()
{
	// The craft as it is, without touching the player's file.
	FString Error;
	HangarDirectorPrivate::bCraftWaits = !Craft.parts.empty() && PlanetSim::SaveCraftFile(HangarDirectorPrivate::WaitingCraftPath(), Craft, Error);
	APlanetSimGameMode::TravelToEngineLab(this);
}

void AHangarDirector::ForgetWaitingCraft()
{
	HangarDirectorPrivate::bCraftWaits = false;
}

FString AHangarDirector::DescribeHover() const
{
	switch (Placement)
	{
	case EPlacement::Root:
		return TEXT("Click to place the first part");
	case EPlacement::Node:
		return TEXT("Click to attach to the node");
	case EPlacement::Surface:
		return FString::Printf(TEXT("Click to attach to the surface (%dx symmetry)"), Symmetry);
	default:
		break;
	}
	if (Held)
	{
		return TEXT("Holding a part: move it to a green node or a part's surface. Esc/right-click drops it.");
	}
	return HoverPart != INDEX_NONE ? TEXT("Click to pick up this part (and everything below it). Right-click to select.") : FString();
}

// --- Per frame -------------------------------------------------------------------

void AHangarDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateBay();
	for (int32 Index = 0; Index < PartMaterials.Num(); ++Index)
	{
		const int32 Part = MaterialParts[Index];
		if (!PartMaterials[Index] || Part == INDEX_NONE)
		{
			continue;
		}
		FLinearColor Color = MaterialColors[Index];
		if (Part == SelectedPart)
		{
			Color = FMath::Lerp(Color, FLinearColor(1.0f, 0.85f, 0.2f), 0.6f);
		}
		else if (Part == HoverPart && !Held)
		{
			Color = FMath::Lerp(Color, FLinearColor::White, 0.35f);
		}
		PartMaterials[Index]->SetVectorParameterValue(TEXT("Color"), Color);
	}
	// Interstages open up while something is being built, or when pointing at what is in them.
	for (const FShroud& Shroud : Shrouds)
	{
		const bool bOpen = Held || (HoverPart != INDEX_NONE && (HoverPart == Shroud.Carrier || HoverPart == Shroud.Engine)) ||
			(SelectedPart != INDEX_NONE && SelectedPart == Shroud.Engine);
		Shroud.Mesh->SetVisibility(!bOpen);
	}

	if (Craft.parts.empty())
	{
		return;
	}
	// Centre of mass (yellow), thrust (magenta) and free nodes while holding a part (green).
	DrawDebugSphere(GetWorld(), CraftToWorld(CentreOfMass), 60.0f, 12, FColor(255, 220, 40), false, -1.0f, SDPG_Foreground, 2.0f);
	if (FirstStageThrust > 0.0)
	{
		const FVector Start = CraftToWorld(ThrustPoint);
		DrawDebugDirectionalArrow(GetWorld(), Start, Start - PlanetSim::DirectionToUnreal(ThrustDirection) * 600.0, 200.0f,
			FColor(230, 60, 220), false, -1.0f, SDPG_Foreground, 4.0f);
	}
	if (Held)
	{
		for (const vessel::FreeNode& Node : vessel::FindFreeNodes(Craft, GetCatalog()))
		{
			DrawDebugPoint(GetWorld(), CraftToWorld(Node.position), 14.0f, FColor(60, 230, 90), false, -1.0f, SDPG_Foreground);
		}
	}
}
