#include "Flight/PlanetSimGameMode.h"

#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "TimerManager.h"
#include "RHI.h"
#include "UnrealClient.h"

#include "EngineUtils.h"
#include "Hangar/HangarDirector.h"
#include "Planets/SkyActor.h"
#include "Universe/AstroConversions.h"
#include "PlanetSim.h"
#include "Hangar/HangarPawn.h"
#include "UI/FlightHUD.h"
#include "UI/MainMenuHUD.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace PlanetSimGameModePrivate
{
	const TCHAR* MapPath = TEXT("/Engine/Maps/Entry");
}

APlanetSimGameMode::APlanetSimGameMode()
{
	HUDClass = APlanetSimFlightHUD::StaticClass();
	// Pawns are spawned by the directors, not by the default pawn logic.
	DefaultPawnClass = nullptr;
}

void APlanetSimGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	const FString Mode = UGameplayStatics::ParseOption(Options, TEXT("mode"));
	bHangarMode = Mode.Equals(TEXT("hangar"), ESearchCase::IgnoreCase);
	// The standalone game opens on the main menu; play-in-editor and tests go straight to flight.
	bMenuMode = Mode.Equals(TEXT("menu"), ESearchCase::IgnoreCase) || (Mode.IsEmpty() && !GIsEditor);
	const FString Craft = UGameplayStatics::ParseOption(Options, TEXT("craft"));
	if (!Craft.IsEmpty())
	{
		LaunchCraft = Craft;
	}
	if (bHangarMode)
	{
		HUDClass = AHUD::StaticClass();
	}
	else if (bMenuMode)
	{
		HUDClass = AMainMenuHUD::StaticClass();
	}
}

AUniverseDirector* APlanetSimGameMode::EnsureDirector()
{
	if (!Director)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Director = GetWorld()->SpawnActor<AUniverseDirector>(AUniverseDirector::StaticClass(), FTransform::Identity, Params);
		Director->InitializeAtLaunchSite(LaunchLatitudeDeg, LaunchLongitudeDeg);
	}
	return Director;
}

void APlanetSimGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	// Deliberately not calling Super: it would spawn a default pawn at a player start.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (bHangarMode)
	{
		if (!Hangar)
		{
			Hangar = GetWorld()->SpawnActor<AHangarDirector>(AHangarDirector::StaticClass(), FTransform::Identity, Params);
			Hangar->InitializeHangar(LaunchCraft);
		}
		AHangarPawn* Pawn = GetWorld()->SpawnActor<AHangarPawn>(AHangarPawn::StaticClass(), FTransform::Identity, Params);
		Pawn->SetDirector(Hangar);
		NewPlayer->Possess(Pawn);
		NewPlayer->bShowMouseCursor = true;
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		NewPlayer->SetInputMode(InputMode);
		return;
	}

	AUniverseDirector* Universe = EnsureDirector();
	AVessel* Vessel = Universe->GetActiveVesselActor();
	if (!Vessel)
	{
		Vessel = Universe->SpawnVesselOnPad(LaunchCraft);
	}
	if (Vessel)
	{
		NewPlayer->Possess(Vessel);
	}
	// The cursor stays visible for the flight UI (SAS buttons, node editor, map).
	NewPlayer->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	NewPlayer->SetInputMode(InputMode);
}

void APlanetSimGameMode::StartPlay()
{
	Super::StartPlay();
	// Dev aid: -PsCommands="PsOrbit 200;PsMap" runs console commands once the scene is up.
	FString Commands;
	if (FParse::Value(FCommandLine::Get(), TEXT("PsCommands="), Commands, false))
	{
		FTimerHandle CommandTimer;
		GetWorldTimerManager().SetTimer(CommandTimer, FTimerDelegate::CreateWeakLambda(this, [this, Commands]() {
			APlayerController* Controller = GetWorld()->GetFirstPlayerController();
			TArray<FString> List;
			Commands.TrimQuotes().ParseIntoArray(List, TEXT(";"));
			for (const FString& Command : List)
			{
				if (Controller)
				{
					Controller->ConsoleCommand(Command.TrimStartAndEnd());
				}
			}
		}), 2.0f, false);
	}
	FString ShotPath;
	if (!FParse::Value(FCommandLine::Get(), TEXT("PsScreenshot="), ShotPath))
	{
		return;
	}
	float Delay = 8.0f;
	FParse::Value(FCommandLine::Get(), TEXT("PsScreenshotDelay="), Delay);
	FTimerHandle ShotTimer, ExitTimer;
	GetWorldTimerManager().SetTimer(ShotTimer, FTimerDelegate::CreateWeakLambda(this, [this, ShotPath]() {
		FScreenshotRequest::RequestScreenshot(ShotPath, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
		if (const APlayerController* Controller = GetWorld()->GetFirstPlayerController())
		{
			if (Controller->PlayerCameraManager)
			{
				UE_LOG(LogPlanetSim, Display, TEXT("Screenshot view: %s, %s, target %s"), *Controller->PlayerCameraManager->GetCameraLocation().ToString(),
					*Controller->PlayerCameraManager->GetCameraRotation().ToString(), *GetNameSafe(Controller->GetViewTarget()));
			}
			// Where the planets appear on screen, to check sky shots.
			for (TActorIterator<ASkyActor> It(GetWorld()); It; ++It)
			{
				for (const ASkyActor::FPlanetPoint& Point : It->GetPlanetPoints())
				{
					FVector2D Screen;
					const FVector World = Controller->PlayerCameraManager->GetCameraLocation() +
						It->GetActorQuat().RotateVector(PlanetSim::DirectionToUnreal(Point.Direction)) * 1.0e8;
					if (Point.bShown && Controller->ProjectWorldLocationToScreen(World, Screen))
					{
						UE_LOG(LogPlanetSim, Display, TEXT("  %s at (%.0f, %.0f), magnitude %.1f"), *PlanetSim::BodyName(Point.Body), Screen.X, Screen.Y,
							Point.Magnitude);
					}
				}
			}
		}
		// Frame timing at the moment of the shot, for performance checks.
		UE_LOG(LogPlanetSim, Display, TEXT("Frame %.1f ms (game thread %.1f ms, render thread %.1f ms, GPU %.1f ms)"), FApp::GetDeltaTime() * 1000.0,
			FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
			FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
	}), Delay, false);
	GetWorldTimerManager().SetTimer(ExitTimer, FTimerDelegate::CreateLambda([]() { FPlatformMisc::RequestExit(false); }), Delay + 2.0f, false);
}

void APlanetSimGameMode::TravelToHangar(const UObject* WorldContext, const FString& CraftName)
{
	UGameplayStatics::OpenLevel(WorldContext, FName(PlanetSimGameModePrivate::MapPath), true,
		FString::Printf(TEXT("mode=hangar?craft=%s"), *CraftName));
}

void APlanetSimGameMode::TravelToFlight(const UObject* WorldContext, const FString& CraftName)
{
	UGameplayStatics::OpenLevel(WorldContext, FName(PlanetSimGameModePrivate::MapPath), true,
		FString::Printf(TEXT("mode=flight?craft=%s"), *CraftName));
}
