#include "Flight/PlanetSimGameMode.h"

#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Containers/Ticker.h"
#include "Misc/CommandLine.h"
#include "TimerManager.h"
#include "RHI.h"
#include "UnrealClient.h"

#include "EngineUtils.h"
#include "EngineLab/EngineLabDirector.h"
#include "EngineLab/EngineLabPawn.h"
#include "EngineLab/EngineTestDirector.h"
#include "FX/VesselFxComponent.h"
#include "Flight/QualitySettings.h"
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
	bLabMode = Mode.Equals(TEXT("enginelab"), ESearchCase::IgnoreCase);
	bTestMode = Mode.Equals(TEXT("teststand"), ESearchCase::IgnoreCase);
	EngineOption = UGameplayStatics::ParseOption(Options, TEXT("engine"));
	// The standalone game opens on the main menu; play-in-editor and tests go straight to flight.
	bMenuMode = Mode.Equals(TEXT("menu"), ESearchCase::IgnoreCase) || (Mode.IsEmpty() && !GIsEditor);
	const FString Craft = UGameplayStatics::ParseOption(Options, TEXT("craft"));
	if (!Craft.IsEmpty())
	{
		LaunchCraft = Craft;
	}
	if (bHangarMode || bLabMode || bTestMode)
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

	// The cursor stays visible: every mode has panels to click.
	NewPlayer->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	NewPlayer->SetInputMode(InputMode);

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
		return;
	}
	if (bLabMode)
	{
		if (!EngineLab)
		{
			EngineLab = GetWorld()->SpawnActor<AEngineLabDirector>(AEngineLabDirector::StaticClass(), FTransform::Identity, Params);
			EngineLab->InitializeLab(EngineOption);
		}
		AEngineLabPawn* Pawn = GetWorld()->SpawnActor<AEngineLabPawn>(AEngineLabPawn::StaticClass(), FTransform::Identity, Params);
		Pawn->SetDirector(EngineLab);
		NewPlayer->Possess(Pawn);
		return;
	}

	AUniverseDirector* Universe = EnsureDirector();
	if (bTestMode)
	{
		if (!EngineTest)
		{
			EngineTest = GetWorld()->SpawnActor<AEngineTestDirector>(AEngineTestDirector::StaticClass(), FTransform::Identity, Params);
			EngineTest->InitializeTest(Universe, EngineOption);
		}
		if (AVessel* Held = EngineTest->GetVessel())
		{
			NewPlayer->Possess(Held);
		}
		return;
	}
	AVessel* Vessel = Universe->GetActiveVesselActor();
	if (!Vessel)
	{
		Vessel = Universe->SpawnVesselOnPad(LaunchCraft);
	}
	if (Vessel)
	{
		NewPlayer->Possess(Vessel);
	}
}

void APlanetSimGameMode::StartPlay()
{
	Super::StartPlay();
	PlanetSimQuality::ApplySaved();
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
	// The window may open under the player's mouse: a stray move would turn the camera.
	if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
	{
		Viewport->SetIgnoreInput(true);
	}
	float Delay = 8.0f;
	FParse::Value(FCommandLine::Get(), TEXT("PsScreenshotDelay="), Delay);
	// -PsPauseAt=<s> pauses the game that many seconds in (after the scene is set up), so
	// the shot shows a still scene the renderer has had time to settle on. The shot then
	// runs on real time, since game-time timers stop while paused.
	float PauseAt = -1.0f;
	FParse::Value(FCommandLine::Get(), TEXT("PsPauseAt="), PauseAt);
	const bool bRealTime = PauseAt > 0.0f;
	TWeakObjectPtr<APlanetSimGameMode> WeakThis(this);
	auto Schedule = [this, bRealTime, WeakThis](float Seconds, TFunction<void()> Action) {
		if (bRealTime)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, Action](float) {
				if (WeakThis.IsValid())
				{
					Action();
				}
				return false;
			}), Seconds);
		}
		else
		{
			FTimerHandle Handle;
			GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Action]() { Action(); }), Seconds, false);
		}
	};
	if (bRealTime)
	{
		FTimerHandle PauseTimer;
		GetWorldTimerManager().SetTimer(PauseTimer, FTimerDelegate::CreateWeakLambda(this, [this]() {
			if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
			{
				SetPause(Controller);
				UE_LOG(LogPlanetSim, Display, TEXT("Paused for the screenshot"));
			}
		}), PauseAt, false);
	}
	// Frame times averaged over the frames before the shot (a single frame wobbles by a
	// millisecond); -PsProfileGPU also logs a GPU profile of one of them.
	struct FFrameAverage
	{
		int32 Frames = 0;
		double Seconds = 0.0, GameThread = 0.0, RenderThread = 0.0, Gpu = 0.0, Worst = 0.0;
		FTSTicker::FDelegateHandle Handle;
	};
	TSharedRef<FFrameAverage> Average = MakeShared<FFrameAverage>();
	Schedule(FMath::Max(Delay - 2.0f, 0.1f), [Average]() {
		Average->Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Average](float DeltaTime) {
			++Average->Frames;
			Average->Seconds += FApp::GetDeltaTime();
			Average->Worst = FMath::Max(Average->Worst, FApp::GetDeltaTime());
			Average->GameThread += FPlatformTime::ToMilliseconds(GGameThreadTime);
			Average->RenderThread += FPlatformTime::ToMilliseconds(GRenderThreadTime);
			Average->Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			return true;
		}));
	});
	if (FParse::Param(FCommandLine::Get(), TEXT("PsProfileGPU")))
	{
		// Before the averaged frames: the profiled frame itself is slow.
		Schedule(FMath::Max(Delay - 3.0f, 0.1f), [this]() {
			if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
			{
				Controller->ConsoleCommand(TEXT("ProfileGPU"));
			}
		});
	}
	const auto GetVessel = [this]() -> const AVessel* {
		for (TActorIterator<AUniverseDirector> It(GetWorld()); It; ++It)
		{
			return It->GetActiveVesselActor();
		}
		return nullptr;
	};
	TFunction<void()> Capture = [this, ShotPath, Average, GetVessel]() {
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
		// Frame timing before the shot, for performance checks.
		FTSTicker::GetCoreTicker().RemoveTicker(Average->Handle);
		const double Frames = FMath::Max(Average->Frames, 1);
		UE_LOG(LogPlanetSim, Display, TEXT("Frame %.1f ms (game thread %.1f ms, render thread %.1f ms, GPU %.1f ms; mean of %d frames, slowest %.0f ms)"),
			Average->Frames > 0 ? Average->Seconds * 1000.0 / Frames : FApp::GetDeltaTime() * 1000.0, Average->GameThread / Frames,
			Average->RenderThread / Frames, Average->Gpu / Frames, Average->Frames, Average->Worst * 1000.0);
		if (const AVessel* Vessel = GetVessel())
		{
			UE_LOG(LogPlanetSim, Display, TEXT("Vessel at Mach %.2f, %.1f kPa, vapour %.2f in %d collars"), Vessel->GetConditions().Mach,
				Vessel->GetConditions().DynamicPressure * 0.001, Vessel->GetFx() ? Vessel->GetFx()->GetVaporConeIntensity() : 0.0,
				Vessel->GetFx() ? Vessel->GetFx()->GetCollarCount() : 0);
		}
	};
	// -PsShotMach=<mach>: from the delay on, the shot waits until the vessel is that fast.
	float ShotMach = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("PsShotMach="), ShotMach))
	{
		Schedule(Delay, [WeakThis, GetVessel, Capture, ShotMach]() {
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, GetVessel, Capture, ShotMach](float) {
				if (!WeakThis.IsValid())
				{
					return false;
				}
				const AVessel* Vessel = GetVessel();
				if (Vessel && Vessel->GetConditions().Mach < ShotMach)
				{
					return true;
				}
				Capture();
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { FPlatformMisc::RequestExit(false); return false; }), 2.0f);
				return false;
			}));
		});
		return;
	}
	Schedule(Delay, Capture);
	Schedule(Delay + 2.0f, []() { FPlatformMisc::RequestExit(false); });
}

void APlanetSimGameMode::PsTest(const FString& What, float Value)
{
	if (!EngineTest)
	{
		return;
	}
	const TPair<const TCHAR*, TFunction<void()>> Actions[] = {
		{TEXT("start"), [&]() { EngineTest->Start(); }},
		{TEXT("stop"), [&]() { EngineTest->Stop(); }},
		{TEXT("throttle"), [&]() { EngineTest->SetThrottle(Value); }},
		{TEXT("altitude"), [&]() { EngineTest->SetAltitude(Value); }},
		{TEXT("gimbal"), [&]() { EngineTest->SetGimbal(FVector2D(0.0, Value)); }},
		{TEXT("night"), [&]() { EngineTest->SetNight(Value > 0.0f); }},
		{TEXT("speed"), [&]() { EngineTest->SetSpeed(FMath::RoundToInt32(Value)); }},
		{TEXT("abort"), [&]() { EngineTest->SetAutoAbort(Value > 0.0f); }},
		{TEXT("run"), [&]() { EngineTest->StepRun(Value); }},
	};
	for (const TPair<const TCHAR*, TFunction<void()>>& Action : Actions)
	{
		if (What.Equals(Action.Key, ESearchCase::IgnoreCase))
		{
			Action.Value();
			return;
		}
	}
	UE_LOG(LogPlanetSim, Warning, TEXT("PsTest: no '%s'"), *What);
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

void APlanetSimGameMode::TravelToEngineLab(const UObject* WorldContext)
{
	UGameplayStatics::OpenLevel(WorldContext, FName(PlanetSimGameModePrivate::MapPath), true, TEXT("mode=enginelab"));
}

void APlanetSimGameMode::TravelToTestStand(const UObject* WorldContext)
{
	UGameplayStatics::OpenLevel(WorldContext, FName(PlanetSimGameModePrivate::MapPath), true, TEXT("mode=teststand"));
}

void APlanetSimGameMode::TravelToMenu(const UObject* WorldContext)
{
	UGameplayStatics::OpenLevel(WorldContext, FName(PlanetSimGameModePrivate::MapPath), true, TEXT("mode=menu"));
}
