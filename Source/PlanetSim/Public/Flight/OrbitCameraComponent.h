#pragma once

#include "Camera/CameraComponent.h"
#include "CoreMinimal.h"

#include "OrbitCameraComponent.generated.h"

class AUniverseDirector;

// Chase camera that orbits its owner and keeps the horizon level: "up" is away
// from the reference body's centre, not world Z. Ticks after the director's
// post-physics work so it sees the final, re-centred positions.
UCLASS()
class PLANETSIM_API UOrbitCameraComponent : public UCameraComponent
{
	GENERATED_BODY()

public:
	UOrbitCameraComponent();

	void SetDirector(AUniverseDirector* InDirector);
	void AddYawPitch(float DeltaYawDeg, float DeltaPitchDeg);
	void Zoom(float Factor);
	// Buffeting, 0 (none) .. ~1.5 (violent); the vessel's effects set it every frame.
	void SetShake(float Amount) { ShakeAmount = Amount; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditAnywhere, Category = "Camera")
	float YawDeg = 30.0f;

	UPROPERTY(EditAnywhere, Category = "Camera")
	float PitchDeg = 12.0f;

	// Distance from the target, metres.
	UPROPERTY(EditAnywhere, Category = "Camera")
	float DistanceMeters = 25.0f;

	// Moves the point the camera circles along the vessel's axis (m, + towards the nose).
	UPROPERTY(EditAnywhere, Category = "Camera")
	float FocusOffsetMeters = 0.0f;

private:
	TWeakObjectPtr<AUniverseDirector> Director;
	float ShakeAmount = 0.0f;
};
