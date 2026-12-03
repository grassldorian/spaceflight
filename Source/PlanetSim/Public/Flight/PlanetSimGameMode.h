#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "PlanetSimGameMode.generated.h"

class AEngineLabDirector;
class AEngineTestDirector;
class AHangarDirector;
class AUniverseDirector;

// The game mode for both scenes, built entirely from code on any map (the
// project uses the engine's empty Entry map). The URL option ?mode= picks the
// scene:
//  - mode=flight (default): the universe director spawns Earth, Moon and the
//    launch pad, then stands the craft (?craft=<name>) on the pad;
//  - mode=hangar: the hangar director builds the assembly yard and loads the
//    craft for editing;
//  - mode=enginelab: the Engine Lab, with ?engine=<id> or the engine worked on last;
//  - mode=teststand: the flight scene with that engine on the test stand;
//  - mode=menu: the flight scene with the main menu over it (the default for the
//    standalone game).
UCLASS()
class PLANETSIM_API APlanetSimGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APlanetSimGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	// Dev aid: -PsScreenshot=<file.png> [-PsScreenshotDelay=<s>] saves a screenshot
	// (with UI) after the delay and quits. Used to check scenes without a person.
	virtual void StartPlay() override;

	AUniverseDirector* GetDirector() const { return Director; }
	AHangarDirector* GetHangar() const { return Hangar; }
	AEngineLabDirector* GetEngineLab() const { return EngineLab; }
	AEngineTestDirector* GetEngineTest() const { return EngineTest; }
	bool IsHangarMode() const { return bHangarMode; }

	// Reloads the world in the hangar, editing the given craft.
	static void TravelToHangar(const UObject* WorldContext, const FString& CraftName);
	// Reloads the world in flight with the given craft on the pad.
	static void TravelToFlight(const UObject* WorldContext, const FString& CraftName);
	// The Engine Lab, and the test stand with the engine that is being worked on.
	static void TravelToEngineLab(const UObject* WorldContext);
	static void TravelToTestStand(const UObject* WorldContext);
	static void TravelToMenu(const UObject* WorldContext);

	// Console, on the test stand: PsTest start | stop | throttle <share> | altitude <km> | gimbal <deg> | night <0/1>
	// | speed <times> | abort <0/1> | run <seconds at once>.
	UFUNCTION(Exec)
	void PsTest(const FString& What, float Value = 0.0f);

	// Launch site: Florida coast, 28.5729 N, 80.6490 W.
	static constexpr double LaunchLatitudeDeg = 28.5729;
	static constexpr double LaunchLongitudeDeg = -80.6490;

	// Craft stood on the pad / opened in the hangar (Data/Crafts/<name>.craft.json).
	UPROPERTY(EditAnywhere, Config, Category = "Flight")
	FString LaunchCraft = TEXT("Orbiter2");

private:
	AUniverseDirector* EnsureDirector();

	UPROPERTY()
	TObjectPtr<AUniverseDirector> Director;

	UPROPERTY()
	TObjectPtr<AHangarDirector> Hangar;

	UPROPERTY()
	TObjectPtr<AEngineLabDirector> EngineLab;

	UPROPERTY()
	TObjectPtr<AEngineTestDirector> EngineTest;

	FString EngineOption;

	bool bHangarMode = false;
	bool bMenuMode = false;
	bool bLabMode = false;
	bool bTestMode = false;
};
