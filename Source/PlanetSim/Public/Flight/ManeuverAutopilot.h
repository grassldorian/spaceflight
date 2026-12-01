#pragma once

#include "CoreMinimal.h"

#include "Astro/Vec3d.h"
#include "Flight/VesselAutopilot.h"

// Flies the vessel's first maneuver node: points along the burn vector, starts
// half the estimated burn time before the node, throttles down near the end and
// stops when the node's delta-v has been delivered. Delivered delta-v is the
// integral of thrust / mass (gravity doesn't count), so a long burn delivers the
// node's magnitude along a fixed inertial direction. Stages when the lit engines
// run dry. Removes the node when done.
class PLANETSIM_API FManeuverAutopilot : public IVesselAutopilot
{
public:
	virtual bool Tick(AVessel& Vessel, AUniverseDirector& Director, float DeltaSeconds) override;
	virtual bool IsComplete() const override { return Phase == EPhase::Done; }
	virtual const FString& GetStatus() const override { return Status; }

	bool IsBurning() const { return Phase == EPhase::Burn; }
	// Delta-v still to deliver, m/s (body-centred inertial axes).
	const astro::Vec3d& GetRemaining() const { return Remaining; }
	double GetBurnStartTime() const { return NodeUt - 0.5 * BurnDuration; }
	double GetBurnDuration() const { return BurnDuration; }

private:
	void Finish(AVessel& Vessel, const FString& Message, bool bRemoveNode);

	enum class EPhase : uint8 { Start, Orient, Burn, Done };
	EPhase Phase = EPhase::Start;
	double NodeUt = 0.0;
	double BurnDuration = 0.0;
	astro::Vec3d BurnVector;
	astro::Vec3d Remaining;
	astro::Vec3d LockedDirection;
	bool bDirectionLocked = false;
	float StageCooldown = 0.0f;
	FString Status = TEXT("Maneuver");
};
