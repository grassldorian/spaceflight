// The head-up display in a plane's cockpit: what its projector puts in the leaning glass ahead of the pilot.
// Focused far away, its lines lie on the world outside: the horizon on the horizon, the ring with wings
// where the plane is going. It shows only through the glass, and moves with nothing but the plane.
#pragma once

#include "CoreMinimal.h"

class AUniverseDirector;
class AVessel;
class FHudPaint;

namespace PlanetSimCockpitHud
{
	// Draws it when the glass is in view. Project: a place in the world to the screen, in HUD units (false
	// behind the camera); Camera: where it looks from (world).
	PLANETSIM_API void Draw(FHudPaint& Paint, int32 Layer, AUniverseDirector& Director, const AVessel& Vessel, const FVector& Camera, double Time,
		TFunctionRef<bool(const FVector&, FVector2D&)> Project);

	// Keeps the piece of A-B that lies inside a convex outline (either way round); false if none does.
	PLANETSIM_API bool Clip(const TArray<FVector2D>& Outline, FVector2D& A, FVector2D& B);
	// How far inside the outline a point is (negative: outside).
	PLANETSIM_API double Inside(const TArray<FVector2D>& Outline, const FVector2D& Point);
}
