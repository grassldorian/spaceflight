#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"

#include "MenuDirector.generated.h"

class AUniverseDirector;
class UCameraComponent;

// What is behind the main menu (FPlanetSimSettings::MenuScene).
enum class EMenuScene : uint8
{
	Evening,   // the rocket on the pad, the Sun about to set
	Night,     // the same under floodlights
	Orbit,     // the Mars ship over Earth
	Moon,      // the lander near the Moon's north pole, Earth on the horizon
	Surprise,  // one of these
	Count
};

// One slow move of the camera.
struct FMenuShot
{
	enum class EAxes : uint8
	{
		Pad,     // metres east, north and up from the middle of the pad
		Ground,  // the same from the vessel
		Orbit,   // metres along the orbit, to the left and up from the vessel
	};

	EAxes Axes = EAxes::Pad;
	FVector From = FVector::ZeroVector, To = FVector::ZeroVector;          // the camera
	FVector LookFrom = FVector::ZeroVector, LookTo = FVector::ZeroVector;  // what it looks at
	float FieldOfView = 40.0f;
	float Side = 0.3f;  // where that is on the screen: 0 the middle, 1 the right edge (the menu is on the left)
	float Seconds = 16.0f;
	float Brighter = 0.0f;  // stops more than the camera would choose
};

// The main menu's scene and camera: puts a vessel somewhere worth looking at, and cuts between slow
// moves around it. Being the player's pawn, it also keeps the menu's keys away from the vessel.
UCLASS()
class PLANETSIM_API AMenuDirector : public APawn
{
	GENERATED_BODY()

public:
	AMenuDirector();

	void Setup(AUniverseDirector* InUniverse, EMenuScene InScene);
	// Another scene, behind a dark moment.
	void ChangeScene(EMenuScene InScene);
	EMenuScene GetScene() const { return Scene; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	static const TCHAR* SceneName(EMenuScene InScene);
	static TConstArrayView<FMenuShot> Shots(EMenuScene InScene);
	// The shot's camera in the world, a share of the way through it.
	bool PlaceShot(const FMenuShot& Shot, double Share, FVector& OutLocation, FVector& OutLook, FVector& OutUp) const;

	// Dev aid: stops at one shot, a share of the way through it (below 0: plays on).
	UFUNCTION(Exec)
	void PsMenuShot(int32 Index, float Share = 0.5f);

private:
	void BuildScene();
	void StartShot(int32 Index);

	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;

	TWeakObjectPtr<AUniverseDirector> Universe;
	EMenuScene Scene = EMenuScene::Evening;
	EMenuScene Wanted = EMenuScene::Evening;
	int32 ShotIndex = 0;
	float Bias = 0.0f, Brightest = 0.0f;  // the usual exposure
	double ShotTime = 0.0;
	double Dark = 0.0;       // 0..1
	double DarkTime = 0.0;   // s since a scene was built behind it
	bool bGoingDark = false;
	float Held = -1.0f;      // PsMenuShot
	double SceneUt = 0.0;    // when the scene starts
	double EntryUt = 0.0;    // what the clock showed before
	bool bKnowsUt = false;
};
