#include "UI/CockpitHud.h"

#include "ProceduralMeshComponent.h"

#include "Planets/Runway.h"
#include "UI/HudDraw.h"
#include "UI/MenuWidgets.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessel/Resources.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselAirplane.h"

namespace CockpitHudPrivate
{
	// The projector's green, and the faint haze round its lines.
	const FLinearColor Lit(0.42f, 1.0f, 0.55f, 0.95f);
	const FLinearColor Haze(0.30f, 1.0f, 0.45f, 0.14f);

	double Turning(const TArray<FVector2D>& Outline)
	{
		double Area = 0.0;
		for (int32 Index = 0; Index < Outline.Num(); ++Index)
		{
			Area += FVector2D::CrossProduct(Outline[Index], Outline[(Index + 1) % Outline.Num()]);
		}
		return Area >= 0.0 ? 1.0 : -1.0;
	}

	// Distance of X inside the edge from P to Q (negative: outside).
	double Within(const FVector2D& P, const FVector2D& Q, const FVector2D& X, double Sign)
	{
		const FVector2D Edge = Q - P;
		return Sign * FVector2D::CrossProduct(Edge, X - P) / FMath::Max(Edge.Size(), 1e-9);
	}

	FVector2D Middle(const TArray<FVector2D>& Outline)
	{
		FVector2D Sum = FVector2D::ZeroVector;
		for (const FVector2D& Point : Outline)
		{
			Sum += Point;
		}
		return Sum / FMath::Max(Outline.Num(), 1);
	}

	// Draws in the glass: in its own angles (degrees right of and above the nose, as the plane points),
	// along directions in the world (far away), or at places in the world.
	struct FPen
	{
		FHudPaint& Paint;
		int32 Layer;
		TFunctionRef<bool(const FVector&, FVector2D&)> Project;
		FVector Camera;
		FVector Forward, Right, Up;  // the plane's, world
		TArray<FVector2D> Glass;     // on the screen, a little inside its rim
		double Degree = 16.0;        // HUD units in a degree near the middle
		double Thick = 1.4;
		double Cap = 0.5;            // degrees a capital letter stands
		FSlateFontInfo Font, Small;

		FPen(FHudPaint& InPaint, int32 InLayer, TFunctionRef<bool(const FVector&, FVector2D&)> InProject, const FVector& InCamera)
			: Paint(InPaint), Layer(InLayer), Project(InProject), Camera(InCamera)
		{
		}

		bool Toward(const FVector& Direction, FVector2D& Out) const
		{
			return Project(Camera + Direction * 1.0e7, Out);
		}

		FVector Fixed(double Az, double El) const
		{
			return (Forward + Right * FMath::Tan(FMath::DegreesToRadians(Az)) + Up * FMath::Tan(FMath::DegreesToRadians(El))).GetSafeNormal();
		}

		bool Begin()
		{
			FVector2D A, B;
			if (!Toward(Fixed(0.0, 0.0), A) || !Toward(Fixed(1.0, 0.0), B))
			{
				return false;
			}
			Degree = FVector2D::Distance(A, B);
			double Area = 0.0;
			for (int32 Index = 0; Index < Glass.Num(); ++Index)
			{
				Area += FVector2D::CrossProduct(Glass[Index], Glass[(Index + 1) % Glass.Num()]);
			}
			if (Degree < 2.0 || FMath::Abs(Area) < 400.0)
			{
				return false;  // seen edge on, or too small to read
			}
			// Kept off the rim.
			const FVector2D Centre = Middle(Glass);
			for (FVector2D& Point : Glass)
			{
				Point += (Centre - Point).GetSafeNormal() * 3.0;
			}
			// Letters about 0.6 degrees high, as on a real one, but never too small to read.
			const float Size = FMath::Clamp(FMath::RoundToFloat(2.0f * static_cast<float>(0.6 * Degree / 0.93)) * 0.5f, 8.5f, 28.0f);
			Font = PlanetSimUi::Font(PlanetSimUi::EFace::Figures, Size);
			Small = PlanetSimUi::Font(PlanetSimUi::EFace::Figures, FMath::Max(7.0f, FMath::RoundToFloat(1.6f * Size) * 0.5f));
			Font.OutlineSettings = Small.OutlineSettings = FFontOutlineSettings(1, FLinearColor(Haze.R, Haze.G, Haze.B, 0.28f));
			Cap = 0.93 * Size / Degree;
			Thick = FMath::Clamp(0.085 * Degree, 1.1, 2.6);
			return true;
		}

		void Line(FVector2D A, FVector2D B)
		{
			if (PlanetSimCockpitHud::Clip(Glass, A, B))
			{
				Paint.Line(Layer, A, B, Haze, static_cast<float>(3.2 * Thick));
				Paint.Line(Layer + 1, A, B, Lit, static_cast<float>(Thick));
			}
		}

		void Along(const FVector& From, const FVector& To)
		{
			FVector2D A, B;
			if (Toward(From, A) && Toward(To, B))
			{
				Line(A, B);
			}
		}

		void At(const FVector& From, const FVector& To)
		{
			FVector2D A, B;
			if (Project(From, A) && Project(To, B))
			{
				Line(A, B);
			}
		}

		void Seg(double Az0, double El0, double Az1, double El1)
		{
			Along(Fixed(Az0, El0), Fixed(Az1, El1));
		}

		void Polyline(std::initializer_list<FVector2D> Points, double Az, double El)
		{
			const FVector2D* Last = nullptr;
			for (const FVector2D& Point : Points)
			{
				if (Last)
				{
					Seg(Az + Last->X, El + Last->Y, Az + Point.X, El + Point.Y);
				}
				Last = &Point;
			}
		}

		void Ring(double Az, double El, double Radius)
		{
			constexpr int32 Sides = 18;
			for (int32 Index = 0; Index < Sides; ++Index)
			{
				const double A0 = 2.0 * UE_DOUBLE_PI * Index / Sides, A1 = 2.0 * UE_DOUBLE_PI * (Index + 1) / Sides;
				Seg(Az + Radius * FMath::Cos(A0), El + Radius * FMath::Sin(A0), Az + Radius * FMath::Cos(A1), El + Radius * FMath::Sin(A1));
			}
		}

		void Frame(double Az0, double El0, double Az1, double El1)
		{
			Seg(Az0, El0, Az1, El0);
			Seg(Az1, El0, Az1, El1);
			Seg(Az1, El1, Az0, El1);
			Seg(Az0, El1, Az0, El0);
		}

		// The figures' places; the numbers on the scales give way to them.
		struct FLabel
		{
			FString String;
			FVector2D Where;
			double Share;
			bool bSmall;
		};
		TArray<FLabel> Later;
		TArray<FBox2D> Taken;

		FBox2D Bounds(const FString& String, const FVector2D& Where, double Share, bool bSmall) const
		{
			const double Width = Paint.Width(String, bSmall ? Small : Font), High = (bSmall ? 0.8 : 1.0) * Cap * Degree;
			const double Left = Where.X - Share * Width;
			return FBox2D(FVector2D(Left, Where.Y - High), FVector2D(Left + Width, Where.Y + 0.15 * High));
		}

		// At: where the letters stand (on the screen). Shown only if all of it is in the glass. A number on a
		// scale (bYield) is left out where a figure is.
		void Text(const FString& String, const FVector2D& Where, double Share, bool bSmall = false, bool bYield = false)
		{
			const FBox2D Box = Bounds(String, Where, Share, bSmall);
			for (const FVector2D& Corner : {Box.Min, Box.Max, FVector2D(Box.Min.X, Box.Max.Y), FVector2D(Box.Max.X, Box.Min.Y)})
			{
				if (PlanetSimCockpitHud::Inside(Glass, Corner) < 0.0)
				{
					return;
				}
			}
			if (bYield)
			{
				Later.Add({String, Where, Share, bSmall});
				return;
			}
			Taken.Add(Box.ExpandBy(2.0));
			Paint.Text(Layer + 1, String, Where, bSmall ? Small : Font, Lit, Share);
		}

		// Middle of the letters at Az, El in the glass's own angles.
		void Say(const FString& String, double Az, double El, double Share, bool bSmall = false, bool bYield = false)
		{
			FVector2D Where;
			if (Toward(Fixed(Az, El - 0.5 * (bSmall ? 0.8 : 1.0) * Cap), Where))
			{
				Text(String, Where, Share, bSmall, bYield);
			}
		}

		void Finish()
		{
			for (const FLabel& Label : Later)
			{
				const FBox2D Box = Bounds(Label.String, Label.Where, Label.Share, Label.bSmall).ExpandBy(1.0);
				if (!Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); }))
				{
					Taken.Add(Box);
					Paint.Text(Layer + 1, Label.String, Label.Where, Label.bSmall ? Small : Font, Lit, Label.Share);
				}
			}
		}
	};

	FString Signed(double Value)
	{
		const int32 Whole = FMath::RoundToInt32(Value);
		return Whole > 0 ? FString::Printf(TEXT("+%d"), Whole) : FString::Printf(TEXT("%d"), Whole);
	}
}

double PlanetSimCockpitHud::Inside(const TArray<FVector2D>& Outline, const FVector2D& Point)
{
	using namespace CockpitHudPrivate;
	const double Sign = Turning(Outline);
	double Least = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Outline.Num(); ++Index)
	{
		Least = FMath::Min(Least, Within(Outline[Index], Outline[(Index + 1) % Outline.Num()], Point, Sign));
	}
	return Least;
}

bool PlanetSimCockpitHud::Clip(const TArray<FVector2D>& Outline, FVector2D& A, FVector2D& B)
{
	using namespace CockpitHudPrivate;
	if (Outline.Num() < 3)
	{
		return false;
	}
	const double Sign = Turning(Outline);
	double T0 = 0.0, T1 = 1.0;
	for (int32 Index = 0; Index < Outline.Num(); ++Index)
	{
		const FVector2D& P = Outline[Index];
		const FVector2D& Q = Outline[(Index + 1) % Outline.Num()];
		const double FA = Within(P, Q, A, Sign), FB = Within(P, Q, B, Sign);
		if (FA < 0.0 && FB < 0.0)
		{
			return false;
		}
		if (FA < 0.0)
		{
			T0 = FMath::Max(T0, FA / (FA - FB));
		}
		else if (FB < 0.0)
		{
			T1 = FMath::Min(T1, FA / (FA - FB));
		}
		if (T0 > T1)
		{
			return false;
		}
	}
	const FVector2D Way = B - A;
	B = A + Way * T1;
	A = A + Way * T0;
	return true;
}

void PlanetSimCockpitHud::Draw(FHudPaint& Paint, int32 Layer, AUniverseDirector& Director, const AVessel& Vessel, const FVector& Camera, double Time,
	TFunctionRef<bool(const FVector&, FVector2D&)> Project)
{
	using namespace CockpitHudPrivate;
	const FVesselAirplane* Plane = Vessel.GetAirplane();
	TArray<astro::Vec3d> Corners;
	astro::Vec3d Eye;
	if (!Plane || !Plane->GetHud(Vessel.GetModel(), Corners) || !Plane->GetEye(Vessel.GetModel(), Eye))
	{
		return;
	}
	const FTransform& Hull = Vessel.GetHull()->GetComponentTransform();
	FPen Pen(Paint, Layer, Project, Camera);
	for (const astro::Vec3d& Corner : Corners)
	{
		FVector2D Where;
		if (!Project(Hull.TransformPosition(PlanetSim::ToUnreal(Corner)), Where))
		{
			return;
		}
		Pen.Glass.Add(Where);
	}
	// Craft space: +z the nose, +x the belly, +y left.
	Pen.Forward = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(0.0, 0.0, 1.0))).GetSafeNormal();
	Pen.Right = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(0.0, -1.0, 0.0))).GetSafeNormal();
	Pen.Up = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(-1.0, 0.0, 0.0))).GetSafeNormal();
	if (!Pen.Begin())
	{
		return;
	}
	// How far the glass reaches from the nose's line, seen from the eye: the layout keeps inside that.
	double Top = 90.0, Bottom = -90.0, Half = 90.0;
	for (int32 Index = 0; Index < Corners.Num(); ++Index)
	{
		const astro::Vec3d Way = Corners[Index] - Eye;
		const double El = FMath::RadiansToDegrees(FMath::Atan2(-Way.x, Way.z)), Az = FMath::RadiansToDegrees(FMath::Atan2(-Way.y, Way.z));
		if (Index < 2)
		{
			Bottom = FMath::Max(Bottom, El);
		}
		else
		{
			Top = FMath::Min(Top, El);
		}
		Half = FMath::Min(Half, FMath::Abs(Az));
	}

	// --- What it shows
	const FAtmosphereState Air = Director.GetAtmosphereState(&Vessel);
	const FNavVectors Nav = Director.GetNavVectors(&Vessel);
	const FVector Up = Nav.Up;
	const vessel::AirplaneReadings& Now = Plane->GetReadings();
	const vessel::AirplaneControls& Controls = Plane->GetControls();
	const double Speed = Air.AirVelocityWorld.Size();
	const FVector Moving = Speed > 1.0 ? Air.AirVelocityWorld / Speed : Pen.Forward;
	const double Climb = FVector::DotProduct(Air.AirVelocityWorld, Up);
	const bool bGround = Plane->IsOnWheels();
	const bool bFlash = FMath::Fmod(Time * 2.0, 1.0) < 0.62;
	double Gear = 0.0;
	for (const vessel::CraftPart& Part : Vessel.GetModel().GetCraft().parts)
	{
		Gear = FMath::Max(Gear, Part.legDeploy);
	}
	// Level ways: where the nose points, and where the plane goes.
	auto Level = [&Up](const FVector& Way, const FVector& Otherwise) {
		const FVector Flat = Way - Up * FVector::DotProduct(Way, Up);
		return Flat.SizeSquared() > 1e-6 ? Flat.GetSafeNormal() : Otherwise;
	};
	const FVector NoseFlat = Level(Pen.Forward, Level(Pen.Up, Nav.North));
	const double Heading = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(NoseFlat, Nav.East), FVector::DotProduct(NoseFlat, Nav.North))) + 360.0, 360.0);
	const double Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Pen.Forward, Up), -1.0, 1.0)));
	const bool bMoving = Speed > 25.0 && FVector::DotProduct(Moving, Pen.Forward) > 0.3;
	const FVector Centre = bMoving ? Level(Moving, NoseFlat) : NoseFlat;
	const FVector Side = FVector::CrossProduct(Up, Centre).GetSafeNormal();  // right of it

	// The runway: how far, which way, and its outline over the real one when near.
	double RunwayFar = -1.0, RunwayBearing = 0.0;
	const bool bHome = Director.GetReferenceBody() == astro::BodyId::Earth;
	if (bHome)
	{
		const astro::Vec3d Here = (Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized(), Home = PlanetSim::Runway::Middle();
		RunwayFar = astro::AngleBetween(Here, Home) * Air.BodyRadius;
		const astro::Vec3d East = astro::Cross(astro::Vec3d(0.0, 0.0, 1.0), Here).Normalized(), North = astro::Cross(Here, East);
		RunwayBearing = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(astro::Dot(Home, East), astro::Dot(Home, North))) + 360.0, 360.0);
	}
	if (bHome && RunwayFar >= 0.0 && RunwayFar < 15000.0 && Air.SurfaceAltitude > 4.0)
	{
		const astro::Mat3d ToLocal = Air.LocalToBodyFixed.Transposed();
		auto Place = [&](double Along, double Left) {
			const FVector Local = PlanetSim::DirectionToUnreal(ToLocal * PlanetSim::Runway::Place(Along, Left));
			return Air.BodyCentreWorld + Local * ((Air.BodyRadius + PlanetSim::Runway::Height) * PlanetSim::UnrealUnitsPerMeter);
		};
		const double L = 0.5 * PlanetSim::Runway::Length, W = 0.5 * PlanetSim::Runway::Width;
		Pen.At(Place(-L, -W), Place(L, -W));
		Pen.At(Place(-L, W), Place(L, W));
		Pen.At(Place(-L, -W), Place(-L, W));
		Pen.At(Place(L, -W), Place(L, W));
		// Where to put it down: 300 m in from the nearer end.
		double Along = 0.0, Left = 0.0;
		PlanetSim::Runway::Locate((Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized(), Along, Left);
		const double Aim = (Along < 0.0 ? -1.0 : 1.0) * (L - 300.0);
		Pen.At(Place(Aim, -0.6 * W), Place(Aim, 0.6 * W));
	}

	// The pitch ladder: a line every 5 degrees, solid above the horizon and broken below, their ends
	// bent towards it. It lies on the world, round the way the plane goes.
	auto Elevated = [&](double Degrees, double Across) {
		const double T = FMath::DegreesToRadians(Degrees);
		return (Centre * FMath::Cos(T) + Up * FMath::Sin(T) + Side * FMath::Tan(FMath::DegreesToRadians(Across))).GetSafeNormal();
	};
	for (int32 Step = -17; Step <= 17; ++Step)
	{
		const int32 Angle = Step * 5;
		if (FMath::Abs(Angle - Pitch) > 32.0)
		{
			continue;
		}
		if (Angle == 0)
		{
			for (const double Way : {-1.0, 1.0})
			{
				for (double Across = 1.0; Across < 8.0; Across += 1.75)
				{
					Pen.Along(Elevated(0.0, Way * Across), Elevated(0.0, Way * FMath::Min(Across + 1.75, 8.0)));
				}
			}
			continue;
		}
		const double Toward = Angle > 0 ? -0.55 : 0.55;
		for (const double Way : {-1.0, 1.0})
		{
			if (Angle > 0)
			{
				Pen.Along(Elevated(Angle, Way * 1.0), Elevated(Angle, Way * 3.6));
			}
			else
			{
				for (const double From : {1.0, 1.95, 2.9})
				{
					Pen.Along(Elevated(Angle, Way * From), Elevated(Angle, Way * (From + 0.7)));
				}
			}
			Pen.Along(Elevated(Angle, Way * 3.6), Elevated(Angle + Toward, Way * 3.6));
			FVector2D Where;
			if (Pen.Toward(Elevated(Angle, Way * 4.05), Where))
			{
				Pen.Text(FString::Printf(TEXT("%d"), FMath::Abs(Angle)), Where + FVector2D(0.0, 0.4 * Pen.Cap * Pen.Degree), Way > 0.0 ? 0.0 : 1.0, true, true);
			}
		}
	}
	// With the wheels down, the slope to come in on: 3 degrees down, broken.
	if (Gear > 0.99 && !bGround && bMoving)
	{
		for (double Across = -6.0; Across < 6.0; Across += 1.0)
		{
			if (FMath::Abs(Across + 0.3) > 1.2)
			{
				Pen.Along(Elevated(-3.0, Across), Elevated(-3.0, Across + 0.6));
			}
		}
	}

	// Where the nose points: a W.
	Pen.Polyline({FVector2D(-1.5, 0.0), FVector2D(-0.75, 0.0), FVector2D(-0.38, -0.5), FVector2D(0.0, 0.0), FVector2D(0.38, -0.5), FVector2D(0.75, 0.0),
		FVector2D(1.5, 0.0)}, 0.0, 0.0);

	// Where the plane goes: a ring with wings. Held at the glass's edge (crossed out) when it is beyond.
	if (bMoving)
	{
		const double Along = FVector::DotProduct(Moving, Pen.Forward);
		double Az = FMath::RadiansToDegrees(FMath::Atan(FVector::DotProduct(Moving, Pen.Right) / Along));
		double El = FMath::RadiansToDegrees(FMath::Atan(FVector::DotProduct(Moving, Pen.Up) / Along));
		const double HeldAz = FMath::Clamp(Az, -Half + 1.4, Half - 1.4), HeldEl = FMath::Clamp(El, Bottom + 0.8, Top - 2.2);
		const bool bHeld = HeldAz != Az || HeldEl != El;
		Az = HeldAz;
		El = HeldEl;
		Pen.Ring(Az, El, 0.42);
		Pen.Seg(Az - 1.25, El, Az - 0.42, El);
		Pen.Seg(Az + 0.42, El, Az + 1.25, El);
		Pen.Seg(Az, El + 0.42, Az, El + 0.85);
		if (bHeld)
		{
			Pen.Seg(Az - 0.6, El - 0.6, Az + 0.6, El + 0.6);
			Pen.Seg(Az - 0.6, El + 0.6, Az + 0.6, El - 0.6);
		}
	}

	// Heading along the top, the runway's way marked on it.
	{
		const double Line = Top - 0.55 - Pen.Cap, Scale = 0.3;  // degrees of glass a degree of heading
		for (int32 Mark = FMath::FloorToInt32((Heading - 16.0) / 5.0) * 5; Mark <= Heading + 16.0; Mark += 5)
		{
			const double Az = (Mark - Heading) * Scale;
			if (FMath::Abs(Az) > 4.2)
			{
				continue;
			}
			const bool bTen = Mark % 10 == 0;
			Pen.Seg(Az, Line, Az, Line - (bTen ? 0.45 : 0.25));
			if (bTen)
			{
				Pen.Say(FString::Printf(TEXT("%02d"), ((Mark % 360) + 360) % 360 / 10), Az, Line + 0.2 + 0.5 * Pen.Cap, 0.5);
			}
		}
		Pen.Polyline({FVector2D(-0.25, -0.4), FVector2D(0.0, 0.0), FVector2D(0.25, -0.4)}, 0.0, Line - 0.55);
		if (RunwayFar > 400.0)
		{
			const double Off = FMath::Fmod(RunwayBearing - Heading + 540.0, 360.0) - 180.0;
			const double Az = FMath::Clamp(Off * Scale, -4.4, 4.4);
			Pen.Polyline({FVector2D(0.0, 0.25), FVector2D(0.2, 0.0), FVector2D(0.0, -0.25), FVector2D(-0.2, 0.0), FVector2D(0.0, 0.25)}, Az, Line - 0.2);
		}
	}

	// Airspeed at the left, height at the right: a scale that runs past a box with the figure.
	const double Mid = 0.5 * (Top + Bottom) + 0.9, Reach = 3.5;
	{
		const double Line = -(Half - 3.0), Figure = Now.speed;
		Pen.Seg(Line, Mid - Reach, Line, Mid + Reach);
		for (int32 Mark = FMath::Max(0, FMath::FloorToInt32((Figure - 40.0) / 10.0) * 10); Mark <= Figure + 40.0; Mark += 10)
		{
			const double El = Mid + (Mark - Figure) * 0.1;
			if (FMath::Abs(El - Mid) > Reach)
			{
				continue;
			}
			Pen.Seg(Line, El, Line - (Mark % 50 == 0 ? 0.45 : 0.25), El);
			if (Mark % 50 == 0 && FMath::Abs(El - Mid) > 0.75)
			{
				Pen.Say(FString::Printf(TEXT("%d"), Mark), Line - 0.6, El, 1.0, true, true);
			}
		}
		Pen.Frame(Line - 2.75, Mid - 0.45, Line - 0.6, Mid + 0.45);
		Pen.Polyline({FVector2D(-0.6, 0.2), FVector2D(-0.15, 0.0), FVector2D(-0.6, -0.2)}, Line, Mid);
		Pen.Say(FString::Printf(TEXT("%.0f"), Figure), Line - 0.75, Mid, 1.0);
	}
	{
		const double Line = Half - 3.0, Figure = Air.Altitude;
		Pen.Seg(Line, Mid - Reach, Line, Mid + Reach);
		const double Every = 50.0, Scale = 1.0 / 50.0;
		for (double Mark = FMath::FloorToDouble((Figure - 200.0) / Every) * Every; Mark <= Figure + 200.0; Mark += Every)
		{
			const double El = Mid + (Mark - Figure) * Scale;
			if (FMath::Abs(El - Mid) > Reach)
			{
				continue;
			}
			const bool bHundred = FMath::Abs(FMath::Fmod(Mark, 100.0)) < 1.0;
			Pen.Seg(Line, El, Line + (bHundred ? 0.45 : 0.25), El);
			if (bHundred && FMath::Abs(El - Mid) > 0.75)
			{
				Pen.Say(FString::Printf(TEXT("%.0f"), Mark), Line + 0.6, El, 0.0, true, true);
			}
		}
		Pen.Frame(Line + 0.6, Mid - 0.45, Line + 3.45, Mid + 0.45);
		Pen.Polyline({FVector2D(0.6, 0.2), FVector2D(0.15, 0.0), FVector2D(0.6, -0.2)}, Line, Mid);
		Pen.Say(FString::Printf(TEXT("%.0f"), Figure), Line + 3.3, Mid, 1.0);
	}

	// The figures below them.
	const double Row = Pen.Cap + 0.42;
	const double LeftAz = -(Half - 0.6), RightAz = Half - 0.6, Base = Bottom + 1.0;
	Pen.Say(FString::Printf(TEXT("M %.2f"), Now.mach), LeftAz, Base + 2.0 * Row, 0.0);
	Pen.Say(FString::Printf(TEXT("G %.1f"), Now.load), LeftAz, Base + Row, 0.0);
	Pen.Say(FString::Printf(TEXT("AOA %.1f"), FMath::RadiansToDegrees(Now.angleOfAttack)), LeftAz, Base, 0.0);
	if (Air.SurfaceAltitude < 1500.0)
	{
		// Over the ground (by radar, on a real one).
		Pen.Say(FString::Printf(TEXT("R %.0f"), FMath::Max(Air.SurfaceAltitude, 0.0)), RightAz, Base + 3.0 * Row, 1.0);
	}
	Pen.Say(TEXT("VS ") + Signed(Climb), RightAz, Base + 2.0 * Row, 1.0);
	Pen.Say(Plane->GetState().reheat > 0.05 ? FString(TEXT("AB")) : FString::Printf(TEXT("THR %.0f"), 100.0 * Controls.throttle), RightAz, Base + Row, 1.0);
	if (RunwayFar > 400.0 && RunwayFar < 200000.0)
	{
		Pen.Say(FString::Printf(TEXT("RWY %.1f"), RunwayFar / 1000.0), RightAz, Base, 1.0);
	}

	// What is out or on, along the foot.
	TArray<FString> Words;
	if (Plane->bGearBroken)
	{
		Words.Add(TEXT("GEAR BROKEN"));
	}
	else if (Gear > 0.99)
	{
		Words.Add(TEXT("GEAR"));
	}
	else if (Gear > 0.01 && bFlash)
	{
		Words.Add(TEXT("GEAR"));
	}
	if (Plane->GetFlaps() > 0)
	{
		Words.Add(FString::Printf(TEXT("FLAP %d"), Plane->GetFlaps()));
	}
	if (Plane->IsAirBrakeOut())
	{
		Words.Add(TEXT("SPD BRK"));
	}
	if (Plane->IsParkingBrakeOn())
	{
		Words.Add(TEXT("PARK"));
	}
	else if (bGround && Controls.wheelBrake > 0.1)
	{
		Words.Add(TEXT("BRK"));
	}
	if (!Plane->HasAssist())
	{
		Words.Add(TEXT("HELP OFF"));
	}
	if (Words.Num() > 0)
	{
		// Level with the lowest row, clear of the rim even when the head sits low.
		Pen.Say(FString::Join(Words, TEXT("  ")), 0.0, Base - 0.05, 0.5, true);
	}

	// Warnings, blinking over the nose's mark, the worst first.
	double Fuel = 0.0, Room = 0.0;
	const vessel::VesselModel& Model = Vessel.GetModel();
	for (int32 Index = 0; Index < vessel::kResourceCount; ++Index)
	{
		if (vessel::GetResource(static_cast<vessel::Resource>(Index)).massless)
		{
			continue;
		}
		Fuel += Model.ResourceTotal(static_cast<vessel::Resource>(Index));
		for (int32 Part = 0; Part < Model.PartCount(); ++Part)
		{
			Room += Model.Definition(Part).tank ? Model.Definition(Part).tank->capacity[Index] : 0.0;
		}
	}
	FString Warning;
	if (!bGround && Climb < -12.0 && Air.SurfaceAltitude < 2000.0 && Air.SurfaceAltitude / -Climb < 6.0)
	{
		Warning = TEXT("PULL UP");
	}
	else if (!bGround && Now.stalled > 0.15)
	{
		Warning = TEXT("STALL");
	}
	else if (!bGround && Gear < 0.99 && !Plane->bGearBroken && Air.SurfaceAltitude < 250.0 && Climb < -2.0 && Speed < 110.0)
	{
		Warning = TEXT("GEAR");
	}
	else if (Room > 0.0 && Fuel < 0.1 * Room)
	{
		Warning = TEXT("FUEL");
	}
	if (!Warning.IsEmpty() && bFlash)
	{
		Pen.Say(Warning, 0.0, 1.35, 0.5);
	}
	Pen.Finish();
}
