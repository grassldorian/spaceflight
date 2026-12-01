#include "UI/Navball.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"

#include "UI/HudDraw.h"

namespace NavballPrivate
{
	using namespace PlanetSimHud;

	constexpr double CellDeg = 6.0;

	struct FProjector
	{
		FVector Right;
		FVector Up;
		FVector Nose;
		FVector2D Centre;
		double Radius;

		// x right, y up (screen y grows down), z towards the front of the ball.
		FVector Local(const FVector& Direction) const
		{
			return FVector(FVector::DotProduct(Direction, Right), FVector::DotProduct(Direction, Up), FVector::DotProduct(Direction, Nose));
		}

		FVector2D Screen(const FVector& LocalDirection, bool bClampToRim) const
		{
			FVector2D Flat(LocalDirection.X, LocalDirection.Y);
			if (bClampToRim && LocalDirection.Z < 0.0)
			{
				Flat = Flat.GetSafeNormal();
			}
			return Centre + FVector2D(Flat.X, -Flat.Y) * Radius;
		}
	};

	FVector SkyDirection(const FNavVectors& Nav, double ElevationDeg, double HeadingDeg)
	{
		const double E = FMath::DegreesToRadians(ElevationDeg);
		const double H = FMath::DegreesToRadians(HeadingDeg);
		return (Nav.North * FMath::Cos(H) + Nav.East * FMath::Sin(H)) * FMath::Cos(E) + Nav.Up * FMath::Sin(E);
	}

	FProjector MakeProjector(const PlanetSimNavball::FInput& Input)
	{
		FProjector P;
		P.Right = Input.Attitude.GetRightVector();
		P.Up = -Input.Attitude.GetForwardVector();
		P.Nose = Input.Attitude.GetUpVector();
		P.Centre = Input.Centre;
		P.Radius = Input.Radius;
		return P;
	}

	// Polyline along the sky, drawn only on the front of the ball.
	void SkyLine(UCanvas* Canvas, const FProjector& P, const FNavVectors& Nav, bool bConstantElevation, double Fixed, const FLinearColor& Color,
		float Thickness)
	{
		constexpr int32 Steps = 72;
		bool bHavePrevious = false;
		FVector2D Previous;
		for (int32 Index = 0; Index <= Steps; ++Index)
		{
			const double Along = bConstantElevation ? 360.0 * Index / Steps : -90.0 + 180.0 * Index / Steps;
			const FVector Local = P.Local(bConstantElevation ? SkyDirection(Nav, Fixed, Along) : SkyDirection(Nav, Along, Fixed));
			if (Local.Z <= 0.0)
			{
				bHavePrevious = false;
				continue;
			}
			const FVector2D Point = P.Screen(Local, false);
			if (bHavePrevious)
			{
				// Fade lines towards the rim.
				Line(Canvas, Previous, Point, Color * FLinearColor(1.0f, 1.0f, 1.0f, static_cast<float>(FMath::Clamp(Local.Z * 3.0, 0.0, 1.0))), Thickness);
			}
			Previous = Point;
			bHavePrevious = true;
		}
	}

	enum class EMarker : uint8 { Prograde, Retrograde, Normal, AntiNormal, RadialOut, RadialIn, Maneuver, Target, AntiTarget };

	void DrawMarker(UCanvas* Canvas, const FProjector& P, const FVector& Direction, EMarker Kind, float Scale)
	{
		const FVector Local = P.Local(Direction);
		if (Local.Z <= 0.02)
		{
			return;
		}
		const FVector2D C = P.Screen(Local, false);
		const float R = 8.0f * Scale;
		const float T = 2.0f * Scale;
		const FLinearColor Yellow(1.0f, 0.85f, 0.15f);
		const FLinearColor Magenta(0.85f, 0.35f, 1.0f);
		const FLinearColor Cyan(0.3f, 0.9f, 1.0f);
		const FLinearColor Blue(0.25f, 0.55f, 1.0f);
		const FLinearColor Violet(1.0f, 0.3f, 0.75f);
		switch (Kind)
		{
		case EMarker::Prograde:
			Circle(Canvas, C, R, Yellow, T, 16);
			Line(Canvas, C + FVector2D(0, -R), C + FVector2D(0, -R * 1.8), Yellow, T);
			Line(Canvas, C + FVector2D(-R, 0), C + FVector2D(-R * 1.8, 0), Yellow, T);
			Line(Canvas, C + FVector2D(R, 0), C + FVector2D(R * 1.8, 0), Yellow, T);
			Circle(Canvas, C, 1.5f * Scale, Yellow, T, 6);
			break;
		case EMarker::Retrograde:
			Circle(Canvas, C, R, Yellow, T, 16);
			Line(Canvas, C + FVector2D(-R, -R) * 0.6, C + FVector2D(R, R) * 0.6, Yellow, T);
			Line(Canvas, C + FVector2D(-R, R) * 0.6, C + FVector2D(R, -R) * 0.6, Yellow, T);
			Line(Canvas, C + FVector2D(0, -R), C + FVector2D(0, -R * 1.8), Yellow, T);
			break;
		case EMarker::Normal:
		case EMarker::AntiNormal:
		{
			const float Sign = Kind == EMarker::Normal ? 1.0f : -1.0f;
			const FVector2D A = C + FVector2D(0, -R * 1.1f * Sign);
			const FVector2D B = C + FVector2D(-R, R * 0.7f * Sign);
			const FVector2D D = C + FVector2D(R, R * 0.7f * Sign);
			Line(Canvas, A, B, Magenta, T);
			Line(Canvas, B, D, Magenta, T);
			Line(Canvas, D, A, Magenta, T);
			if (Kind == EMarker::AntiNormal)
			{
				Circle(Canvas, C, 1.5f * Scale, Magenta, T, 6);
			}
			break;
		}
		case EMarker::RadialOut:
		case EMarker::RadialIn:
		{
			Circle(Canvas, C, R * 0.8f, Cyan, T, 16);
			const float Inner = Kind == EMarker::RadialOut ? R * 0.8f : R * 0.2f;
			const float Outer = Kind == EMarker::RadialOut ? R * 1.6f : R * 0.8f;
			for (int32 I = 0; I < 4; ++I)
			{
				const double Angle = UE_DOUBLE_PI * 0.25 + UE_DOUBLE_PI * 0.5 * I;
				const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
				Line(Canvas, C + Dir * Inner, C + Dir * Outer, Cyan, T);
			}
			break;
		}
		case EMarker::Maneuver:
			Circle(Canvas, C, R * 1.2f, Blue, T * 1.5f, 20);
			Circle(Canvas, C, R * 0.5f, Blue, T, 12);
			break;
		case EMarker::Target:
		case EMarker::AntiTarget:
			OutlineRect(Canvas, C - FVector2D(R, R), FVector2D(2 * R, 2 * R), Violet, T);
			if (Kind == EMarker::AntiTarget)
			{
				Line(Canvas, C - FVector2D(R, R), C + FVector2D(R, R), Violet, T);
				Line(Canvas, C + FVector2D(-R, R), C + FVector2D(R, -R), Violet, T);
			}
			else
			{
				Circle(Canvas, C, 1.5f * Scale, Violet, T, 6);
			}
			break;
		}
	}
}

void PlanetSimNavball::NoseAngles(const FInput& Input, double& OutHeading, double& OutPitch)
{
	const FVector Nose = Input.Attitude.GetUpVector();
	OutPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Nose, Input.Nav.Up), -1.0, 1.0)));
	OutHeading = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Nose, Input.Nav.East), FVector::DotProduct(Nose, Input.Nav.North)));
	if (OutHeading < 0.0)
	{
		OutHeading += 360.0;
	}
}

void PlanetSimNavball::Draw(UCanvas* Canvas, const FInput& Input)
{
	using namespace NavballPrivate;
	const FProjector P = MakeProjector(Input);
	const FNavVectors& Nav = Input.Nav;
	const float S = Input.Scale;

	// Backing disc, then the sphere as shaded quads (sky above the horizon, ground below).
	TArray<FCanvasUVTri> Triangles;
	Triangles.Reserve(2 * static_cast<int32>(180.0 / CellDeg) * static_cast<int32>(360.0 / CellDeg));
	const FLinearColor Sky(0.16f, 0.42f, 0.78f);
	const FLinearColor Ground(0.42f, 0.27f, 0.12f);
	for (double Elevation = -90.0; Elevation < 90.0 - 1e-6; Elevation += CellDeg)
	{
		for (double Heading = 0.0; Heading < 360.0 - 1e-6; Heading += CellDeg)
		{
			const FVector L00 = P.Local(SkyDirection(Nav, Elevation, Heading));
			const FVector L10 = P.Local(SkyDirection(Nav, Elevation + CellDeg, Heading));
			const FVector L01 = P.Local(SkyDirection(Nav, Elevation, Heading + CellDeg));
			const FVector L11 = P.Local(SkyDirection(Nav, Elevation + CellDeg, Heading + CellDeg));
			const double CentreZ = P.Local(SkyDirection(Nav, Elevation + 0.5 * CellDeg, Heading + 0.5 * CellDeg)).Z;
			if (FMath::Max(FMath::Max(L00.Z, L10.Z), FMath::Max(L01.Z, L11.Z)) <= 0.0)
			{
				continue;
			}
			const bool bSky = Elevation + 0.5 * CellDeg > 0.0;
			// Alternate cells slightly so the rotation reads clearly.
			const bool bChecker = (FMath::FloorToInt32(Elevation / 30.0) + FMath::FloorToInt32(Heading / 30.0)) % 2 == 0;
			const float Shade = static_cast<float>(0.45 + 0.55 * FMath::Clamp(CentreZ, 0.0, 1.0)) * (bChecker ? 1.0f : 0.92f);
			const FLinearColor Color = (bSky ? Sky : Ground) * Shade;
			FCanvasUVTri A, B;
			A.V0_Pos = P.Screen(L00, true);
			A.V1_Pos = P.Screen(L10, true);
			A.V2_Pos = P.Screen(L11, true);
			B.V0_Pos = A.V0_Pos;
			B.V1_Pos = A.V2_Pos;
			B.V2_Pos = P.Screen(L01, true);
			A.V0_Color = A.V1_Color = A.V2_Color = Color;
			B.V0_Color = B.V1_Color = B.V2_Color = Color;
			Triangles.Add(A);
			Triangles.Add(B);
		}
	}
	FCanvasTriangleItem Ball(Triangles, GWhiteTexture);
	Ball.BlendMode = SE_BLEND_Opaque;
	Canvas->DrawItem(Ball);

	// Pitch ladder, horizon and heading lines.
	for (int32 Elevation = -80; Elevation <= 80; Elevation += 10)
	{
		if (Elevation != 0)
		{
			SkyLine(Canvas, P, Nav, true, Elevation, FLinearColor(1.0f, 1.0f, 1.0f, 0.35f), 1.0f * S);
		}
	}
	SkyLine(Canvas, P, Nav, true, 0.0, FLinearColor(1.0f, 1.0f, 1.0f, 0.95f), 2.5f * S);
	for (int32 Heading = 0; Heading < 360; Heading += 30)
	{
		SkyLine(Canvas, P, Nav, false, Heading, FLinearColor(1.0f, 1.0f, 1.0f, Heading % 90 == 0 ? 0.6f : 0.3f), 1.0f * S);
	}

	// Labels: headings on the horizon, pitch on the meridian under the nose.
	double NoseHeading = 0.0, NosePitch = 0.0;
	NoseAngles(Input, NoseHeading, NosePitch);
	const float LabelScale = 0.9f * S;
	for (int32 Heading = 0; Heading < 360; Heading += 30)
	{
		const FVector Local = P.Local(SkyDirection(Nav, 0.0, Heading));
		if (Local.Z > 0.25)
		{
			const FString Label = Heading == 0 ? TEXT("N") : Heading == 90 ? TEXT("E") : Heading == 180 ? TEXT("S") : Heading == 270 ? TEXT("W")
																												   : FString::FromInt(Heading);
			const FVector2D At = P.Screen(Local, false);
			Text(Canvas, Label, At + FVector2D(0.0, 3.0 * S), FLinearColor::White, LabelScale, 0.5f);
		}
	}
	for (int32 Elevation = -60; Elevation <= 60; Elevation += 30)
	{
		if (Elevation == 0)
		{
			continue;
		}
		const FVector Local = P.Local(SkyDirection(Nav, Elevation, NoseHeading));
		if (Local.Z > 0.3)
		{
			Text(Canvas, FString::FromInt(Elevation), P.Screen(Local, false) + FVector2D(4.0 * S, -14.0 * S), FLinearColor(1, 1, 1, 0.8f),
				LabelScale);
		}
	}

	// Markers.
	DrawMarker(Canvas, P, Nav.Prograde, EMarker::Prograde, S);
	DrawMarker(Canvas, P, -Nav.Prograde, EMarker::Retrograde, S);
	DrawMarker(Canvas, P, Nav.Normal, EMarker::Normal, S);
	DrawMarker(Canvas, P, -Nav.Normal, EMarker::AntiNormal, S);
	DrawMarker(Canvas, P, Nav.RadialOut, EMarker::RadialOut, S);
	DrawMarker(Canvas, P, -Nav.RadialOut, EMarker::RadialIn, S);
	if (Nav.bHasTarget)
	{
		DrawMarker(Canvas, P, Nav.Target, EMarker::Target, S);
		DrawMarker(Canvas, P, -Nav.Target, EMarker::AntiTarget, S);
	}
	if (Nav.bHasManeuver)
	{
		DrawMarker(Canvas, P, Nav.Maneuver, EMarker::Maneuver, S);
	}

	// Rim and the fixed nose mark.
	Circle(Canvas, Input.Centre, Input.Radius + 2.0f * S, FLinearColor(0.08f, 0.08f, 0.09f), 5.0f * S, 64);
	const FLinearColor Orange(1.0f, 0.55f, 0.1f);
	const FVector2D C = Input.Centre;
	const float W = 22.0f * S;
	Line(Canvas, C + FVector2D(-W, 0), C + FVector2D(-W * 0.4f, 0), Orange, 3.0f * S);
	Line(Canvas, C + FVector2D(-W * 0.4f, 0), C + FVector2D(0, W * 0.35f), Orange, 3.0f * S);
	Line(Canvas, C + FVector2D(0, W * 0.35f), C + FVector2D(W * 0.4f, 0), Orange, 3.0f * S);
	Line(Canvas, C + FVector2D(W * 0.4f, 0), C + FVector2D(W, 0), Orange, 3.0f * S);
	Circle(Canvas, C, 2.0f * S, Orange, 2.0f * S, 8);
}
