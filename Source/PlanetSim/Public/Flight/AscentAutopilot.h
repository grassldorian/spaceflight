#pragma once

#include "CoreMinimal.h"

#include "Flight/VesselAutopilot.h"

class AUniverseDirector;
class AVessel;

// Simple vacuum ascent guidance (no drag until Phase 5): vertical climb, a
// gravity turn eastwards until apoapsis reaches the target, then a continuous
// insertion burn that holds altitude near the target while raising periapsis.
// Stages automatically when the lit engines run dry.
class PLANETSIM_API FAscentAutopilot : public IVesselAutopilot
{
public:
	explicit FAscentAutopilot(double InTargetAltitude) : TargetAltitude(InTargetAltitude) {}

	// Steers the vessel for one frame. Returns false once finished.
	virtual bool Tick(AVessel& Vessel, AUniverseDirector& Director, float DeltaSeconds) override;

	virtual bool IsComplete() const override { return Phase == EPhase::Done; }
	virtual const FString& GetStatus() const override { return Status; }
	double GetTargetAltitude() const { return TargetAltitude; }

private:
	enum class EPhase : uint8 { Liftoff, GravityTurn, Insertion, Done };

	double TargetAltitude;
	EPhase Phase = EPhase::Liftoff;
	float StageCooldown = 0.0f;
	FString Status = TEXT("Liftoff");
};
