#include "UI/MenuDirector.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"

#include "Planets/PlanetWeather.h"
#include "Planets/SiteActor.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"

namespace MenuDirectorPrivate
{
	constexpr double DipSeconds = 0.7;         // to black, and back
	constexpr double LongestScene = 900.0;     // s of game time before it starts again: the Sun mustn't set meanwhile
	constexpr double LongestDark = 10.0;       // waiting for ground
	// Night: a long exposure for the last of the light in the sky, and floodlights that suit it.
	constexpr float DuskExposure = -3.2f;  // EV
	constexpr float DuskBias = -0.7f;
	constexpr double DuskLights = 0.09;

	double Ease(double Share)
	{
		// Starts and ends gently, but is already moving when the picture comes up.
		return FMath::Lerp(Share, FMath::SmoothStep(0.0, 1.0, Share), 0.4);
	}
}

AMenuDirector::AMenuDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	PlanetSim::ApplyCameraLook(Camera->PostProcessSettings);
	Bias = Camera->PostProcessSettings.AutoExposureBias;
	Brightest = Camera->PostProcessSettings.AutoExposureMaxBrightness;
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

const TCHAR* AMenuDirector::SceneName(EMenuScene InScene)
{
	static const TCHAR* Names[] = {TEXT("Evening at the Cape"), TEXT("Night at the Cape"), TEXT("Over Earth"), TEXT("On the Moon"), TEXT("Surprise me")};
	return Names[FMath::Clamp(static_cast<int32>(InScene), 0, static_cast<int32>(UE_ARRAY_COUNT(Names)) - 1)];
}

TConstArrayView<FMenuShot> AMenuDirector::Shots(EMenuScene InScene)
{
	using EAxes = FMenuShot::EAxes;
	// The rocket stands on the pad's middle, from 14 to about 78 m; the tower is west of it. In the evening
	// the Sun is in the west-south-west.
	static const FMenuShot Cape[] = {
		// From the sea side, against the evening sky.
		{EAxes::Pad, {98.0, 38.0, 17.0}, {93.0, 22.0, 18.5}, {0.0, 0.0, 46.0}, {0.0, 0.0, 47.0}, 68.0f, 0.36f, 20.0f},
		// Along the stack, sunlit.
		{EAxes::Pad, {-34.0, -112.0, 22.0}, {-14.0, -120.0, 38.0}, {-4.0, 0.0, 45.0}, {-4.0, 0.0, 47.0}, 56.0f, 0.36f, 18.0f},
		// The capsule and the crew arm.
		{EAxes::Pad, {30.0, -34.0, 80.0}, {38.0, -24.0, 76.0}, {-3.0, 0.0, 72.0}, {-3.0, 0.0, 71.0}, 40.0f, 0.34f, 16.0f, 0.5f},
		// Engines, table and trench.
		{EAxes::Pad, {28.0, -46.0, 15.5}, {36.0, -38.0, 17.0}, {0.0, 0.0, 19.0}, {0.0, 0.0, 22.0}, 38.0f, 0.34f, 16.0f},
		// High over the whole complex, with the sea behind it.
		{EAxes::Pad, {-430.0, -260.0, 150.0}, {-380.0, -330.0, 130.0}, {20.0, 0.0, 38.0}, {20.0, 0.0, 40.0}, 38.0f, 0.22f, 20.0f, 0.9f},
		// From far off in the grass, through a long lens.
		{EAxes::Pad, {-400.0, -420.0, 9.0}, {-380.0, -440.0, 9.0}, {-8.0, 0.0, 47.0}, {-8.0, 0.0, 48.0}, 17.0f, 0.36f, 18.0f},
	};
	static const FMenuShot Orbit[] = {
		{EAxes::Orbit, {-15.0, 17.0, 7.0}, {-9.0, 19.5, 8.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, 45.0f, 0.3f, 22.0f},
		{EAxes::Orbit, {19.0, -10.0, 4.0}, {17.0, -14.0, 1.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, 48.0f, 0.34f, 20.0f},
		{EAxes::Orbit, {-34.0, -6.0, 15.0}, {-30.0, -3.0, 12.0}, {4.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, 40.0f, 0.3f, 20.0f},
	};
	static const FMenuShot Moon[] = {
		{EAxes::Ground, {-13.0, 14.0, 0.2}, {-8.0, 16.5, 0.4}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, 46.0f, 0.32f, 22.0f},
		{EAxes::Ground, {9.0, 9.0, 4.5}, {11.5, 6.0, 3.5}, {0.0, 0.0, 0.4}, {0.0, 0.0, 0.4}, 48.0f, 0.34f, 20.0f},
		{EAxes::Ground, {-46.0, 40.0, 9.0}, {-52.0, 32.0, 8.0}, {0.0, 0.0, 2.0}, {0.0, 0.0, 2.0}, 26.0f, 0.34f, 20.0f},
	};
	switch (InScene)
	{
	case EMenuScene::Orbit:
		return Orbit;
	case EMenuScene::Moon:
		return Moon;
	default:
		return Cape;
	}
}

void AMenuDirector::Setup(AUniverseDirector* InUniverse, EMenuScene InScene)
{
	Universe = InUniverse;
	if (InUniverse && InUniverse->GetPostPhysicsComponent())
	{
		AddTickPrerequisiteComponent(InUniverse->GetPostPhysicsComponent());
	}
	if (UUniverseSubsystem* Clock = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr)
	{
		EntryUt = Clock->GetUniversalTime();
		bKnowsUt = true;
	}
	Wanted = InScene;
	BuildScene();
	StartShot(0);
}

void AMenuDirector::ChangeScene(EMenuScene InScene)
{
	if (InScene != Wanted)
	{
		Wanted = InScene;
		bGoingDark = true;
	}
}

void AMenuDirector::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// The clock was the scene's: the next flight starts from what it showed before.
	UUniverseSubsystem* Clock = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (Clock && bKnowsUt)
	{
		Clock->SetUniversalTime(EntryUt);
	}
	Super::EndPlay(EndPlayReason);
}

void AMenuDirector::BuildScene()
{
	AUniverseDirector* U = Universe.Get();
	UUniverseSubsystem* Clock = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!U || !Clock)
	{
		return;
	}
	Scene = Wanted == EMenuScene::Surprise ? static_cast<EMenuScene>(FMath::RandHelper(static_cast<int32>(EMenuScene::Surprise))) : Wanted;
	Clock->SetUniversalTime(UUniverseSubsystem::DefaultStartTime());
	switch (Scene)
	{
	case EMenuScene::Night:
		U->AdvanceToSun(-3.0, false, 0.5);
		break;
	case EMenuScene::Orbit:
		U->AdvanceToSun(24.0, true, 0.6);
		break;
	case EMenuScene::Moon:
		break;
	default:
		U->AdvanceToSun(9.0, false, 0.5);
		break;
	}
	if (U->GetWeather())
	{
		U->GetWeather()->Rebuild(Clock->GetUniversalTime());
	}
	const FString Craft = U->LaunchCraftName;
	U->LaunchCraftName = Scene == EMenuScene::Orbit ? TEXT("MarsLander") : Scene == EMenuScene::Moon ? TEXT("Lander") : TEXT("Orbiter2");
	U->RelaunchCraft();
	U->LaunchCraftName = Craft;
	AVessel* Vessel = U->GetActiveVesselActor();
	if (Vessel && Scene == EMenuScene::Orbit)
	{
		U->PlaceActiveVesselInOrbit(150e3);
		// Along its orbit, rolled a little.
		const FNavVectors Nav = U->GetNavVectors(Vessel);
		const FQuat Turn = FRotationMatrix::MakeFromZX(Nav.Prograde, -Nav.Up).ToQuat() * FQuat(FVector::UpVector, 0.5);
		Vessel->GetHull()->SetWorldRotation(Turn, false, nullptr, ETeleportType::TeleportPhysics);
		Vessel->GetHull()->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
	else if (Vessel && Scene == EMenuScene::Moon)
	{
		// Near the north pole Sun and Earth both stand low on the first of December 2026.
		U->PlaceActiveVesselAboveSurface(astro::BodyId::Moon, 72.0, -64.0, 4.0);
		Vessel->SetLegs(true);
	}
	SceneUt = Clock->GetUniversalTime();
	// Every new vessel takes the player.
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player && Player->GetPawn() != this)
	{
		Player->Possess(this);
	}
	DarkTime = 0.0;
}

void AMenuDirector::StartShot(int32 Index)
{
	ShotIndex = Index % FMath::Max(Shots(Scene).Num(), 1);
	ShotTime = 0.0;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player && Player->PlayerCameraManager)
	{
		Player->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
}

bool AMenuDirector::PlaceShot(const FMenuShot& Shot, double Share, FVector& OutLocation, FVector& OutLook, FVector& OutUp) const
{
	const AUniverseDirector* U = Universe.Get();
	const AVessel* Vessel = U ? U->GetActiveVesselActor() : nullptr;
	if (!U || !Vessel || (Shot.Axes == FMenuShot::EAxes::Pad && !U->GetSite()))
	{
		return false;
	}
	const double Along = MenuDirectorPrivate::Ease(FMath::Clamp(Share, 0.0, 1.0));
	const FVector At = FMath::Lerp(Shot.From, Shot.To, Along), Look = FMath::Lerp(Shot.LookFrom, Shot.LookTo, Along);
	if (Shot.Axes == FMenuShot::EAxes::Pad)
	{
		const FTransform Site = U->GetSite()->GetActorTransform();
		OutLocation = (ASiteActor::PieceTransform(At, 0.0) * Site).GetLocation();
		OutLook = (ASiteActor::PieceTransform(Look, 0.0) * Site).GetLocation();
	}
	else
	{
		const FNavVectors Nav = U->GetNavVectors(Vessel);
		const FVector X = Shot.Axes == FMenuShot::EAxes::Orbit ? Nav.Prograde : Nav.East;
		const FVector Y = Shot.Axes == FMenuShot::EAxes::Orbit ? FVector::CrossProduct(Nav.Prograde, Nav.Up).GetSafeNormal() : Nav.North;
		const FVector Centre = Vessel->GetCenterOfMassWorld();
		auto Place = [&](const FVector& Meters) { return Centre + (X * Meters.X + Y * Meters.Y + Nav.Up * Meters.Z) * PlanetSim::UnrealUnitsPerMeter; };
		OutLocation = Place(At);
		OutLook = Place(Look);
	}
	OutUp = U->GetLocalUp(OutLocation);
	constexpr double Clearance = 1.2;  // m
	const double Height = U->GetHeightAboveGround(OutLocation);
	if (Height < Clearance)
	{
		OutLocation += OutUp * ((Clearance - Height) * PlanetSim::UnrealUnitsPerMeter);
	}
	return true;
}

void AMenuDirector::Tick(float DeltaSeconds)
{
	using namespace MenuDirectorPrivate;
	Super::Tick(DeltaSeconds);
	AUniverseDirector* U = Universe.Get();
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!U || !Player)
	{
		return;
	}
	// Real time: while the loading cover is up the game's time hardly moves.
	const double Step = FMath::Min<double>(GetWorld()->DeltaRealTimeSeconds, 0.05);
	const TConstArrayView<FMenuShot> List = Shots(Scene);
	ShotTime += Step;
	DarkTime += Step;
	if (Held < 0.0f && ShotTime > List[ShotIndex].Seconds - DipSeconds)
	{
		bGoingDark = true;
	}
	if (bGoingDark)
	{
		Dark = FMath::Min(Dark + Step / DipSeconds, 1.0);
		if (Dark >= 1.0)
		{
			bGoingDark = false;
			const bool bNewScene = Wanted != Scene && Wanted != EMenuScene::Surprise;
			if (bNewScene || FMath::Abs(U->GetUniversalTime() - SceneUt) > LongestScene)
			{
				BuildScene();
				StartShot(bNewScene ? 0 : ShotIndex + 1);
			}
			else
			{
				StartShot(ShotIndex + 1);
				DarkTime = 10.0;  // nothing new to wait for
			}
		}
	}
	else if (Dark > 0.0 && ((DarkTime > 0.4 && U->IsSceneReady()) || DarkTime > LongestDark))
	{
		Dark = FMath::Max(Dark - Step / DipSeconds, 0.0);
	}
	if (Player->PlayerCameraManager)
	{
		Player->PlayerCameraManager->SetManualCameraFade(static_cast<float>(FMath::SmoothStep(0.0, 1.0, Dark)), FLinearColor::Black, false);
	}

	const FMenuShot& Shot = Shots(Scene)[ShotIndex];
	FVector Location, Look, Up;
	if (!PlaceShot(Shot, Held >= 0.0f ? Held : ShotTime / Shot.Seconds, Location, Look, Up))
	{
		return;
	}
	Camera->SetFieldOfView(Shot.FieldOfView);
	Camera->PostProcessSettings.AutoExposureMinBrightness = PlanetSim::DarkestExposure(U->GetSpaceSunlight());
	const bool bDusk = Scene == EMenuScene::Night;
	if (ASiteActor* Site = U->GetSite())
	{
		Site->DimLights(bDusk ? DuskLights : 1.0);
	}
	if (bDusk)
	{
		Camera->PostProcessSettings.AutoExposureMinBrightness = DuskExposure;
	}
	Camera->PostProcessSettings.AutoExposureMaxBrightness = bDusk ? DuskExposure : Brightest;
	Camera->PostProcessSettings.AutoExposureBias = bDusk ? DuskBias : Bias + Shot.Brighter;
	Camera->PostProcessSettings.WhiteTemp = PlanetSim::WhiteBalance(U->GetAirSunlight());
	// Turned to the left, so that what it looks at stands beside the menu.
	const double Turn = FMath::Atan(Shot.Side * FMath::Tan(FMath::DegreesToRadians(0.5 * Shot.FieldOfView)));
	const FQuat Straight = FRotationMatrix::MakeFromXZ(Look - Location, Up).ToQuat();
	Camera->SetWorldLocationAndRotation(Location, FQuat(Up, -Turn) * Straight);
}

void AMenuDirector::PsMenuShot(int32 Index, float Share)
{
	Held = Share;
	StartShot(FMath::Max(Index, 0));
	Dark = 0.0;
	bGoingDark = false;
}
