#include "UI/HudDraw.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"

#include "Astro/Constants.h"
#include "UI/MenuWidgets.h"

namespace HudDrawPrivate
{
	TSharedRef<FSlateFontMeasure> Measure()
	{
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	}
}

// --- FHudPaint --------------------------------------------------------------------------

void FHudPaint::Begin(float InScale, const FVector2D& InSize)
{
	Clear();
	Scale = FMath::Max(InScale, 0.01f);
	Size = InSize;
	Frame = GFrameCounter;
}

void FHudPaint::Clear()
{
	Boxes.Reset();
	LineItems.Reset();
	Meshes.Reset();
	Texts.Reset();
	Frame = 0;
}

void FHudPaint::Box(int32 Layer, const FVector2D& At, const FVector2D& BoxSize, const FLinearColor& Color)
{
	Boxes.Add({Layer, FVector2f(At), FVector2f(BoxSize), Color, PlanetSimUi::White()});
}

void FHudPaint::Brush(int32 Layer, const FVector2D& At, const FVector2D& BoxSize, const FSlateBrush* InBrush)
{
	if (InBrush)
	{
		Boxes.Add({Layer, FVector2f(At), FVector2f(BoxSize), InBrush->TintColor.GetSpecifiedColor(), InBrush});
	}
}

void FHudPaint::Spot(int32 Layer, const FVector2D& Centre, float Radius, const FLinearColor& Color)
{
	static const FSlateRoundedBoxBrush Round(FLinearColor::White);  // corners of half its height
	Boxes.Add({Layer, FVector2f(Centre) - FVector2f(Radius), FVector2f(2.0f * Radius), Color, &Round});
}

void FHudPaint::Line(int32 Layer, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness)
{
	LineItems.Add({Layer, Thickness, {FVector2f(A), FVector2f(B)}, {Color}});
}

void FHudPaint::Lines(int32 Layer, TArray<FVector2f> Points, const FLinearColor& Color, float Thickness)
{
	if (Points.Num() > 1)
	{
		LineItems.Add({Layer, Thickness, MoveTemp(Points), {Color}});
	}
}

void FHudPaint::Lines(int32 Layer, TArray<FVector2f> Points, TArray<FLinearColor> Colors, float Thickness)
{
	if (Points.Num() > 1 && ensure(Points.Num() == Colors.Num()))
	{
		LineItems.Add({Layer, Thickness, MoveTemp(Points), MoveTemp(Colors)});
	}
}

void FHudPaint::Circle(int32 Layer, const FVector2D& Centre, float Radius, const FLinearColor& Color, float Thickness)
{
	Arc(Layer, Centre, Radius, 0.0, 360.0, Color, Thickness);
}

void FHudPaint::Arc(int32 Layer, const FVector2D& Centre, float Radius, double From, double To, const FLinearColor& Color, float Thickness)
{
	// Straight pieces that stay within a tenth of a pixel of the curve.
	const double Piece = 2.0 * FMath::Acos(1.0 - FMath::Min(0.1 / FMath::Max(Radius * Scale, 1.0f), 0.5));
	const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FMath::DegreesToRadians(FMath::Abs(To - From)) / Piece), 2, 128);
	TArray<FVector2f> Points;
	Points.Reserve(Steps + 1);
	for (int32 Index = 0; Index <= Steps; ++Index)
	{
		const double Angle = FMath::DegreesToRadians(From + (To - From) * Index / Steps);
		Points.Add(FVector2f(Centre + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius));
	}
	Lines(Layer, MoveTemp(Points), Color, Thickness);
}

void FHudPaint::Mesh(int32 Layer, TArray<FVector2f> Points, TArray<FLinearColor> Colors, TArray<SlateIndex> Indices)
{
	if (Indices.Num() > 2 && ensure(Points.Num() == Colors.Num()))
	{
		Meshes.Add({Layer, MoveTemp(Points), MoveTemp(Colors), MoveTemp(Indices)});
	}
}

float FHudPaint::Width(const FString& String, const FSlateFontInfo& Font) const
{
	return HudDrawPrivate::Measure()->Measure(String, Font, Scale).X / Scale;
}

float FHudPaint::Text(int32 Layer, const FString& String, const FVector2D& At, const FSlateFontInfo& Font, const FLinearColor& Color, double Share)
{
	if (String.IsEmpty())
	{
		return 0.0f;
	}
	const TSharedRef<FSlateFontMeasure> Measure = HudDrawPrivate::Measure();
	const FVector2f Pixels(Measure->Measure(String, Font, Scale));
	// The box of a text reaches below the line its letters stand on (the baseline is measured up from the box's bottom, as a negative number).
	const double Above = Pixels.Y + Measure->GetBaseline(Font, Scale);
	// Whole pixels keep the letters sharp.
	const FVector2f Corner(FMath::RoundToFloat(At.X * Scale - Share * Pixels.X), FMath::RoundToFloat(At.Y * Scale - Above));
	Texts.Add({Layer, Corner / Scale, Pixels / Scale, String, Font, Color});
	return Pixels.X / Scale;
}

FString FHudPaint::Fit(const FString& String, const FSlateFontInfo& Font, float MaxWidth) const
{
	FString Short = String;
	while (Short.Len() > 1 && Width(Short, Font) > MaxWidth)
	{
		const int32 Letters = Short.EndsWith(TEXT("\u2026")) ? Short.Len() - 2 : Short.Len() - 1;
		Short = Short.Left(FMath::Max(Letters, 0)).TrimEnd() + TEXT("\u2026");
	}
	return Short;
}

void FHudPaint::Paint(const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer) const
{
	// Units to pixels, whatever scale the widget itself has.
	const float Own = FMath::Max(Geometry.GetAccumulatedLayoutTransform().GetScale(), 0.01f);
	const FGeometry Units = Geometry.MakeChild(FVector2f(Size), FSlateLayoutTransform(Scale / Own));
	for (const FBoxItem& Item : Boxes)
	{
		FSlateDrawElement::MakeBox(Out, Layer + Item.Layer, Units.ToPaintGeometry(Item.Size, FSlateLayoutTransform(Item.At)), Item.Brush, ESlateDrawEffect::None, Item.Color);
	}
	if (Meshes.Num() > 0)
	{
		const FSlateResourceHandle White = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*PlanetSimUi::White());
		const FSlateRenderTransform& ToScreen = Units.GetAccumulatedRenderTransform();
		for (const FMeshItem& Item : Meshes)
		{
			TArray<FSlateVertex> Vertices;
			Vertices.Reserve(Item.Points.Num());
			for (int32 Index = 0; Index < Item.Points.Num(); ++Index)
			{
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToScreen, Item.Points[Index], FVector2f::ZeroVector, Item.Colors[Index].ToFColor(true)));
			}
			FSlateDrawElement::MakeCustomVerts(Out, Layer + Item.Layer, White, Vertices, Item.Indices, nullptr, 0, 0);
		}
	}
	const FPaintGeometry All = Units.ToPaintGeometry();
	for (const FLineItem& Item : LineItems)
	{
		// (Slate takes the thickness of lines in pixels.)
		if (Item.Colors.Num() == 1)
		{
			FSlateDrawElement::MakeLines(Out, Layer + Item.Layer, All, Item.Points, ESlateDrawEffect::None, Item.Colors[0], true, Item.Thickness * Scale);
		}
		else
		{
			FSlateDrawElement::MakeLines(Out, Layer + Item.Layer, All, Item.Points, Item.Colors, ESlateDrawEffect::None, FLinearColor::White, true, Item.Thickness * Scale);
		}
	}
	for (const FTextItem& Item : Texts)
	{
		FSlateDrawElement::MakeText(Out, Layer + Item.Layer, Units.ToPaintGeometry(Item.Size, FSlateLayoutTransform(Item.At)), Item.String, Item.Font, ESlateDrawEffect::None,
			Item.Color);
	}
}

// --- SHudLayer --------------------------------------------------------------------------

void SHudLayer::Construct(const FArguments& InArgs)
{
	SetVisibility(EVisibility::HitTestInvisible);  // the HUD reads the mouse itself
	SetCanTick(false);
	ForceVolatile(true);
}

int32 SHudLayer::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	constexpr int32 Layers = 64;
	if (Paint.GetFrame() + 1 >= GFrameCounter && Paint.GetFrame() > 0)
	{
		Paint.Paint(Geometry, Out, Layer);
	}
	return Layer + Layers;
}

// --- Figures ----------------------------------------------------------------------------

FString PlanetSimHud::FormatDistance(double Meters)
{
	if (!FMath::IsFinite(Meters))
	{
		return TEXT("-");
	}
	const double Abs = FMath::Abs(Meters);
	if (Abs < 10000.0)
	{
		return FString::Printf(TEXT("%.0f m"), Meters);
	}
	if (Abs < 1.0e6)
	{
		return FString::Printf(TEXT("%.1f km"), Meters / 1000.0);
	}
	return FString::Printf(TEXT("%s km"), *FText::AsNumber(FMath::RoundToInt64(Meters / 1000.0)).ToString());
}

FString PlanetSimHud::FormatDuration(double Seconds)
{
	if (!FMath::IsFinite(Seconds))
	{
		return TEXT("-");
	}
	const bool bNegative = Seconds < 0.0;
	// Days of the calendar (10 h 44 min), then hours, minutes and seconds of a stopwatch.
	const double Days = FMath::FloorToDouble(FMath::Abs(Seconds) / astro::kSecondsPerDay);
	const int64 Total = static_cast<int64>(FMath::Abs(Seconds) - Days * astro::kSecondsPerDay);
	const FString Body = Days > 0.0 ? FString::Printf(TEXT("%.0fd %02lld:%02lld:%02lld"), Days, Total / 3600, (Total / 60) % 60, Total % 60)
								  : FString::Printf(TEXT("%02lld:%02lld:%02lld"), Total / 3600, (Total / 60) % 60, Total % 60);
	return bNegative ? TEXT("-") + Body : Body;
}

FString PlanetSimHud::FormatSpeed(double MetersPerSecond)
{
	return FMath::Abs(MetersPerSecond) < 10000.0 ? FString::Printf(TEXT("%.1f m/s"), MetersPerSecond)
												 : FString::Printf(TEXT("%.2f km/s"), MetersPerSecond / 1000.0);
}

void PlanetSimHud::SplitUnit(const FString& Text, FString& OutFigure, FString& OutUnit)
{
	if (!Text.Split(TEXT(" "), &OutFigure, &OutUnit, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		OutFigure = Text;
		OutUnit.Reset();
	}
}
