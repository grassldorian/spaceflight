#include "EngineLab/EngineTestDirector.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"

#include "Astro/Atmosphere.h"
#include "Astro/SolarSystem.h"
#include "EngineLab/SEngineTestPanel.h"
#include "FX/FxManager.h"
#include "Flight/KeyBindings.h"
#include "UI/GameUiSubsystem.h"
#include "Flight/OrbitCameraComponent.h"
#include "Flight/PlanetSimGameMode.h"
#include "PlanetSim.h"
#include "Planets/SiteActor.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselData.h"

namespace EngineTestPrivate
{
	// The stand (Tools/Blender/launch_site.py, test_stand and test_cell): metres over its foot, x east, y north.
	constexpr double ExitHeight = 21.3;              // where the bell ends, for all but the longest engines
	constexpr double WallRadius = 3.3;               // of the altitude cell's diffuser
	constexpr double WidestInCell = 3.0;             // m, the bell's exit radius
	const astro::Vec3d BucketHit(0.0, 0.0, 3.9), BucketEnd(0.0, 15.0, 1.6);
	constexpr double RunStep = 0.02;                 // s
	constexpr double DaySun = 32.0, NightSun = -10.0, MostCover = 0.45;  // degrees up, and how much cloud overhead
	constexpr float LampCandelas = 500.0f;          // of each lamp lighting the engine from the open side
	constexpr int32 MaxHistory = 1200;               // points; beyond that every second one goes

	double AirPressure(double Kilometres)
	{
		return astro::SampleAtmosphere(astro::GetBody(astro::BodyId::Earth), Kilometres * 1000.0).pressure;
	}
}

AEngineTestDirector::AEngineTestDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void AEngineTestDirector::InitializeTest(AUniverseDirector* InUniverse, const FString& EngineId)
{
	Universe = InUniverse;
	rocket::EngineDesign Design = rocket::Presets()[0];
	bool bFound = false;
	if (!EngineId.IsEmpty())
	{
		TArray<rocket::EngineDesign> All = PlanetSim::LoadEngineDesigns();
		All.Append(rocket::Presets().data(), static_cast<int32>(rocket::Presets().size()));
		const rocket::EngineDesign* Match = All.FindByPredicate([&](const rocket::EngineDesign& D) { return EngineId.Equals(UTF8_TO_TCHAR(D.id.c_str()), ESearchCase::IgnoreCase); });
		bFound = Match != nullptr;
		Design = Match ? *Match : Design;
	}
	if (!bFound && !PlanetSim::LoadWorkingDesign(Design))
	{
		Design = rocket::Presets()[0];
	}
	Design.id = rocket::MakeId(Design.name);
	Engine = PlanetSim::RegisterEngine(Design);
	if (Universe.IsValid())
	{
		Universe->AdvanceToSun(EngineTestPrivate::DaySun, true, EngineTestPrivate::MostCover);
		BuildCell();
		SpawnEngine();
	}
	FitNewEngine();
}

double AEngineTestDirector::EngineTop() const
{
	return FMath::Min(MountHeight, EngineTestPrivate::ExitHeight + Engine.Performance.Length());
}

void AEngineTestDirector::SpawnEngine()
{
	// A craft of one part. Its catalog holds only that: the engine need not be saved.
	const vessel::PartDefinition Part = rocket::MakePart(Engine.Design, Engine.Performance);
	Catalog.Set(Part);
	vessel::Craft Craft;
	Craft.name = Engine.Design.name;
	vessel::CraftPart One;
	One.id = 1;
	One.definition = Part.id;
	One.activated = true;
	Craft.parts.push_back(One);
	AVessel* Made = Universe->SpawnVesselFromCraft(Catalog, MoveTemp(Craft), FTransform(FVector(0.0, 0.0, 5000.0)));
	if (!Made)
	{
		return;
	}
	Vessel = Made;
	Made->EngineTest.Emplace();
	Universe->SetActive(Made);
	PlaceVessel();
	if (UOrbitCameraComponent* Camera = Made->GetCamera())
	{
		const double Size = FMath::Max(Engine.Performance.Length(), 2.0 * Engine.Performance.exitRadius);
		// From the north, where the deck is open, with the flame below in view.
		Camera->DistanceMeters = static_cast<float>(FMath::Clamp(4.2 * Size, 9.0, 30.0));
		Camera->FocusOffsetMeters = static_cast<float>(-0.35 * Size);
		Camera->PitchDeg = 5.0f;
	}
	Made->PsCameraBearing(190.0f);
}

void AEngineTestDirector::PlaceVessel()
{
	// The frame out to the stand first, then the engine to its place in it.
	const ASiteActor* Site = Universe.IsValid() ? Universe->GetSite() : nullptr;
	FTransform Piece;
	if (!Site || !Vessel.IsValid() || !Site->FindPiece(TEXT("TestStand"), Piece))
	{
		return;
	}
	const FVector Local = Site->GetActorTransform().InverseTransformPosition(Piece.GetLocation());
	const astro::Vec3d Place = Site->GetBodyFixedPosition() + Site->GetBodyFixedAxes() * PlanetSim::ToAstro(Local);
	const astro::LatLonAlt At = astro::BodyFixedToLatLonAlt(Place, astro::GetBody(Site->GetBody()).meanRadius);
	Universe->PlaceActiveVesselAboveSurface(Site->GetBody(), FMath::RadiansToDegrees(At.latitude), FMath::RadiansToDegrees(At.longitude), EngineTop());
	UpdateCell();
}

void AEngineTestDirector::BuildCell()
{
	auto Add = [this](const TCHAR* Model, const FVector& Place, double Yaw) -> UStaticMeshComponent* {
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/PlanetSim/Site/SM_Site_%s.SM_Site_%s"), Model, Model), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			return nullptr;
		}
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetStaticMesh(Mesh);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Root);
		Component->SetRelativeTransform(ASiteActor::PieceTransform(Place, Yaw));
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->RegisterComponent();
		return Component;
	};
	Add(TEXT("TestCell"), FVector::ZeroVector, 0.0);
	Adapter = Add(TEXT("TestAdapter"), FVector::ZeroVector, 0.0);
	for (int32 Index = 0; Index < 8; ++Index)
	{
		if (UStaticMeshComponent* Shell = Add(TEXT("TestShell"), FVector::ZeroVector, 45.0 * Index))
		{
			Shell->SetVisibility(false);
			Shells.Add(Shell);
		}
	}
	for (const double East : {-8.5, 8.5})
	{
		const FVector Place = PlanetSim::ToUnreal(astro::Vec3d(East, 9.0, 27.0)), Target = PlanetSim::ToUnreal(astro::Vec3d(0.0, 0.0, 22.5));
		USpotLightComponent* Lamp = NewObject<USpotLightComponent>(this);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(Root);
		Lamp->SetRelativeLocationAndRotation(Place, (Target - Place).Rotation());
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(EngineTestPrivate::LampCandelas);
		Lamp->SetLightColor(FLinearColor(1.0f, 0.95f, 0.87f));
		Lamp->SetAttenuationRadius(4000.0f);
		Lamp->SetInnerConeAngle(14.0f);
		Lamp->SetOuterConeAngle(34.0f);
		Lamp->SetSourceRadius(30.0f);
		Lamp->SetCastShadows(false);
		Lamp->RegisterComponent();
	}
}

void AEngineTestDirector::UpdateCell()
{
	const ASiteActor* Site = Universe.IsValid() ? Universe->GetSite() : nullptr;
	if (!Site || !Site->FindPiece(TEXT("TestStand"), Stand))
	{
		return;
	}
	SetActorTransform(Stand);
	const double Top = EngineTop();
	if (Adapter)
	{
		const double Gap = MountHeight - Top;
		Adapter->SetVisibility(Gap > 0.03);
		Adapter->SetRelativeLocation(FVector(0.0, 0.0, Top * 100.0));
		Adapter->SetRelativeScale3D(FVector(1.0, 1.0, FMath::Max(Gap, 0.01)));
	}
	// The altitude cell, open towards the camera.
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	const FVector Camera = PlayerController && PlayerController->PlayerCameraManager ? Stand.InverseTransformPosition(PlayerController->PlayerCameraManager->GetCameraLocation()) : FVector::ForwardVector;
	const FVector Towards = FVector(Camera.X, Camera.Y, 0.0).GetSafeNormal();
	for (UStaticMeshComponent* Shell : Shells)
	{
		Shell->SetVisibility(Altitude > 0.0 && FVector::DotProduct(Shell->GetRelativeRotation().Vector(), Towards) < 0.35);
	}
	if (AVessel* Held = Vessel.Get())
	{
		const FTransform Place(Stand.GetRotation(), Stand.TransformPosition(FVector(0.0, 0.0, 100.0 * (Top - 0.5 * Engine.Performance.Length()))));
		UProceduralMeshComponent* Hull = Held->GetHull();
		Hull->SetWorldLocationAndRotation(Place.GetLocation(), Place.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
		Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
}

void AEngineTestDirector::BeginPlay()
{
	Super::BeginPlay();
	if (GEngine && GEngine->GameViewport)
	{
		Panel = SNew(SEngineTestPanel).Director(this);
		GEngine->GameViewport->AddViewportWidgetContent(Panel.ToSharedRef(), 10);
	}
}

void AEngineTestDirector::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Panel.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
	}
	Panel.Reset();
	Super::EndPlay(EndPlayReason);
}

// --- Controls ----------------------------------------------------------------------------------

void AEngineTestDirector::Start()
{
	const rocket::RunPhase Phase = Run.State().phase;
	if (Phase != rocket::RunPhase::Ready && Phase != rocket::RunPhase::Stopped)
	{
		return;
	}
	Message.Reset();
	History = FHistory();
	HistoryStep = 0.1;
	LastRecorded = -1.0;
	++HistoryRevision;
	bPassed = false;
	Run.Start();
}

void AEngineTestDirector::Stop()
{
	Run.Stop();
}

void AEngineTestDirector::FitNewEngine()
{
	Run = rocket::EngineRun(Engine.Design, Engine.Performance, Series++);
	bExploded = false;
	bPassed = false;
	Gimbal = FVector2D::ZeroVector;
	History = FHistory();
	++HistoryRevision;
	Message.Reset();
	if (AVessel* Held = Vessel.Get())
	{
		Held->SetActorHiddenInGame(false);
	}
}

void AEngineTestDirector::SetGimbal(const FVector2D& Degrees)
{
	Gimbal = Degrees.SizeSquared() > 0.0 ? Degrees.GetSafeNormal() * FMath::Min(Degrees.Size(), Engine.Design.gimbalDeg) : FVector2D::ZeroVector;
}

bool AEngineTestDirector::FitsCell() const
{
	return Engine.Performance.exitRadius <= EngineTestPrivate::WidestInCell;
}

double AEngineTestDirector::GetAmbientPressure() const
{
	// (The stand itself is a few metres above the sea.)
	return EngineTestPrivate::AirPressure(Altitude);
}

void AEngineTestDirector::SetNight(bool bOn)
{
	if (bNight == bOn || !Universe.IsValid())
	{
		return;
	}
	if (Universe->AdvanceToSun(bOn ? EngineTestPrivate::NightSun : EngineTestPrivate::DaySun, !bOn, EngineTestPrivate::MostCover))
	{
		bNight = bOn;
		PlaceVessel();
	}
}

void AEngineTestDirector::BackToLab()
{
	PlanetSim::SaveWorkingDesign(Engine.Design);
	APlanetSimGameMode::TravelToEngineLab(this);
}

void AEngineTestDirector::ToMenu()
{
	APlanetSimGameMode::TravelToMenu(this);
}

// --- The run -----------------------------------------------------------------------------------

void AEngineTestDirector::StepRun(double Seconds)
{
	using namespace EngineTestPrivate;
	double Left = Seconds;
	while (Left > 1e-9)
	{
		const double Dt = FMath::Min(Left, RunStep);
		Run.Step(Dt, Throttle, GetAmbientPressure(), bAutoAbort);
		Left -= Dt;
		Record();
		if (!bPassed && Run.PassedRatedTime())
		{
			Finish();
		}
	}
	const rocket::RunState& State = Run.State();
	if (State.phase == rocket::RunPhase::Failed && !bExploded)
	{
		bExploded = true;
		Message = FString::Printf(TEXT("Failed after %.1f s: %s"), State.time, UTF8_TO_TCHAR(rocket::Name(State.failure)));
		if (AVessel* Held = Vessel.Get())
		{
			// How hard it goes depends on what was flowing.
			const double Force = FMath::Clamp(FMath::Sqrt(Engine.Performance.massFlow / 400.0), 0.25, 1.6);
			if (AFxManager* Fx = Universe.IsValid() ? Universe->GetFx() : nullptr)
			{
				Fx->SpawnExplosion(Held->GetCenterOfMassWorld(), FVector::ZeroVector, static_cast<float>(Force));
			}
			Held->SetActorHiddenInGame(true);
		}
	}
	else if (State.aborted && Message.IsEmpty())
	{
		Message = FString::Printf(TEXT("The stand's computer shut it down after %.1f s: something was about to give."), State.time);
	}
}

void AEngineTestDirector::Finish()
{
	bPassed = true;
	Message = FString::Printf(TEXT("Passed: it has run its rated %.0f s and counts as tested."), Engine.Performance.ratedBurnTime);
	if (Engine.Design.tested)
	{
		return;
	}
	Engine.Design.tested = true;
	PlanetSim::SaveWorkingDesign(Engine.Design);
	// Also in the hangar, if this is the engine saved there.
	for (const rocket::EngineDesign& Saved : PlanetSim::LoadEngineDesigns())
	{
		if (Saved.id == Engine.Design.id && PlanetSim::IsSameEngine(Saved, Engine.Design))
		{
			FString Error;
			PlanetSim::SaveEngineDesign(Engine.Design, Error);
			if (UPartCatalogSubsystem* Parts = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>() : nullptr)
			{
				Parts->SetEngine(Engine.Design);
			}
		}
	}
}

void AEngineTestDirector::Record()
{
	const rocket::RunState& State = Run.State();
	const bool bRuns = State.phase == rocket::RunPhase::Starting || State.phase == rocket::RunPhase::Running || State.phase == rocket::RunPhase::Stopping;
	if (!bRuns || State.time < LastRecorded + HistoryStep)
	{
		return;
	}
	LastRecorded = State.time;
	History.Thrust.Add(FVector2D(State.time, State.thrust / 1.0e3));
	History.Pressure.Add(FVector2D(State.time, State.pressureShare * Engine.Performance.chamberPressure / 1.0e5));
	History.Vibration.Add(FVector2D(State.time, State.vibration));
	if (History.Thrust.Num() > EngineTestPrivate::MaxHistory)
	{
		for (TArray<FVector2D>* Line : {&History.Thrust, &History.Pressure, &History.Vibration})
		{
			for (int32 Index = 0; 2 * Index < Line->Num(); ++Index)
			{
				(*Line)[Index] = (*Line)[2 * Index];
			}
			Line->SetNum((Line->Num() + 1) / 2);
		}
		HistoryStep *= 2.0;
	}
	++HistoryRevision;
}

void AEngineTestDirector::UpdateTest()
{
	using namespace EngineTestPrivate;
	AVessel* Held = Vessel.Get();
	if (!Held || !Held->EngineTest)
	{
		return;
	}
	const rocket::RunState& State = Run.State();
	const rocket::EnginePerformance& P = Engine.Performance;
	AVessel::FEngineTest& Test = *Held->EngineTest;
	Test.Fraction = State.phase == rocket::RunPhase::Failed || State.pressureShare < 0.02 ? 0.0 : State.pressureShare * FMath::Clamp(State.flame, 0.0, 1.0);
	Test.AmbientPressure = GetAmbientPressure();
	Test.ExitPressure = P.exitPressure;
	Test.JetRadius = P.throatRadius * FMath::Sqrt(FMath::Max(P.FilledAreaRatio(FMath::Max(State.pressureShare, 0.02), Test.AmbientPressure), 1.0));
	Test.Flow = State.massFlow;
	const double Usual = rocket::MixtureRange(Engine.Design.propellants).usual;
	Test.Soot = FMath::Clamp(1.0 + 2.5 * (1.0 - Engine.Design.mixtureRatio / Usual), 0.2, 2.0);
	Test.Gimbal = astro::Vec3d(FMath::DegreesToRadians(Gimbal.X), FMath::DegreesToRadians(Gimbal.Y), 0.0);
	Test.WallRadius = Altitude > 0.0 ? WallRadius : 0.0;
	Test.bDeflected = true;
	Test.DeflectAt = Stand.TransformPosition(PlanetSim::ToUnreal(BucketHit));
	Test.DeflectEnd = Stand.TransformPosition(PlanetSim::ToUnreal(BucketEnd));
	Test.DeflectWay = Stand.TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(0.0, 1.0, 0.03))).GetSafeNormal();
}

void AEngineTestDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (UGameUiSubsystem* Ui = UGameUiSubsystem::WantsMenu(PC) ? UGameUiSubsystem::Get(this) : nullptr)
		{
			Ui->OpenPause();
			return;
		}
		if (PlanetSimKeys::Pressed(PC, EPlanetSimKey::Stage))
		{
			const rocket::RunPhase Phase = Run.State().phase;
			if (Phase == rocket::RunPhase::Starting || Phase == rocket::RunPhase::Running)
			{
				Stop();
			}
			else
			{
				Start();
			}
		}
		const double Change = (PlanetSimKeys::Down(PC, EPlanetSimKey::ThrottleUp) ? 1.0 : 0.0) - (PlanetSimKeys::Down(PC, EPlanetSimKey::ThrottleDown) ? 1.0 : 0.0);
		SetThrottle(Throttle + 0.5 * Change * DeltaSeconds);
	}
	StepRun(FMath::Min(DeltaSeconds, 0.1f) * Speed);
	UpdateCell();
	UpdateTest();
}
