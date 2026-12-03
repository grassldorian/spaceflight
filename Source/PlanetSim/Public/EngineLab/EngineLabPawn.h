#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"

#include "EngineLabPawn.generated.h"

class AEngineLabDirector;
class UCameraComponent;

// The Engine Lab's camera: circles the engine.
//  Right drag: turn   Wheel: zoom   Middle drag: up and down   F: the whole engine again
UCLASS()
class PLANETSIM_API AEngineLabPawn : public APawn
{
	GENERATED_BODY()

public:
	AEngineLabPawn();

	void SetDirector(AEngineLabDirector* InDirector) { Director = InDirector; }
	virtual void Tick(float DeltaSeconds) override;

	// Opens a preset or a saved engine: PsLab kestrel_booster.
	UFUNCTION(Exec)
	void PsLab(const FString& Id);
	// Degrees; distance as a multiple of what shows the whole engine; height in engine lengths from its middle.
	UFUNCTION(Exec)
	void PsLabLook(float Yaw, float Pitch, float Distance, float LookHeight);

private:
	void HandleInput(class APlayerController* Controller);

	UPROPERTY(VisibleAnywhere, Category = "Engine Lab")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY()
	TObjectPtr<AEngineLabDirector> Director;

	float YawDeg = -52.0f;
	float PitchDeg = 6.0f;
	float Zoom = 1.0f;
	float Height = 0.0f;   // of the point looked at, in engine lengths from its middle
	double Size = 0.0;     // m, followed smoothly as the engine grows
	double Middle = 0.0;
};
