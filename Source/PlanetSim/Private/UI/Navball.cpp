#include "UI/Navball.h"

#include "UI/HudDraw.h"
#include "UI/MenuWidgets.h"

namespace NavballPrivate
{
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

		FVector2D Screen(const FVector& LocalDirection, bool bClampToRim = false) const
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

	// Lines and letters fade out towards the rim, where the ball turns away.
	float RimFade(double Z, double Start = 0.0)
	{
		return static_cast<float>(FMath::Clamp((Z - Start) * 3.5, 0.0, 1.0));
	}

	// A line along the sky, on the front of the ball.
	void SkyLine(FHudPaint& Paint, int32 Layer, const FProjector& P, TFunctionRef<FVector(double)> Along, int32 Steps, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Points;
		TArray<FLinearColor> Colors;
		auto Finish = [&]() {
			Paint.Lines(Layer, MoveTemp(Points), MoveTemp(Colors), Thickness);
			Points.Reset();
			Colors.Reset();
		};
		for (int32 Index = 0; Index <= Steps; ++Index)
		{
			const FVector Local = P.Local(Along(static_cast<double>(Index) / Steps));
			if (Local.Z <= 0.0)
			{
				Finish();
				continue;
			}
			Points.Add(FVector2f(P.Screen(Local)));
			Colors.Add(PlanetSimUi::Fade(Color, RimFade(Local.Z)));
		}
		Finish();
	}

	// The sphere, lit from the upper left: sky or ground, deeper away from the horizon.
	void DrawHalf(FHudPaint& Paint, int32 Layer, const FProjector& P, const FNavVectors& Nav, bool bSky)
	{
		constexpr int32 Rows = 15, Columns = 60;  // 6 degrees each
		const FLinearColor Horizon = bSky ? FLinearColor(0.17f, 0.36f, 0.58f) : FLinearColor(0.33f, 0.19f, 0.085f);
		const FLinearColor Far = bSky ? FLinearColor(0.035f, 0.11f, 0.27f) : FLinearColor(0.085f, 0.045f, 0.022f);
		const FVector Light = FVector(-0.35, 0.5, 1.0).GetSafeNormal();
		TArray<FVector2f> Points;
		TArray<FLinearColor> Colors;
		TArray<double> Depths;
		Points.Reserve((Rows + 1) * (Columns + 1));
		Colors.Reserve(Points.Max());
		Depths.Reserve(Points.Max());
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			const double Elevation = 90.0 * Row / Rows;
			const FLinearColor Color = FMath::Lerp(Horizon, Far, FMath::Pow(static_cast<float>(Row) / Rows, 0.65f));
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const FVector Local = P.Local(SkyDirection(Nav, bSky ? Elevation : -Elevation, 360.0 * Column / Columns));
				const FVector Surface = Local.Z < 0.0 ? FVector(Local.X, Local.Y, 0.0).GetSafeNormal() : Local;
				const float Shade = static_cast<float>(0.30 + 0.80 * FMath::Max(FVector::DotProduct(Surface, Light), 0.0));
				Points.Add(FVector2f(P.Screen(Local, true)));
				Colors.Add(FLinearColor(Color.R * Shade, Color.G * Shade, Color.B * Shade, 1.0f));
				Depths.Add(Local.Z);
			}
		}
		TArray<SlateIndex> Indices;
		Indices.Reserve(6 * Rows * Columns);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 A = Row * (Columns + 1) + Column, B = A + 1, C = A + Columns + 1, D = C + 1;
				if (FMath::Max(FMath::Max(Depths[A], Depths[B]), FMath::Max(Depths[C], Depths[D])) > 0.0)
				{
					for (const int32 Corner : {A, B, D, A, D, C})
					{
						Indices.Add(static_cast<SlateIndex>(Corner));
					}
				}
			}
		}
		Paint.Mesh(Layer, MoveTemp(Points), MoveTemp(Colors), MoveTemp(Indices));
	}
}

void PlanetSimNavball::NoseAngles(const FInput& Input, double& OutHeading, double& OutPitch)
{
	const FVector Nose = Input.Attitude.GetUpVector();
	const double Rise = FMath::Clamp(FVector::DotProduct(Nose, Input.Nav.Up), -1.0, 1.0);
	OutPitch = FMath::RadiansToDegrees(FMath::Asin(Rise));
	// A craft on its pad sways by up to a tenth of a degree while it settles: none of that gets into the heading.
	const FVector Lean = Nose - Input.Nav.Up * Rise;
	const double Own = FMath::SmoothStep(0.2, 1.0, FMath::RadiansToDegrees(FMath::Asin(FMath::Min(Lean.Size(), 1.0))));
	const FVector Level = Lean.GetSafeNormal() * Own + FVector::VectorPlaneProject(Input.Attitude.GetForwardVector(), Input.Nav.Up).GetSafeNormal() * (1.0 - Own);
	OutHeading = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Level, Input.Nav.East), FVector::DotProduct(Level, Input.Nav.North)));
	if (OutHeading < 0.0)
	{
		OutHeading += 360.0;
	}
}

float PlanetSimNavball::VelocityOpacity(const FNavVectors& Nav)
{
	// On the ground a craft at rest is never quite still: it settles at up to 0.2 m/s and then trembles at some mm/s,
	// in any direction. Beside a docking target, slower speeds than that are real.
	const bool bGround = Nav.Mode == ENavSpeedMode::Surface;
	return static_cast<float>(FMath::SmoothStep(bGround ? 0.3 : 0.01, bGround ? 0.6 : 0.03, FMath::Abs(Nav.Speed)));
}

FLinearColor PlanetSimNavball::MarkerColor(EMarker Kind)
{
	switch (Kind)
	{
	case EMarker::Prograde:
	case EMarker::Retrograde: return FLinearColor(0.95f, 0.76f, 0.12f);
	case EMarker::Normal:
	case EMarker::AntiNormal: return FLinearColor(0.72f, 0.33f, 0.95f);
	case EMarker::RadialOut:
	case EMarker::RadialIn: return FLinearColor(0.20f, 0.80f, 0.88f);
	case EMarker::Maneuver: return FLinearColor(0.25f, 0.55f, 1.0f);
	case EMarker::Target:
	case EMarker::AntiTarget: return FLinearColor(1.0f, 0.30f, 0.62f);
	default: return PlanetSimUi::Ink;
	}
}

void PlanetSimNavball::DrawMarker(FHudPaint& Paint, int32 Layer, EMarker Kind, const FVector2D& C, float R, const FLinearColor& Color, float T)
{
	auto Point = [&C, R](double X, double Y) { return FVector2f(C + FVector2D(X, Y) * R); };
	auto Line = [&](double AX, double AY, double BX, double BY) { Paint.Lines(Layer, {Point(AX, AY), Point(BX, BY)}, Color, T); };
	auto Dot = [&]() { Paint.Circle(Layer, C, 0.1f * R, Color, 0.24f * R); };
	switch (Kind)
	{
	case EMarker::Prograde:
		Paint.Circle(Layer, C, R, Color, T);
		Line(0.0, -1.0, 0.0, -1.8);
		Line(-1.0, 0.0, -1.8, 0.0);
		Line(1.0, 0.0, 1.8, 0.0);
		Dot();
		break;
	case EMarker::Retrograde:
		Paint.Circle(Layer, C, R, Color, T);
		Line(-0.7, -0.7, 0.7, 0.7);
		Line(-0.7, 0.7, 0.7, -0.7);
		Line(0.0, -1.0, 0.0, -1.8);
		break;
	case EMarker::Normal:
	case EMarker::AntiNormal:
	{
		const double Sign = Kind == EMarker::Normal ? 1.0 : -1.0;
		Paint.Lines(Layer, {Point(0.0, -1.15 * Sign), Point(1.05, 0.7 * Sign), Point(-1.05, 0.7 * Sign), Point(0.0, -1.15 * Sign)}, Color, T);
		if (Kind == EMarker::AntiNormal)
		{
			Dot();
		}
		break;
	}
	case EMarker::RadialOut:
	case EMarker::RadialIn:
	{
		Paint.Circle(Layer, C, 0.8f * R, Color, T);
		const double Inner = Kind == EMarker::RadialOut ? 0.8 : 0.25, Outer = Kind == EMarker::RadialOut ? 1.55 : 0.8;
		for (const FVector2D& Corner : {FVector2D(1.0, 1.0), FVector2D(-1.0, 1.0), FVector2D(-1.0, -1.0), FVector2D(1.0, -1.0)})
		{
			const FVector2D Way = Corner * UE_DOUBLE_INV_SQRT_2;
			Line(Way.X * Inner, Way.Y * Inner, Way.X * Outer, Way.Y * Outer);
		}
		break;
	}
	case EMarker::Maneuver:
		Paint.Circle(Layer, C, 1.2f * R, Color, 1.4f * T);
		Paint.Circle(Layer, C, 0.5f * R, Color, T);
		break;
	case EMarker::Target:
	case EMarker::AntiTarget:
		Paint.Lines(Layer, {Point(-1.0, -1.0), Point(1.0, -1.0), Point(1.0, 1.0), Point(-1.0, 1.0), Point(-1.0, -1.0)}, Color, T);
		if (Kind == EMarker::AntiTarget)
		{
			Line(-1.0, -1.0, 1.0, 1.0);
			Line(-1.0, 1.0, 1.0, -1.0);
		}
		else
		{
			Dot();
		}
		break;
	case EMarker::Nose:
		Paint.Lines(Layer, {Point(-1.0, 0.0), Point(-0.36, 0.0), Point(0.0, 0.34), Point(0.36, 0.0), Point(1.0, 0.0)}, Color, T);
		break;
	}
}

void PlanetSimNavball::Draw(FHudPaint& Paint, int32 Layer, const FInput& Input)
{
	using namespace NavballPrivate;
	using namespace PlanetSimUi;
	const FProjector P = MakeProjector(Input);
	const FNavVectors& Nav = Input.Nav;
	const int32 Ball = Layer, Print = Layer + 1, Letters = Layer + 2, Markers = Layer + 3, Rim = Layer + 5, Nose = Layer + 6;

	DrawHalf(Paint, Ball, P, Nav, true);
	DrawHalf(Paint, Ball, P, Nav, false);

	// Headings and pitches every 30 degrees, the horizon, and ticks every 10 on the headings' lines.
	for (int32 Heading = 0; Heading < 360; Heading += 30)
	{
		const FLinearColor Color = Fade(FLinearColor::White, Heading % 90 == 0 ? 0.42f : 0.2f);
		SkyLine(Paint, Print, P, [&](double T) { return SkyDirection(Nav, -90.0 + 180.0 * T, Heading); }, 36, Color, 1.0f);
		for (int32 Elevation = -80; Elevation <= 80; Elevation += 10)
		{
			if (Elevation % 30 == 0 || (FMath::Abs(Elevation) > 60 && Heading % 90 != 0))
			{
				continue;
			}
			const double Half = 2.6 / FMath::Cos(FMath::DegreesToRadians(static_cast<double>(Elevation)));
			SkyLine(Paint, Print, P, [&](double T) { return SkyDirection(Nav, Elevation, Heading + Half * (2.0 * T - 1.0)); }, 1, Fade(FLinearColor::White, 0.5f), 1.0f);
		}
	}
	for (const int32 Elevation : {-60, -30, 30, 60})
	{
		SkyLine(Paint, Print, P, [&](double T) { return SkyDirection(Nav, Elevation, 360.0 * T); }, 60, Fade(FLinearColor::White, 0.3f), 1.0f);
	}
	SkyLine(Paint, Print, P, [&](double T) { return SkyDirection(Nav, 0.0, 360.0 * T); }, 72, Fade(Ink, 0.95f), 2.0f);

	// Headings under the horizon; pitches beside some of the crossings, always the same ones (beside the
	// nose's own heading they would all swing round with it when it points straight up).
	static const FSlateFontInfo LetterFont = [] {
		FSlateFontInfo Font = PlanetSimUi::Font(EFace::FiguresStrong, 8.5f);
		Font.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		return Font;
	}();
	for (int32 Heading = 0; Heading < 360; Heading += 30)
	{
		const FVector Local = P.Local(SkyDirection(Nav, 0.0, Heading));
		if (const float Shown = RimFade(Local.Z, 0.2); Shown > 0.0f)
		{
			const FString Label = Heading == 0 ? TEXT("N") : Heading == 90 ? TEXT("E") : Heading == 180 ? TEXT("S") : Heading == 270 ? TEXT("W") : FString::Printf(TEXT("%03d"), Heading);
			Paint.Text(Letters, Label, P.Screen(Local) + FVector2D(0.0, 14.0), LetterFont, Fade(Ink, Shown), 0.5);
		}
	}
	for (const int32 Elevation : {-60, -30, 30, 60})
	{
		for (int32 Heading = FMath::Abs(Elevation) == 60 ? 90 : 30; Heading < 360; Heading += FMath::Abs(Elevation) == 60 ? 180 : 60)
		{
			const FVector Local = P.Local(SkyDirection(Nav, Elevation, Heading));
			if (const float Shown = RimFade(Local.Z, 0.25); Shown > 0.0f)
			{
				Paint.Text(Letters, FString::FromInt(FMath::Abs(Elevation)), P.Screen(Local) + FVector2D(5.0, -4.0), LetterFont, Fade(Ink, 0.8f * Shown));
			}
		}
	}

	// Markers.
	auto Mark = [&](const FVector& Direction, EMarker Kind, float Opacity = 1.0f) {
		const FVector Local = P.Local(Direction);
		// (What is square to the nose, as prograde is when the nose points up from an orbit, sits on the rim.)
		const float Shown = Opacity * static_cast<float>(FMath::Clamp((Local.Z + 0.07) * 20.0, 0.0, 1.0));
		if (Shown > 0.0f)
		{
			const FVector2D At = Input.Centre + (P.Screen(Local, true) - Input.Centre) * 0.955;
			DrawMarker(Paint, Markers, Kind, At, 7.5f, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f * Shown), 3.8f);
			DrawMarker(Paint, Markers + 1, Kind, At, 7.5f, Fade(MarkerColor(Kind), Shown), 1.8f);
		}
	};
	const float Moving = VelocityOpacity(Nav);
	Mark(Nav.Normal, EMarker::Normal);
	Mark(-Nav.Normal, EMarker::AntiNormal);
	Mark(Nav.RadialOut, EMarker::RadialOut);
	Mark(-Nav.RadialOut, EMarker::RadialIn);
	Mark(Nav.Prograde, EMarker::Prograde, Moving);
	Mark(-Nav.Prograde, EMarker::Retrograde, Moving);
	if (Nav.bHasTarget)
	{
		Mark(Nav.Target, EMarker::Target);
		Mark(-Nav.Target, EMarker::AntiTarget);
	}
	if (Nav.bHasManeuver)
	{
		Mark(Nav.Maneuver, EMarker::Maneuver);
	}

	// Rim and the fixed nose mark.
	Paint.Circle(Rim, Input.Centre, Input.Radius + 2.0f, FLinearColor(0.008f, 0.010f, 0.013f), 5.0f);
	Paint.Circle(Rim, Input.Centre, Input.Radius + 4.5f, FLinearColor(1.0f, 1.0f, 1.0f, 0.16f), 1.0f);
	DrawMarker(Paint, Nose, EMarker::Nose, Input.Centre, 24.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), 5.0f);
	DrawMarker(Paint, Nose + 1, EMarker::Nose, Input.Centre, 24.0f, Accent, 2.6f);
	Paint.Circle(Nose + 1, Input.Centre, 1.0f, Accent, 2.4f);
}
