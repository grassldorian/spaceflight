#pragma once

#include "CoreMinimal.h"

class FSceneInterface;
class UTexture;

// The clouds near the camera: our own pass, drawn after the sky and before anything translucent
// (docs/CLOUDS.md; the shaders are Shaders/Private/CloudGrid.usf). It keeps the clouds round the
// camera in boxes of cells, makes those anew a little each frame, and traces one ray for every
// pixel or two through them. From high up it reads maps of the same clouds seen from above instead.
// Nothing in it is random, so a still view stands still.
namespace PlanetSimClouds
{
	// What the game says about them every frame.
	struct FFrame
	{
		const FSceneInterface* Scene = nullptr;  // the world they belong to
		// The planet, in the world (cm), and the clouds' frame there: the body's axes (right-handed,
		// z to the north pole) turned eastwards by how far the wind has carried the clouds.
		FVector Centre = FVector::ZeroVector;
		FVector AxisX = FVector::XAxisVector, AxisY = FVector::YAxisVector, AxisZ = FVector::ZAxisVector;
		double Carried = 0.0;  // that turn, radians
		double RadiusKm = 1274.2;
		// What lights them: the Sun, or at night the Moon (Moonlight: how bright, 0 for the Sun).
		FVector ToLight = FVector::UpVector;
		float Moonlight = 0.0f;
		// The Moon itself, and how bright it is where it is night: from orbit both lights are in view.
		FVector ToMoon = FVector::UpVector;
		float MoonBright = 0.0f;
		// Lightning: where (in the clouds' frame, km) and how bright.
		FVector4f Flashes[2] = {FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0)};
		// The hurricane nearby: the body-fixed direction to its eye times how far it reaches (km), and the eye's radius.
		FVector4f Cyclone = FVector4f(0, 0, 0, 0);
		float Share = 1.0f;  // how much of them to show
		int32 WeatherMaps = 0;  // changes when the maps do
		double WeatherTime = 0.0;  // that they are for, s
		const UTexture* WeatherA = nullptr;
		const UTexture* WeatherB = nullptr;
		const UTexture* Shape = nullptr;    // T_CloudShape
		const UTexture* Billows = nullptr;  // T_CloudBillows
		const UTexture* Feathers = nullptr;  // T_CloudFeathers
		// Their shadows for the Sun's light function (Shaders/Public/CloudShade.ush): render targets that can be written
		// by compute shaders, ShadeSize across (RGBA16F) and 4 x 4 (RGBA32F).
		const UTexture* Shade = nullptr;
		const UTexture* ShadeFrames = nullptr;
		// How much of the screen they cover (R16F, writable by compute shaders), black while there are none.
		const UTexture* Cover = nullptr;
		// The preset's.
		float RaysPerPixel = 0.5f;  // across, and down
		int32 Work = 3;             // pieces of a box made per frame (a box has about 150)
	};

	constexpr int32 ShadeSize = 1024;
	// From here up (km) maps of the clouds seen from above take over, from the horizon inwards; wholly so from the second height on.
	constexpr double MapsFromKm = 10.0, MapsOnlyKm = 34.0;

	// How much of one level of the shadow map to show. A level that is merely redrawn stays; it fades
	// where its box has gone to another place, or where nobody redraws it and the Sun has moved on.
	struct FShadowFade
	{
		bool bDrawn = false;
		float Share = 0.0f;

		// bFollowed: its box is made and follows the camera; bElsewhere: that box has left the place the map is of;
		// SunMoved: radians since the map was drawn. Whether the share has settled.
		bool Advance(bool bFollowed, bool bElsewhere, double SunMoved, double Seconds)
		{
			const bool bFits = bDrawn && !bElsewhere && (bFollowed || SunMoved < 0.035);
			const float Wanted = bFits ? 1.0f : 0.0f;
			Share = FMath::FInterpConstantTo(Share, Wanted, static_cast<float>(FMath::Clamp(Seconds, 0.0, 0.1)), 2.5f);
			return Share == Wanted;
		}
		bool CanDraw(bool bElsewhere) const { return !bElsewhere || Share <= 0.0f; }
	};

	// Game thread.
	PLANETSIMSHADERS_API void Show(const FFrame& Frame);
	PLANETSIMSHADERS_API void Hide();
	// Every box round the camera is made, and their shadows are drawn: a still view won't change any more.
	PLANETSIMSHADERS_API bool IsReady();
	// The shadow map is theirs (and not from before they were put away). It stays so while its levels are redrawn.
	PLANETSIMSHADERS_API bool AreShadowsDrawn();
	// For logs: what the boxes are doing.
	PLANETSIMSHADERS_API FString Describe();
}
