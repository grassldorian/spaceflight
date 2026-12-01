#pragma once

#include "CoreMinimal.h"

#include "Astro/SolarSystem.h"

#include "PlanetSimTypes.generated.h"

// Blueprint-visible mirror of astro::BodyId (same order).
UENUM(BlueprintType)
enum class EPlanetSimBody : uint8
{
	Sun,
	Mercury,
	Venus,
	Earth,
	Moon,
	Mars,
	Jupiter,
	Saturn,
	Uranus,
	Neptune,
};

namespace PlanetSim
{
	inline astro::BodyId ToAstroBody(EPlanetSimBody Body) { return static_cast<astro::BodyId>(Body); }
	inline EPlanetSimBody ToUnrealBody(astro::BodyId Body) { return static_cast<EPlanetSimBody>(Body); }
}
