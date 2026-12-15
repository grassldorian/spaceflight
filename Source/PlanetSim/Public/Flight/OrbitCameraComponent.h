#pragma once

#include "Camera/CameraComponent.h"
#include "CoreMinimal.h"

#include "OrbitCameraComponent.generated.h"

class AUniverseDirector;
class AVessel;

// How a plane is looked at; everything else always has the free camera.
enum class EFlightView : uint8
{
	Behind,   // follows it, horizon level
	Cockpit,
	Free,     // circles it
	Count
};

// The pilot's head in a cockpit, in craft space (m; +z the nose, +x the belly, +y left): the seat's push moves it
// against the push (down into the seat under load, back as the jet pushes), and the neck lets it lag and bob.
struct PLANETSIM_API FHeadMotion
{
	// Push: m/s^2 the seat gives the pilot (no gravity in it): 1 g towards the canopy when standing still.
	void Step(const FVector& Push, double Dt);
	void Kick(const FVector& Velocity) { Speed += Velocity; }  // m/s, a jolt
	void Reset() { Offset = Speed = FVector::ZeroVector; }

	FVector Offset = FVector::ZeroVector;  // m from where the eye is at rest
	FVector Speed = FVector::ZeroVector;   // m/s
};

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
	void SetView(EFlightView To);
	void NextView() { SetView(static_cast<EFlightView>((static_cast<int32>(View) + 1) % static_cast<int32>(EFlightView::Count))); }
	EFlightView GetView() const { return View; }
	// Looking round from behind a plane or its cockpit: degrees to the right and up (a hat switch); comes back by itself.
	void SetLook(float YawDegrees, float PitchDegrees) { HatLook = FVector2D(YawDegrees, PitchDegrees); }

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

	// From behind a plane.
	UPROPERTY(EditAnywhere, Category = "Camera")
	float ChaseDistance = 22.0f;

private:
	void FollowPlane(const AVessel& Vessel, float DeltaTime);
	EFlightView View = EFlightView::Free;
	FVector ChaseWay = FVector::ZeroVector, ChaseUp = FVector::UpVector;  // world; no length: start afresh
	FVector2D MouseLook = FVector2D::ZeroVector, HatLook = FVector2D::ZeroVector, Look = FVector2D::ZeroVector;  // deg
	float LookedAgo = 10.0f;    // s since the mouse last turned it
	float CockpitZoom = 1.0f;
	FHeadMotion Head;
	double Rolled = 0.0;  // m the wheels have rolled, for the runway's joints
	TWeakObjectPtr<AUniverseDirector> Director;
	float ShakeAmount = 0.0f;
};
