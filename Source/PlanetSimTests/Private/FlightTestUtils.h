// Shared helpers for end-to-end flight tests: start a real play-in-editor session
// (headless with -NullRHI), let APlanetSimGameMode build the scene, then run
// steps against the universe director once it exists.
#pragma once

#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include "Hangar/HangarDirector.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FlightTestUtils
{
	constexpr int32 HundredThousandX = 9;  // index of 100,000x in UUniverseSubsystem::GetWarpRates()
	constexpr int32 FourX = 3;             // fastest physics warp

	// Settings changed in a test's own scope go to a file of their own, not to the player's.
	class FOwnSettingsFile
	{
	public:
		FOwnSettingsFile() : Players(GGameUserSettingsIni)
		{
			GGameUserSettingsIni = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SettingsTest.ini"));
			GConfig->Add(GGameUserSettingsIni, FConfigFile());
		}
		~FOwnSettingsFile()
		{
			GConfig->UnloadFile(GGameUserSettingsIni);
			IFileManager::Get().Delete(*GGameUserSettingsIni, false, true, true);
			GGameUserSettingsIni = Players;
		}

	private:
		FString Players;
	};

	inline UWorld* FindPieWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	inline AUniverseDirector* FindDirector()
	{
		UWorld* World = FindPieWorld();
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<AUniverseDirector> It(World); It; ++It)
		{
			return It->HasActorBegunPlay() && It->GetActiveVesselActor() ? *It : nullptr;
		}
		return nullptr;
	}

	// Runs Step every frame (once the PIE director exists) until it returns true.
	class FDirectorStep : public IAutomationLatentCommand
	{
	public:
		FDirectorStep(FAutomationTestBase* InTest, TFunction<bool(AUniverseDirector&)> InStep, double InTimeout = 60.0)
			: Test(InTest), Step(MoveTemp(InStep)), Timeout(InTimeout)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > Timeout)
			{
				Test->AddError(FString::Printf(TEXT("Step timed out after %.0f s."), Timeout));
				return true;
			}
			AUniverseDirector* Director = FindDirector();
			return Director ? Step(*Director) : false;
		}

	private:
		FAutomationTestBase* Test;
		TFunction<bool(AUniverseDirector&)> Step;
		double Timeout;
	};

	inline AHangarDirector* FindHangar()
	{
		UWorld* World = FindPieWorld();
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<AHangarDirector> It(World); It; ++It)
		{
			return It->HasActorBegunPlay() ? *It : nullptr;
		}
		return nullptr;
	}

	// Runs Step every frame (once the PIE hangar exists) until it returns true.
	class FHangarStep : public IAutomationLatentCommand
	{
	public:
		FHangarStep(FAutomationTestBase* InTest, TFunction<bool(AHangarDirector&)> InStep, double InTimeout = 60.0)
			: Test(InTest), Step(MoveTemp(InStep)), Timeout(InTimeout)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > Timeout)
			{
				Test->AddError(FString::Printf(TEXT("Hangar step timed out after %.0f s."), Timeout));
				return true;
			}
			AHangarDirector* Hangar = FindHangar();
			return Hangar ? Step(*Hangar) : false;
		}

	private:
		FAutomationTestBase* Test;
		TFunction<bool(AHangarDirector&)> Step;
		double Timeout;
	};

	// Starts a fresh play session. Must be called synchronously at the start of
	// RunTest: in the editor, AutomationOpenMap itself queues "start PIE and wait
	// until the world is ready" latent commands, which must come before the test's
	// own steps. bForceReload ends any session left over from the previous test
	// (whose FEndPlayMapCommand only requested the end), so every test gets a new world.
	inline void StartFlight()
	{
		AutomationOpenMap(TEXT("/Engine/Maps/Entry"), /*bForceReload=*/true);
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
