// The navball: an attitude sphere seen from behind the vessel, looking along the
// nose. The ball shows the local horizon (blue sky above, brown ground below)
// with a pitch ladder and headings; the fixed centre mark is the nose. Markers
// show prograde/retrograde, normal, radial, the next maneuver and the target.
//
// Screen mapping: for a world direction d, right = d . vessel +Y, up = d . vessel
// -X, and d is on the visible face when d . nose > 0. W/S pitch the nose down/up
// the ball, A/D yaw it left/right. On the pad the craft's +X faces east (see
// AUniverseDirector::SpawnVesselOnPad): the ball is all sky with west at the top,
// W tips the nose over to the east, and during the gravity turn the horizon is
// level with heading 90 ahead.
//
// What is printed on the ball stays where it is on the sky, so it moves with the
// attitude alone, and directions that aren't known well enough to point at (the
// velocity of a craft standing still, the heading of a nose straight up) aren't
// shown as if they were: see VelocityOpacity and NoseAngles.
#pragma once

#include "CoreMinimal.h"

#include "Universe/UniverseDirector.h"

class FHudPaint;

namespace PlanetSimNavball
{
	struct FInput
	{
		FVector2D Centre = FVector2D::ZeroVector;  // HUD units
		float Radius = 104.0f;
		FQuat Attitude = FQuat::Identity;  // vessel rotation (world)
		FNavVectors Nav;
	};

	enum class EMarker : uint8 { Prograde, Retrograde, Normal, AntiNormal, RadialOut, RadialIn, Maneuver, Target, AntiTarget, Nose };

	// Heading (0 = north, 90 = east) and pitch of the nose, degrees. Within a degree of straight up or
	// down, where the least sway swings the heading right round, it turns into the way W tips the craft.
	PLANETSIM_API void NoseAngles(const FInput& Input, double& OutHeading, double& OutPitch);

	// How plainly the velocity markers show: not at all while the craft stands still in the speed mode,
	// when what is left of its velocity is the solver's noise and points anywhere.
	PLANETSIM_API float VelocityOpacity(const FNavVectors& Nav);

	// Takes the layers from Layer to Layer + Layers - 1.
	constexpr int32 Layers = 8;
	PLANETSIM_API void Draw(FHudPaint& Paint, int32 Layer, const FInput& Input);

	// The sign of one direction, as on the ball.
	PLANETSIM_API void DrawMarker(FHudPaint& Paint, int32 Layer, EMarker Kind, const FVector2D& Centre, float Radius, const FLinearColor& Color, float Thickness);
	PLANETSIM_API FLinearColor MarkerColor(EMarker Kind);
}
