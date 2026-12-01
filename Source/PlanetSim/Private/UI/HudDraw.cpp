#include "UI/HudDraw.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"

void PlanetSimHud::Line(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness)
{
	FCanvasLineItem Item(A, B);
	Item.SetColor(Color);
	Item.LineThickness = Thickness;
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void PlanetSimHud::Circle(UCanvas* Canvas, const FVector2D& Centre, float Radius, const FLinearColor& Color, float Thickness, int32 Segments)
{
	FVector2D Previous = Centre + FVector2D(Radius, 0.0);
	for (int32 Index = 1; Index <= Segments; ++Index)
	{
		const double Angle = 2.0 * UE_DOUBLE_PI * Index / Segments;
		const FVector2D Point = Centre + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
		Line(Canvas, Previous, Point, Color, Thickness);
		Previous = Point;
	}
}

void PlanetSimHud::FillRect(UCanvas* Canvas, const FVector2D& Position, const FVector2D& Size, const FLinearColor& Color)
{
	FCanvasTileItem Item(Position, GWhiteTexture, Size, Color);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void PlanetSimHud::OutlineRect(UCanvas* Canvas, const FVector2D& Position, const FVector2D& Size, const FLinearColor& Color, float Thickness)
{
	const FVector2D A = Position;
	const FVector2D B = Position + FVector2D(Size.X, 0.0);
	const FVector2D C = Position + Size;
	const FVector2D D = Position + FVector2D(0.0, Size.Y);
	Line(Canvas, A, B, Color, Thickness);
	Line(Canvas, B, C, Color, Thickness);
	Line(Canvas, C, D, Color, Thickness);
	Line(Canvas, D, A, Color, Thickness);
}

UFont* PlanetSimHud::Font(bool bLarge)
{
	return bLarge ? GEngine->GetLargeFont() : GEngine->GetSmallFont();
}

FVector2D PlanetSimHud::TextSize(UCanvas* Canvas, const FString& InText, float Scale, bool bLarge)
{
	float Width = 0.0f, Height = 0.0f;
	Canvas->TextSize(Font(bLarge), InText, Width, Height, Scale, Scale);
	return FVector2D(Width, Height);
}

void PlanetSimHud::Text(UCanvas* Canvas, const FString& InText, const FVector2D& Position, const FLinearColor& Color, float Scale, float Alignment,
	bool bLarge)
{
	FVector2D Where = Position;
	if (Alignment != 0.0f)
	{
		Where.X -= TextSize(Canvas, InText, Scale, bLarge).X * Alignment;
	}
	FCanvasTextItem Item(Where, FText::FromString(InText), Font(bLarge), Color);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor(0.0f, 0.0f, 0.0f, 0.8f), FVector2D(1.0, 1.0));
	Canvas->DrawItem(Item);
}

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

FString PlanetSimHud::FormatAltitude(double Meters)
{
	return FormatDistance(Meters);
}

FString PlanetSimHud::FormatDuration(double Seconds)
{
	if (!FMath::IsFinite(Seconds))
	{
		return TEXT("-");
	}
	const bool bNegative = Seconds < 0.0;
	const int64 Total = static_cast<int64>(FMath::Abs(Seconds));
	const int64 Days = Total / 86400;
	const FString Body = Days > 0 ? FString::Printf(TEXT("%lldd %02lld:%02lld:%02lld"), Days, (Total / 3600) % 24, (Total / 60) % 60, Total % 60)
								  : FString::Printf(TEXT("%02lld:%02lld:%02lld"), Total / 3600, (Total / 60) % 60, Total % 60);
	return bNegative ? TEXT("-") + Body : Body;
}

FString PlanetSimHud::FormatSpeed(double MetersPerSecond)
{
	return FMath::Abs(MetersPerSecond) < 10000.0 ? FString::Printf(TEXT("%.1f m/s"), MetersPerSecond)
												 : FString::Printf(TEXT("%.2f km/s"), MetersPerSecond / 1000.0);
}
