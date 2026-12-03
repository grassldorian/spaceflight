#include "EngineLab/EngineLabDirector.h"

#include "Async/Async.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "EngineLab/SEngineLabPanel.h"
#include "Flight/PlanetSimGameMode.h"
#include "Hangar/HangarDirector.h"
#include "PlanetSim.h"
#include "Planets/SiteActor.h"
#include "Vessels/VesselData.h"

namespace EngineLabPrivate
{
	// The hall (Tools/Blender/launch_site.py).
	constexpr double HalfX = 18.0, HalfY = 13.0, High = 15.0;
	constexpr double PlinthHigh = 0.3, TrolleyZ = 13.1, HookHigh = 1.17;
	constexpr double QuickDetail = 0.45, QuickDelay = 0.12, FullDelay = 0.9;  // s after the last change
	constexpr double GimbalCheck = 6.0;                                       // s
}

AEngineLabDirector::AEngineLabDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	EngineRoot = CreateDefaultSubobject<USceneComponent>(TEXT("EngineRoot"));
	EngineRoot->SetupAttachment(Root);
	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(EngineRoot);
	FixedModel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FixedModel"));
	FixedModel->SetupAttachment(EngineRoot);
	MovingModel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MovingModel"));
	MovingModel->SetupAttachment(Pivot);
	for (UStaticMeshComponent* Model : {FixedModel.Get(), MovingModel.Get()})
	{
		Model->SetMobility(EComponentMobility::Movable);
		Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AEngineLabDirector::InitializeLab(const FString& EngineId)
{
	BuildHall();
	rocket::EngineDesign Design = rocket::Presets()[0];
	if (EngineId.IsEmpty() || !OpenById(EngineId))
	{
		PlanetSim::LoadWorkingDesign(Design);
		OpenDesign(Design);
	}
}

void AEngineLabDirector::BuildHall()
{
	using namespace EngineLabPrivate;
	auto Add = [this](const TCHAR* Model, const FVector& Place, double Yaw) -> UStaticMeshComponent* {
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/PlanetSim/Site/SM_Site_%s.SM_Site_%s"), Model, Model), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("Engine Lab: no model %s (run ue.ps1 content)"), Model);
			return nullptr;
		}
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetStaticMesh(Mesh);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Root);
		Component->SetRelativeTransform(ASiteActor::PieceTransform(Place, Yaw));
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->bCastShadowAsTwoSided = true;
		Component->bCastHiddenShadow = true;
		Component->RegisterComponent();
		// What gives light of its own.
		const TPair<const TCHAR*, FLinearColor> Glows[] = {{TEXT("MI_Site_Lamp"), FLinearColor(1.0f, 0.96f, 0.9f) * 26.0f}, {TEXT("MI_Site_Daylight"), FLinearColor(0.75f, 0.88f, 1.0f) * 9.0f},
			{TEXT("MI_Site_Screen"), FLinearColor(0.12f, 0.62f, 0.8f) * 2.2f}, {TEXT("MI_Site_Beacon"), FLinearColor(1.0f, 0.1f, 0.04f) * 2.0f}};
		for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
		{
			const UMaterialInterface* Material = Component->GetMaterial(Slot);
			for (const TPair<const TCHAR*, FLinearColor>& Glow : Glows)
			{
				if (Material && Material->GetName() == Glow.Key)
				{
					if (UMaterialInstanceDynamic* Lit = Component->CreateDynamicMaterialInstance(Slot))
					{
						Lit->SetVectorParameterValue(TEXT("Emissive"), Glow.Value);
					}
				}
			}
		}
		return Component;
	};
	for (UStaticMeshComponent* Wall : {Add(TEXT("LabBackWall"), FVector(0.0, HalfY, 0.0), 0.0), Add(TEXT("LabSideWall"), FVector(-HalfX, 0.0, 0.0), 90.0),
			 Add(TEXT("LabFrontWall"), FVector(0.0, -HalfY, 0.0), 180.0), Add(TEXT("LabSideWall"), FVector(HalfX, 0.0, 0.0), 270.0), Add(TEXT("LabRoof"), FVector::ZeroVector, 0.0)})
	{
		if (Wall)
		{
			Walls.Add(Wall);
		}
	}
	Add(TEXT("LabFloor"), FVector::ZeroVector, 0.0);
	Add(TEXT("LabFurniture"), FVector::ZeroVector, 0.0);
	Hook = Add(TEXT("LabHook"), FVector::ZeroVector, 0.0);
	Cable = Add(TEXT("LabCable"), FVector::ZeroVector, 0.0);

	// Soft light from the ceiling's panels and the windows: long highlights along the metal. Two
	// spots from under the crane's rails draw the shadows.
	auto Panels = [this](const FVector& Place, const FVector& Target, float Candelas, float Width, float Height, const FLinearColor& Color) {
		URectLightComponent* Light = NewObject<URectLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRelativeLocation(Place * 100.0);
		Light->SetRelativeRotation((Target - Place).Rotation());
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetSourceWidth(Width * 100.0f);
		Light->SetSourceHeight(Height * 100.0f);
		Light->SetAttenuationRadius(4500.0f);
		Light->SetBarnDoorAngle(88.0f);
		Light->SetBarnDoorLength(20.0f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
	};
	auto Spot = [this](const FVector& Place, const FVector& Target, float Candelas, float Cone, const FLinearColor& Color) {
		USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRelativeLocation(Place * 100.0);
		Light->SetRelativeRotation((Target - Place).Rotation());
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(4000.0f);
		Light->SetInnerConeAngle(0.6f * Cone);
		Light->SetOuterConeAngle(Cone);
		Light->SetSourceRadius(40.0f);
		Light->SetCastShadows(true);
		Light->RegisterComponent();
	};
	const FLinearColor Neutral(1.0f, 0.96f, 0.9f), Cool(0.8f, 0.9f, 1.0f), Warm(1.0f, 0.88f, 0.74f);
	const FVector Middle(0.0, 0.0, 2.5);
	Panels(FVector(-6.0, 0.0, 13.6), FVector(-6.0, 0.01, 0.0), 420.0f, 14.0f, 3.0f, Neutral);
	Panels(FVector(6.0, 0.0, 13.6), FVector(6.0, 0.01, 0.0), 420.0f, 14.0f, 3.0f, Neutral);
	Panels(FVector(0.0, 12.6, 6.8), Middle, 380.0f, 12.0f, 5.5f, Cool);  // the windows (site south is Unreal's +y)
	Spot(FVector(-11.0, -9.0, 11.2), Middle, 900.0f, 34.0f, Warm);
	Spot(FVector(12.0, 7.0, 11.2), Middle, 620.0f, 34.0f, Cool);

	// The hall itself, as the metal mirrors it. Taken once it is drawn properly, from where the
	// engine hangs (what is nearer than the threshold is left out).
	Ambient = NewObject<USkyLightComponent>(this);
	Ambient->SetupAttachment(Root);
	Ambient->SetMobility(EComponentMobility::Movable);
	Ambient->SetRelativeLocation(FVector(0.0, 0.0, 280.0));
	Ambient->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	Ambient->bRealTimeCapture = false;
	Ambient->bLowerHemisphereIsBlack = false;
	Ambient->SkyDistanceThreshold = 420.0f;
	Ambient->CubemapResolution = 256;
	Ambient->SetIntensity(1.0f);
	Ambient->RegisterComponent();
	RecaptureAt = {0.3, 1.5, 4.0, 10.0, 25.0};
}

void AEngineLabDirector::BeginPlay()
{
	Super::BeginPlay();
	if (GEngine && GEngine->GameViewport)
	{
		Panel = SNew(SEngineLabPanel).Director(this);
		GEngine->GameViewport->AddViewportWidgetContent(Panel.ToSharedRef(), 10);
	}
}

void AEngineLabDirector::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Panel.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
	}
	Panel.Reset();
	if (bMaking)
	{
		Making.Wait();
	}
	Super::EndPlay(EndPlayReason);
}

// --- The design --------------------------------------------------------------------------------

void AEngineLabDirector::OpenDesign(const rocket::EngineDesign& Design)
{
	Engine.Design = Design;
	rocket::Clamp(Engine.Design);
	Engine.Design.id = rocket::MakeId(Engine.Design.name);
	Engine.Performance = rocket::Evaluate(Engine.Design);
	PlanetSim::SaveWorkingDesign(Engine.Design);
	Message.Reset();
	++Revision;
	++ModelRevision;
	ChangedAt = -100.0;  // at once
	PlaceEngine();
}

bool AEngineLabDirector::OpenById(const FString& Id)
{
	for (const rocket::EngineDesign& Design : PlanetSim::LoadEngineDesigns())
	{
		if (Id.Equals(UTF8_TO_TCHAR(Design.id.c_str()), ESearchCase::IgnoreCase))
		{
			OpenDesign(Design);
			return true;
		}
	}
	for (const rocket::EngineDesign& Design : rocket::Presets())
	{
		if (Id.Equals(UTF8_TO_TCHAR(Design.id.c_str()), ESearchCase::IgnoreCase))
		{
			OpenDesign(Design);
			return true;
		}
	}
	return false;
}

void AEngineLabDirector::SetDesign(const rocket::EngineDesign& Design)
{
	rocket::EngineDesign Next = Design;
	rocket::Clamp(Next);
	if (PlanetSim::IsSameEngine(Next, Engine.Design))
	{
		return;
	}
	Next.tested = false;
	Engine.Design = Next;
	Engine.Performance = rocket::Evaluate(Next);
	Message.Reset();
	++Revision;
	++ModelRevision;
	ChangedAt = FPlatformTime::Seconds();
	PlaceEngine();
}

void AEngineLabDirector::SetEngineName(const FString& Name)
{
	const FString Trimmed = Name.TrimStartAndEnd().Left(40);
	if (!Trimmed.IsEmpty())
	{
		Engine.Design.name = TCHAR_TO_UTF8(*Trimmed);
		Engine.Design.id = rocket::MakeId(Engine.Design.name);
		++Revision;
	}
}

bool AEngineLabDirector::Save(FString& OutError)
{
	if (Engine.Performance.HasImpossible())
	{
		OutError = TEXT("This engine cannot work: see the problems.");
		Message = OutError;
		++Revision;
		return false;
	}
	if (!PlanetSim::SaveEngineDesign(Engine.Design, OutError))
	{
		Message = OutError;
		++Revision;
		return false;
	}
	if (UPartCatalogSubsystem* Parts = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>() : nullptr)
	{
		Parts->SetEngine(Engine.Design);
	}
	PlanetSim::SaveWorkingDesign(Engine.Design);
	Message = FString::Printf(TEXT("Saved: %s is now among the hangar's engines."), UTF8_TO_TCHAR(Engine.Design.name.c_str()));
	++Revision;
	return true;
}

bool AEngineLabDirector::IsSaved() const
{
	for (const rocket::EngineDesign& Design : PlanetSim::LoadEngineDesigns())
	{
		if (Design.id == Engine.Design.id && PlanetSim::IsSameEngine(Design, Engine.Design))
		{
			return true;
		}
	}
	return false;
}

bool AEngineLabDirector::DeleteSaved(const FString& Id)
{
	const bool bDeleted = PlanetSim::DeleteEngineDesign(Id);
	++Revision;
	return bDeleted;
}

void AEngineLabDirector::Test()
{
	if (Engine.Performance.HasImpossible())
	{
		Message = TEXT("This engine cannot work: see the problems.");
		++Revision;
		return;
	}
	PlanetSim::SaveWorkingDesign(Engine.Design);
	APlanetSimGameMode::TravelToTestStand(this);
}

void AEngineLabDirector::Leave(bool bToHangar)
{
	PlanetSim::SaveWorkingDesign(Engine.Design);
	if (bToHangar)
	{
		APlanetSimGameMode::TravelToHangar(this, FString());
	}
	else
	{
		AHangarDirector::ForgetWaitingCraft();
		APlanetSimGameMode::TravelToMenu(this);
	}
}

// --- The model ---------------------------------------------------------------------------------

void AEngineLabDirector::PlaceEngine()
{
	using namespace EngineLabPrivate;
	const double Length = Engine.Performance.Length();
	// The bell hangs free of the plinth, with room to swing.
	EngineFoot = PlinthHigh + FMath::Clamp(0.35 + 0.5 * Engine.Performance.exitRadius, 0.45, 1.3);
	const double Top = EngineFoot + Length;
	EngineRoot->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * (EngineFoot + 0.5 * Length)));
	const double HookScale = FMath::Clamp(0.6 + 0.12 * Length, 0.7, 1.4);
	const double CableFrom = Top + HookHigh * HookScale - 0.02;
	if (Hook)
	{
		Hook->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * Top));
		Hook->SetRelativeScale3D(FVector(HookScale));
	}
	if (Cable)
	{
		Cable->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * CableFrom));
		Cable->SetRelativeScale3D(FVector(HookScale, HookScale, FMath::Max(TrolleyZ - CableFrom, 0.01)));
	}
	if (Ambient)
	{
		Ambient->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * FMath::Clamp(EngineFoot + 0.5 * Length, 1.5, 7.0)));
		Ambient->SkyDistanceThreshold = static_cast<float>(100.0 * FMath::Clamp(0.5 * Length + 1.3, 2.0, 7.0));
	}
}

void AEngineLabDirector::StartModel(double Detail)
{
	bMaking = true;
	MakingRevision = ModelRevision;
	MakingDetail = Detail;
	Making = Async(EAsyncExecution::ThreadPool, [Copy = Engine, Detail]() { return PlanetSim::MakeEngineGeometry(Copy, Detail); });
}

void AEngineLabDirector::FinishModel()
{
	const double Start = FPlatformTime::Seconds();
	const PlanetSim::FEngineGeometry Geometry = Making.Get();
	bMaking = false;
	FixedModel->SetStaticMesh(PlanetSim::MakeEngineMesh(Geometry.Fixed));
	MovingModel->SetStaticMesh(PlanetSim::MakeEngineMesh(Geometry.Moving));
	PivotZ = Geometry.PivotZ;
	Pivot->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * PivotZ));
	MovingModel->SetRelativeLocation(FVector(0.0, 0.0, -100.0 * PivotZ));
	ModelTriangles = Geometry.Triangles;
	ShownRevision = MakingRevision;
	ShownDetail = MakingDetail;
	UE_LOG(LogPlanetSim, Verbose, TEXT("Engine Lab: model of %d triangles set up in %.0f ms"), ModelTriangles, (FPlatformTime::Seconds() - Start) * 1000.0);
}

void AEngineLabDirector::Tick(float DeltaSeconds)
{
	using namespace EngineLabPrivate;
	Super::Tick(DeltaSeconds);
	if (bMaking && Making.IsReady())
	{
		FinishModel();
	}
	// A rough model while the numbers still move, the full one once they rest.
	const double Rested = FPlatformTime::Seconds() - ChangedAt;
	bModelCurrent = ShownRevision == ModelRevision && ShownDetail >= 1.0;
	if (!bMaking && !bModelCurrent)
	{
		if (Rested > FullDelay)
		{
			StartModel(1.0);
		}
		else if (ShownRevision != ModelRevision && Rested > QuickDelay)
		{
			StartModel(QuickDetail);
		}
	}
	// The gimbal's check: out, once round, back.
	if (GimbalTime >= 0.0)
	{
		GimbalTime += DeltaSeconds;
		const double T = GimbalTime / GimbalCheck;
		const double Angle = FMath::DegreesToRadians(Engine.Design.gimbalDeg) * FMath::SmoothStep(0.0, 0.2, T) * (1.0 - FMath::SmoothStep(0.8, 1.0, T));
		const double Round = 2.0 * UE_DOUBLE_PI * FMath::SmoothStep(0.15, 0.85, T);
		Pivot->SetRelativeRotation(FQuat(FVector(FMath::Cos(Round), FMath::Sin(Round), 0.0), Angle));
		if (T >= 1.0)
		{
			GimbalTime = -1.0;
			Pivot->SetRelativeRotation(FQuat::Identity);
		}
	}
	UpdateWalls();
	Age += DeltaSeconds;
	if (Ambient && !RecaptureAt.IsEmpty() && Age > RecaptureAt[0])
	{
		RecaptureAt.RemoveAt(0);
		Ambient->RecaptureSky();
	}
}

void AEngineLabDirector::UpdateWalls()
{
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	if (Walls.Num() < 5 || !PlayerController || !PlayerController->PlayerCameraManager)
	{
		return;
	}
	const FVector Camera = PlayerController->PlayerCameraManager->GetCameraLocation();
	for (UStaticMeshComponent* Wall : Walls)
	{
		// Each wall looks along its site -y, Unreal's +y; the roof looks down.
		const bool bRoof = Wall == Walls.Last();
		const FVector Inwards = bRoof ? FVector(0.0, 0.0, -1.0) : Wall->GetComponentTransform().GetUnitAxis(EAxis::Y);
		const FVector On = Wall->GetComponentLocation() + (bRoof ? FVector(0.0, 0.0, 1440.0) : Inwards * 20.0);
		Wall->SetVisibility(FVector::DotProduct(Camera - On, Inwards) > 0.0);
	}
}
