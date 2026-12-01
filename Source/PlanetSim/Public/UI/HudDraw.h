// Small Canvas drawing helpers shared by the flight HUD, the navball and the map
// overlay. Everything is in screen pixels.
#pragma once

#include "CoreMinimal.h"

class UCanvas;
class UFont;

namespace PlanetSimHud
{
	PLANETSIM_API void Line(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness = 1.0f);
	PLANETSIM_API void Circle(UCanvas* Canvas, const FVector2D& Centre, float Radius, const FLinearColor& Color, float Thickness = 1.0f,
		int32 Segments = 20);
	PLANETSIM_API void FillRect(UCanvas* Canvas, const FVector2D& Position, const FVector2D& Size, const FLinearColor& Color);
	PLANETSIM_API void OutlineRect(UCanvas* Canvas, const FVector2D& Position, const FVector2D& Size, const FLinearColor& Color,
		float Thickness = 1.0f);
	// Font for a UI scale: small below 1.3, medium above.
	PLANETSIM_API UFont* Font(bool bLarge = false);
	PLANETSIM_API FVector2D TextSize(UCanvas* Canvas, const FString& Text, float Scale, bool bLarge = false);
	// Draws text with a soft shadow. Alignment: 0 left, 0.5 centre, 1 right (of Position.X).
	PLANETSIM_API void Text(UCanvas* Canvas, const FString& Text, const FVector2D& Position, const FLinearColor& Color, float Scale,
		float Alignment = 0.0f, bool bLarge = false);

	PLANETSIM_API FString FormatDistance(double Meters);
	PLANETSIM_API FString FormatAltitude(double Meters);
	PLANETSIM_API FString FormatDuration(double Seconds);
	PLANETSIM_API FString FormatSpeed(double MetersPerSecond);
}
