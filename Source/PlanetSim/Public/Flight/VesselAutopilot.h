#pragma once

#include "CoreMinimal.h"

class AUniverseDirector;
class AVessel;

// Something that flies a vessel for a while (ascent guidance, a maneuver burn).
// The vessel ticks it before its own control and engine update each frame.
class PLANETSIM_API IVesselAutopilot
{
public:
	virtual ~IVesselAutopilot() = default;

	// Steers the vessel for one frame. Returns false once finished.
	virtual bool Tick(AVessel& Vessel, AUniverseDirector& Director, float DeltaSeconds) = 0;
	virtual bool IsComplete() const = 0;
	virtual const FString& GetStatus() const = 0;
};
