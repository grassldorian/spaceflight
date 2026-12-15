#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"

#include "HangarPawn.generated.h"

class AHangarDirector;
class UCameraComponent;

// Hangar camera and input. Orbits a pivot on the craft's axis.
//  Right drag: orbit   Wheel: zoom   Middle drag / Shift+wheel: move up and down
//  Left click: place / pick up   Right click: select   Esc: drop the held part
//  X / Shift+X: symmetry   R: rotate the held part   Delete: delete
//  Ctrl+Z / Ctrl+Y: undo / redo
UCLASS()
class PLANETSIM_API AHangarPawn : public APawn
{
	GENERATED_BODY()

public:
	AHangarPawn();

	void SetDirector(AHangarDirector* InDirector) { Director = InDirector; }
	virtual void Tick(float DeltaSeconds) override;

	// Dev aid: where the camera stands (degrees, metres; Up: the pivot over its usual place).
	UFUNCTION(Exec)
	void PsHangarLook(float Yaw, float Pitch, float Distance, float Up);

private:
	void HandleInput(class APlayerController* Controller);
	void PlaceCamera();

	UPROPERTY(VisibleAnywhere, Category = "Hangar")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY()
	TObjectPtr<AHangarDirector> Director;

	float YawDeg = -60.0f;  // camera on the -y side, looking past the craft at the service towers
	float PitchDeg = 12.0f;
	float DistanceMeters = 90.0f;
	float PivotOffsetMeters = 0.0f;
	float RightDragPixels = 0.0f;
};
