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
#pragma once

#include "CoreMinimal.h"

#include "Universe/UniverseDirector.h"

class UCanvas;

namespace PlanetSimNavball
{
	struct FInput
	{
		FVector2D Centre = FVector2D::ZeroVector;
		float Radius = 120.0f;
		float Scale = 1.0f;     // UI scale for line widths and labels
		FQuat Attitude = FQuat::Identity;  // vessel rotation (world)
		FNavVectors Nav;
	};

	// Heading (0 = north, 90 = east) and pitch of the nose, degrees.
	PLANETSIM_API void NoseAngles(const FInput& Input, double& OutHeading, double& OutPitch);

	PLANETSIM_API void Draw(UCanvas* Canvas, const FInput& Input);
}
