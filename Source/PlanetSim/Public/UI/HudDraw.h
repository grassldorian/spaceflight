// What the flight HUD, the nav ball and the map overlay draw with: a list of boxes, lines, meshes and
// texts for one frame, filled while the HUD is laid out and painted by Slate with the menus' fonts.
// Everything is in HUD units: a screen 1080 high has 1080 of them at interface size 100%.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/RenderingCommon.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

struct FSlateBrush;

class PLANETSIM_API FHudPaint
{
public:
	// Starts a frame. Scale: pixels in a unit. Size: the screen, in units.
	void Begin(float InScale, const FVector2D& InSize);
	void Clear();

	// Higher layers are drawn over lower ones; within a layer boxes come first, then meshes, lines and texts.
	void Box(int32 Layer, const FVector2D& At, const FVector2D& Size, const FLinearColor& Color);
	void Brush(int32 Layer, const FVector2D& At, const FVector2D& Size, const FSlateBrush* Brush);
	void Line(int32 Layer, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness = 1.5f);
	void Lines(int32 Layer, TArray<FVector2f> Points, const FLinearColor& Color, float Thickness = 1.5f);
	void Lines(int32 Layer, TArray<FVector2f> Points, TArray<FLinearColor> Colors, float Thickness = 1.5f);
	void Spot(int32 Layer, const FVector2D& Centre, float Radius, const FLinearColor& Color);
	void Circle(int32 Layer, const FVector2D& Centre, float Radius, const FLinearColor& Color, float Thickness = 1.5f);
	// Part of a circle; angles in degrees, clockwise from the right.
	void Arc(int32 Layer, const FVector2D& Centre, float Radius, double From, double To, const FLinearColor& Color, float Thickness);
	void Mesh(int32 Layer, TArray<FVector2f> Points, TArray<FLinearColor> Colors, TArray<SlateIndex> Indices);
	// At: on the line the letters stand on. Share: how much of the text lies left of it. Returns its width.
	float Text(int32 Layer, const FString& String, const FVector2D& At, const FSlateFontInfo& Font, const FLinearColor& Color, double Share = 0.0);
	float Width(const FString& String, const FSlateFontInfo& Font) const;
	// The text, shortened to fit.
	FString Fit(const FString& String, const FSlateFontInfo& Font, float Width) const;

	const FVector2D& GetSize() const { return Size; }
	float GetScale() const { return Scale; }
	uint64 GetFrame() const { return Frame; }
	// How many things are on the list (for tests).
	int32 Count() const { return Boxes.Num() + LineItems.Num() + Meshes.Num() + Texts.Num(); }
	void Paint(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer) const;

private:
	struct FBoxItem
	{
		int32 Layer;
		FVector2f At, Size;
		FLinearColor Color;
		const FSlateBrush* Brush;
	};
	struct FLineItem
	{
		int32 Layer;
		float Thickness;
		TArray<FVector2f> Points;
		TArray<FLinearColor> Colors;  // one for all, or one each
	};
	struct FMeshItem
	{
		int32 Layer;
		TArray<FVector2f> Points;
		TArray<FLinearColor> Colors;
		TArray<SlateIndex> Indices;
	};
	struct FTextItem
	{
		int32 Layer;
		FVector2f At, Size;
		FString String;
		FSlateFontInfo Font;
		FLinearColor Color;
	};
	TArray<FBoxItem> Boxes;
	TArray<FLineItem> LineItems;
	TArray<FMeshItem> Meshes;
	TArray<FTextItem> Texts;
	float Scale = 1.0f;
	FVector2D Size = FVector2D::ZeroVector;
	uint64 Frame = 0;
};

// Shows what the HUD drew this frame; nothing when it drew nothing (hidden, or a menu is open).
class PLANETSIM_API SHudLayer : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHudLayer) {} SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

	FHudPaint Paint;
};

namespace PlanetSimHud
{
	PLANETSIM_API FString FormatDistance(double Meters);
	PLANETSIM_API FString FormatDuration(double Seconds);
	PLANETSIM_API FString FormatSpeed(double MetersPerSecond);
	// "12.3 km" to "12.3" and "km".
	PLANETSIM_API void SplitUnit(const FString& Text, FString& OutFigure, FString& OutUnit);
}
