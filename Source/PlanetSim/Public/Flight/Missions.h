#pragma once

#include "CoreMinimal.h"

class AUniverseDirector;

// A flight that starts somewhere worth being (?mission=<id>).
struct FMission
{
	const TCHAR* Id;
	const TCHAR* Title;
	const TCHAR* Place;    // over the title
	const TCHAR* Brief;
	const TCHAR* Steps;    // how it is flown, a line each
	const TCHAR* Craft;
	const TCHAR* Picture;  // in Data/UI/Pictures
};

namespace PlanetSimMissions
{
	PLANETSIM_API TConstArrayView<FMission> All();
	PLANETSIM_API const FMission* Find(const FString& Id);
	// Sets the clock, the craft and the place, and says what to do first.
	PLANETSIM_API bool Start(const FMission& Mission, AUniverseDirector& Director);
}
