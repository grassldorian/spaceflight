#include "UI/CockpitScreens.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "ProceduralMeshComponent.h"
#include "RenderingThread.h"
#include "Rendering/SlateRenderer.h"
#include "Slate/WidgetRenderer.h"

#include "Planets/Runway.h"
#include "Terrain/Terrain.h"
#include "UI/HudDraw.h"
#include "UI/MenuWidgets.h"
#include "UI/Navball.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessel/Resources.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselAirplane.h"

static TAutoConsoleVariable<int32> CVarCockpitScreens(TEXT("ps.CockpitScreens"), 1, TEXT("A plane's screens on its panel: 0 off, 1 on."));

namespace CockpitScreensPrivate
{
	using namespace PlanetSimCockpitScreens;

	// A screen's colours: green figures and lines, white for what matters most, amber and red for trouble.
	const FLinearColor Back(0.004f, 0.007f, 0.009f);
	const FLinearColor Green(0.30f, 1.0f, 0.46f);
	const FLinearColor DimGreen(0.10f, 0.36f, 0.17f);
	const FLinearColor White(0.88f, 0.92f, 0.90f);
	const FLinearColor Cyan(0.30f, 0.80f, 1.0f);
	const FLinearColor Amber(1.0f, 0.62f, 0.08f);
	const FLinearColor Red(1.0f, 0.18f, 0.10f);
	const FLinearColor Sea(0.006f, 0.026f, 0.062f);
	const FLinearColor Land(0.030f, 0.046f, 0.022f);

	FSlateFontInfo Figures(float Size) { return PlanetSimUi::Font(PlanetSimUi::EFace::Figures, Size); }
	FSlateFontInfo Caption(float Size) { return PlanetSimUi::Font(PlanetSimUi::EFace::TextStrong, Size, 60); }

	FString Signed(double Value)
	{
		return FString::Printf(TEXT("%+.0f"), FMath::Abs(Value) < 0.5 ? 0.0 : Value);
	}

	// What every screen needs to know.
	struct FState
	{
		const FVesselAirplane* Plane = nullptr;
		FAtmosphereState Air;
		FNavVectors Nav;
		PlanetSimNavball::FInput Ball;
		double Heading = 0.0, Pitch = 0.0, Speed = 0.0, Climb = 0.0, Gear = 0.0;
		bool bHome = false;
		double East = 0.0, North = 0.0;  // m from the runway's middle
		double RunwayFar = -1.0, RunwayBearing = 0.0;
	};

	FState Gather(AUniverseDirector& Director, const AVessel& Vessel)
	{
		FState S;
		S.Plane = Vessel.GetAirplane();
		S.Air = Director.GetAtmosphereState(&Vessel);
		S.Nav = Director.GetNavVectors(&Vessel);
		S.Ball.Attitude = Vessel.GetHull()->GetComponentQuat();
		S.Ball.Nav = S.Nav;
		PlanetSimNavball::NoseAngles(S.Ball, S.Heading, S.Pitch);
		S.Heading = FMath::Fmod(S.Heading + 360.0, 360.0);
		S.Speed = S.Air.AirVelocityWorld.Size();
		S.Climb = FVector::DotProduct(S.Air.AirVelocityWorld, S.Nav.Up);
		for (const vessel::CraftPart& Part : Vessel.GetModel().GetCraft().parts)
		{
			S.Gear = FMath::Max(S.Gear, Part.legDeploy);
		}
		S.bHome = Director.GetReferenceBody() == astro::BodyId::Earth;
		if (S.bHome)
		{
			const astro::Vec3d Here = (S.Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(S.Nav.Up)).Normalized();
			PlanetSim::Runway::Locate(Here, S.East, S.North);
			S.RunwayFar = FMath::Sqrt(S.East * S.East + S.North * S.North);
			S.RunwayBearing = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(-S.East, -S.North)) + 360.0, 360.0);
		}
		return S;
	}

	void Frame(FHudPaint& Paint, int32 Layer, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness = 2.0f)
	{
		Paint.Lines(Layer, {FVector2f(A), FVector2f(B.X, A.Y), FVector2f(B), FVector2f(A.X, B.Y), FVector2f(A)}, Color, Thickness);
	}

	// A caption, and a figure in a box under it.
	void Readout(FHudPaint& Paint, const FString& Label, const FString& Value, const FVector2D& At, double Width, const FLinearColor& Color, double Share)
	{
		const double X = At.X - Share * Width;
		Paint.Text(3, Label, FVector2D(X + 0.5 * Width, At.Y), Caption(13.0f), DimGreen * 2.0f, 0.5);
		Frame(Paint, 2, FVector2D(X, At.Y + 7.0), FVector2D(X + Width, At.Y + 43.0), Color * 0.7f, 2.0f);
		Paint.Text(3, Value, FVector2D(X + Width - 8.0, At.Y + 35.0), Figures(26.0f), Color, 1.0);
	}

	// --- Flight: the nav ball between speed and height ---------------------------------------------------

	void DrawFlight(FHudPaint& Paint, const FVector2D& Size, const FState& S)
	{
		PlanetSimNavball::FInput Ball = S.Ball;
		Ball.Centre = FVector2D(0.5 * Size.X, 0.53 * Size.Y);
		Ball.Radius = static_cast<float>(0.355 * Size.Y);
		PlanetSimNavball::Draw(Paint, 4, Ball);

		// Heading over the ball, with its pitch.
		Frame(Paint, 2, FVector2D(0.5 * Size.X - 46.0, 10.0), FVector2D(0.5 * Size.X + 46.0, 46.0), Green * 0.7f);
		Paint.Text(3, FString::Printf(TEXT("%03.0f"), FMath::Fmod(FMath::RoundToDouble(S.Heading), 360.0)), FVector2D(0.5 * Size.X, 38.0), Figures(26.0f), White, 0.5);
		Paint.Text(3, TEXT("HDG"), FVector2D(0.5 * Size.X - 56.0, 34.0), Caption(13.0f), DimGreen * 2.0f, 1.0);
		Paint.Text(3, FString::Printf(TEXT("%+.0f°"), S.Pitch), FVector2D(0.5 * Size.X + 56.0, 34.0), Figures(17.0f), Green, 0.0);

		const vessel::AirplaneReadings& Now = S.Plane->GetReadings();
		Readout(Paint, TEXT("SPEED"), FString::Printf(TEXT("%.0f"), S.Speed), FVector2D(12.0, 92.0), 98.0, White, 0.0);
		Paint.Text(3, FString::Printf(TEXT("M %.2f"), Now.mach), FVector2D(14.0, 172.0), Figures(19.0f), Green);
		Paint.Text(3, FString::Printf(TEXT("EAS %.0f"), Now.equivalentSpeed), FVector2D(14.0, 198.0), Figures(15.0f), Green * 0.8f);

		Readout(Paint, TEXT("HEIGHT"), FString::Printf(TEXT("%.0f"), S.Air.Altitude), FVector2D(Size.X - 12.0, 92.0), 108.0, White, 1.0);
		Paint.Text(3, TEXT("VS ") + Signed(S.Climb), FVector2D(Size.X - 14.0, 172.0), Figures(19.0f), Green, 1.0);
		if (S.Air.SurfaceAltitude < 1500.0)
		{
			Paint.Text(3, FString::Printf(TEXT("R %.0f"), FMath::Max(S.Air.SurfaceAltitude, 0.0)), FVector2D(Size.X - 14.0, 198.0), Figures(15.0f), Green * 0.8f, 1.0);
		}

		Paint.Text(3, FString::Printf(TEXT("G %.1f"), Now.load), FVector2D(14.0, Size.Y - 44.0), Figures(19.0f), Now.load > 7.0 ? Amber : Green);
		Paint.Text(3, FString::Printf(TEXT("AOA %.1f"), FMath::RadiansToDegrees(Now.angleOfAttack)), FVector2D(14.0, Size.Y - 18.0), Figures(19.0f),
			Now.stalled > 0.25 ? Red : Green);
		Paint.Text(3, S.Plane->GetState().reheat > 0.05 ? FString(TEXT("AB")) : FString::Printf(TEXT("THR %.0f"), 100.0 * S.Plane->GetControls().throttle),
			FVector2D(Size.X - 14.0, Size.Y - 44.0), Figures(19.0f), S.Plane->GetState().reheat > 0.05 ? Amber : Green, 1.0);
		if (S.Plane->IsOnWheels())
		{
			Paint.Text(3, TEXT("ON WHEELS"), FVector2D(Size.X - 14.0, Size.Y - 18.0), Caption(13.0f), Green, 1.0);
		}
	}

	// --- Map: heading up, the plane low in the middle ----------------------------------------------------

	void DrawMap(FHudPaint& Paint, const FVector2D& Size, const FState& S, AUniverseDirector& Director, FScreenMemory& Memory, double Time)
	{
		const terrain::TerrainModel* Terrain = Director.GetTerrain(astro::BodyId::Earth);
		if (!S.bHome || !Terrain || S.RunwayFar > 1.0e8)
		{
			Paint.Text(3, TEXT("NO MAP"), Size * 0.5, Caption(22.0f), Amber, 0.5);
			return;
		}
		const double Range = Memory.Range;
		const FVector2D Me(0.5 * Size.X, 0.70 * Size.Y);
		const double PerMeter = 0.58 * Size.Y / Range;
		const double H = FMath::DegreesToRadians(S.Heading), CosH = FMath::Cos(H), SinH = FMath::Sin(H);
		auto ToScreen = [&](double East, double North) {
			const double DE = East - S.East, DN = North - S.North;
			return Me + FVector2D(DE * CosH - DN * SinH, -(DE * SinH + DN * CosH)) * PerMeter;
		};

		// Land and water, in cells a tenth of the range on a grid fixed to the ground (so they don't swim).
		{
			const double Cell = Range / 10.0, Reach = 1.8 * Range;
			const int32 Step = FMath::RoundToInt32(FMath::Log2(Range));
			const int32 X0 = FMath::FloorToInt32((S.East - Reach) / Cell), X1 = FMath::CeilToInt32((S.East + Reach) / Cell);
			const int32 Y0 = FMath::FloorToInt32((S.North - Reach) / Cell), Y1 = FMath::CeilToInt32((S.North + Reach) / Cell);
			TArray<FVector2f> Points;
			TArray<FLinearColor> Colors;
			TArray<SlateIndex> Indices;
			if (Memory.Water.Num() > 40000)
			{
				Memory.Water.Reset();
			}
			for (int32 X = X0; X <= X1; ++X)
			{
				for (int32 Y = Y0; Y <= Y1; ++Y)
				{
					const double E = (X + 0.5) * Cell, N = (Y + 0.5) * Cell;
					if (FMath::Square(E - S.East) + FMath::Square(N - S.North) > Reach * Reach)
					{
						continue;
					}
					const uint64 Key = (static_cast<uint64>(Step & 0xff) << 56) | (static_cast<uint64>(static_cast<uint32>(X) & 0xfffffff) << 28) |
						static_cast<uint64>(static_cast<uint32>(Y) & 0xfffffff);
					bool* Known = Memory.Water.Find(Key);
					const bool bWater = Known ? *Known : Memory.Water.Add(Key, Terrain->IsWater(PlanetSim::Runway::Place(E, N)));
					const FLinearColor& Color = bWater ? Sea : Land;
					const SlateIndex First = static_cast<SlateIndex>(Points.Num());
					for (const FVector2D& Corner : {FVector2D(-0.5, -0.5), FVector2D(0.5, -0.5), FVector2D(0.5, 0.5), FVector2D(-0.5, 0.5)})
					{
						Points.Add(FVector2f(ToScreen(E + 1.02 * Corner.X * Cell, N + 1.02 * Corner.Y * Cell)));
						Colors.Add(Color);
					}
					Indices.Append({First, static_cast<SlateIndex>(First + 1), static_cast<SlateIndex>(First + 2), First, static_cast<SlateIndex>(First + 2),
						static_cast<SlateIndex>(First + 3)});
				}
			}
			Paint.Mesh(1, MoveTemp(Points), MoveTemp(Colors), MoveTemp(Indices));
		}

		// Range rings round the plane.
		Paint.Circle(2, Me, static_cast<float>(0.5 * Range * PerMeter), DimGreen, 1.5f);
		Paint.Circle(2, Me, static_cast<float>(Range * PerMeter), DimGreen, 1.5f);

		// Where it has been, and where it goes in the next minute.
		if (Memory.Trail.Num() > 1)
		{
			TArray<FVector2f> Trail;
			for (const FVector2D& Point : Memory.Trail)
			{
				Trail.Add(FVector2f(ToScreen(Point.X, Point.Y)));
			}
			Trail.Add(FVector2f(Me));
			Paint.Lines(2, MoveTemp(Trail), Green * 0.45f, 2.0f);
		}
		const double GroundEast = FVector::DotProduct(S.Air.AirVelocityWorld, S.Nav.East), GroundNorth = FVector::DotProduct(S.Air.AirVelocityWorld, S.Nav.North);
		const double GroundSpeed = FMath::Sqrt(GroundEast * GroundEast + GroundNorth * GroundNorth);
		if (GroundSpeed > 5.0)
		{
			for (int32 Dash = 0; Dash < 6; ++Dash)
			{
				const double A = 10.0 * Dash, B = A + 6.0;
				Paint.Line(2, ToScreen(S.East + GroundEast * A, S.North + GroundNorth * A), ToScreen(S.East + GroundEast * B, S.North + GroundNorth * B), Cyan, 2.0f);
			}
		}

		// The runway, the pad and the space center.
		{
			namespace Runway = PlanetSim::Runway;
			const double L = 0.5 * Runway::Length;
			const double Wide = FMath::Max(Runway::Width * PerMeter, 4.0);
			Paint.Line(3, ToScreen(-L, 0.0), ToScreen(L, 0.0), White, static_cast<float>(Wide));
			const FVector2D Beyond = (ToScreen(L, 0.0) - ToScreen(-L, 0.0)).GetSafeNormal() * 16.0;
			Paint.Text(3, TEXT("09"), ToScreen(-L, 0.0) - Beyond + FVector2D(0.0, 6.0), Figures(14.0f), White, 0.5);
			Paint.Text(3, TEXT("27"), ToScreen(L, 0.0) + Beyond + FVector2D(0.0, 6.0), Figures(14.0f), White, 0.5);
			const FVector2D Pad = ToScreen(-Runway::East, -Runway::North);
			Paint.Lines(3, {FVector2f(Pad + FVector2D(0.0, -7.0)), FVector2f(Pad + FVector2D(6.0, 5.0)), FVector2f(Pad + FVector2D(-6.0, 5.0)), FVector2f(Pad + FVector2D(0.0, -7.0))}, Cyan, 2.0f);
			Paint.Text(3, TEXT("PAD"), Pad + FVector2D(10.0, 5.0), Caption(12.0f), Cyan);
			const FVector2D Center = ToScreen(-Runway::East - 1900.0, -Runway::North + 400.0);
			Frame(Paint, 3, Center - FVector2D(5.0, 5.0), Center + FVector2D(5.0, 5.0), Cyan);
			Paint.Text(3, TEXT("BASE"), Center + FVector2D(10.0, 5.0), Caption(12.0f), Cyan);
		}

		// The plane.
		Paint.Line(5, Me + FVector2D(0.0, -11.0), Me + FVector2D(0.0, 10.0), White, 3.0f);
		Paint.Line(5, Me + FVector2D(-10.0, 0.0), Me + FVector2D(10.0, 0.0), White, 3.0f);
		Paint.Line(5, Me + FVector2D(-5.0, 9.0), Me + FVector2D(5.0, 9.0), White, 3.0f);

		// Which way is north, and the figures in the corners.
		{
			const FVector2D Corner(Size.X - 30.0, 34.0), Up(-SinH, -CosH);
			Paint.Line(4, Corner - Up * 13.0, Corner + Up * 13.0, White, 2.0f);
			Paint.Lines(4, {FVector2f(Corner + Up * 13.0 + FVector2D(Up.Y, -Up.X) * 5.0 - Up * 6.0), FVector2f(Corner + Up * 13.0),
				FVector2f(Corner + Up * 13.0 - FVector2D(Up.Y, -Up.X) * 5.0 - Up * 6.0)}, White, 2.0f);
			Paint.Text(4, TEXT("N"), Corner + Up * 26.0 + FVector2D(0.0, 6.0), Caption(13.0f), White, 0.5);
		}
		Paint.Box(4, FVector2D(0.0, 0.0), FVector2D(Size.X, 30.0), Back * 0.9f);
		Paint.Text(5, FString::Printf(TEXT("%.0f KM"), Range / 1000.0), FVector2D(12.0, 22.0), Figures(16.0f), Green);
		Paint.Text(5, FString::Printf(TEXT("HDG %03.0f"), FMath::Fmod(FMath::RoundToDouble(S.Heading), 360.0)), FVector2D(0.5 * Size.X, 22.0), Figures(16.0f), White, 0.5);
		Paint.Box(4, FVector2D(0.0, Size.Y - 28.0), FVector2D(Size.X, 28.0), Back * 0.9f);
		Paint.Text(5, FString::Printf(TEXT("GS %.0f"), GroundSpeed), FVector2D(12.0, Size.Y - 8.0), Figures(16.0f), Green);
		Paint.Text(5, FString::Printf(TEXT("RWY %03.0f° %.1f KM"), S.RunwayBearing, S.RunwayFar / 1000.0), FVector2D(Size.X - 12.0, Size.Y - 8.0),
			Figures(16.0f), White, 1.0);
	}

	// --- Systems: the engine, fuel, wheels and what is out -----------------------------------------------

	void Lamp(FHudPaint& Paint, const FString& Label, const FVector2D& At, const FVector2D& Size, const FLinearColor& Color, bool bLit)
	{
		if (bLit)
		{
			Paint.Box(2, At, Size, Color * 0.22f);
		}
		Frame(Paint, 3, At, At + Size, bLit ? Color : DimGreen, 2.0f);
		// (Smaller letters for a long word, so it stays inside.)
		const float Wide = Paint.Width(Label, Caption(14.0f));
		const float Letters = Wide > Size.X - 10.0 ? 14.0f * static_cast<float>(Size.X - 10.0) / Wide : 14.0f;
		Paint.Text(4, Label, At + FVector2D(0.5 * Size.X, 0.5 * Size.Y + 0.42 * Letters), Caption(Letters), bLit ? Color : DimGreen * 1.6f, 0.5);
	}

	void DrawSystems(FHudPaint& Paint, const FVector2D& Size, const FState& S, const AVessel& Vessel, const FScreenMemory& Memory, double Time)
	{
		const vessel::AirplaneReadings& Now = S.Plane->GetReadings();
		const vessel::AirplaneState& Engine = S.Plane->GetState();
		const bool bFlash = FMath::Fmod(Time * 2.0, 1.0) < 0.62;

		// The engine's speed on a dial (a jet idles at about 60 % of its top speed), the afterburner's light beside it.
		{
			const FVector2D Centre(112.0, 128.0);
			const float Radius = 78.0f;
			const double From = 135.0, Sweep = 270.0, Spool = 0.62 + 0.38 * FMath::Clamp(Engine.spool, 0.0, 1.0);
			Paint.Arc(2, Centre, Radius, From, From + Sweep, DimGreen, 3.0f);
			Paint.Arc(3, Centre, Radius, From, From + Sweep * Spool, Green, 6.0f);
			for (int32 Mark = 0; Mark <= 10; ++Mark)
			{
				const double A = FMath::DegreesToRadians(From + Sweep * 0.1 * Mark);
				const FVector2D Way(FMath::Cos(A), FMath::Sin(A));
				Paint.Line(3, Centre + Way * (Radius - (Mark % 5 == 0 ? 16.0 : 9.0)), Centre + Way * (Radius - 2.0), Green * 0.8f, 2.0f);
			}
			const double Needle = FMath::DegreesToRadians(From + Sweep * Spool);
			Paint.Line(4, Centre, Centre + FVector2D(FMath::Cos(Needle), FMath::Sin(Needle)) * (Radius - 6.0), White, 3.0f);
			Paint.Text(4, FString::Printf(TEXT("%.0f"), 100.0 * Spool), Centre + FVector2D(0.0, 46.0), Figures(24.0f), White, 0.5);
			Paint.Text(4, TEXT("RPM %"), Centre + FVector2D(0.0, 72.0), Caption(13.0f), DimGreen * 2.0f, 0.5);
		}
		Readout(Paint, TEXT("THRUST kN"), FString::Printf(TEXT("%.1f"), Now.thrust / 1000.0), FVector2D(208.0, 40.0), 112.0, White, 0.0);
		Lamp(Paint, TEXT("AFTERBURNER"), FVector2D(208.0, 108.0), FVector2D(112.0, 30.0), Amber, Engine.reheat > 0.05);
		Paint.Text(3, FString::Printf(TEXT("G %.1f"), Now.load), FVector2D(208.0, 176.0), Figures(19.0f), Now.load > 7.0 ? Amber : Green);
		Paint.Text(3, FString::Printf(TEXT("MAX %.1f"), Memory.MaxLoad), FVector2D(208.0, 200.0), Figures(15.0f), Green * 0.8f);

		// Fuel: a column, what is left, and for how long at this rate.
		{
			double Room = 0.0;
			const double Fuel = FuelOnBoard(Vessel, Room);
			const double Share = Room > 0.0 ? FMath::Clamp(Fuel / Room, 0.0, 1.0) : 0.0;
			const FLinearColor Color = Share < 0.15 ? (bFlash ? Red : Red * 0.5f) : Share < 0.3 ? Amber : Green;
			const FVector2D Top(352.0, 40.0), Bottom(392.0, 236.0);
			Frame(Paint, 3, Top, Bottom, Green * 0.7f);
			const double Level = Bottom.Y - (Bottom.Y - Top.Y - 6.0) * Share - 3.0;
			Paint.Box(2, FVector2D(Top.X + 3.0, Level), FVector2D(Bottom.X - Top.X - 6.0, Bottom.Y - 3.0 - Level), Color * 0.75f);
			Paint.Text(3, TEXT("FUEL"), FVector2D(Size.X - 14.0, 54.0), Caption(13.0f), DimGreen * 2.0f, 1.0);
			Paint.Text(3, FString::Printf(TEXT("%.0f"), 10.0 * FMath::RoundToDouble(0.1 * Fuel)), FVector2D(Size.X - 14.0, 86.0), Figures(24.0f), White, 1.0);
			Paint.Text(3, TEXT("kg"), FVector2D(Size.X - 14.0, 106.0), Caption(12.0f), DimGreen * 2.0f, 1.0);
			Paint.Text(3, FString::Printf(TEXT("%.0f %%"), 100.0 * Share), FVector2D(Size.X - 14.0, 140.0), Figures(19.0f), Color, 1.0);
			Paint.Text(3, FString::Printf(TEXT("%.1f kg/s"), Memory.FuelFlow), FVector2D(Size.X - 14.0, 172.0), Figures(15.0f), Green * 0.8f, 1.0);
			if (Memory.FuelFlow > 0.01)
			{
				const double Minutes = Fuel / Memory.FuelFlow / 60.0;
				Paint.Text(3, FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt32(Minutes), FMath::FloorToInt32(FMath::Fmod(Minutes, 1.0) * 60.0)),
					FVector2D(Size.X - 14.0, 202.0), Figures(19.0f), Color, 1.0);
				Paint.Text(3, TEXT("LEFT"), FVector2D(Size.X - 14.0, 222.0), Caption(12.0f), DimGreen * 2.0f, 1.0);
			}
		}

		// Wheels: green when down and locked, amber on the way, red when broken.
		{
			const bool bBroken = S.Plane->bGearBroken;
			const bool bDown = S.Gear > 0.99, bMoving = S.Gear > 0.01 && !bDown;
			const FLinearColor Color = bBroken ? Red : bDown ? Green : Amber;
			const bool bLit = bBroken || bDown || (bMoving && bFlash);
			Paint.Text(3, TEXT("WHEELS"), FVector2D(14.0, 266.0), Caption(13.0f), DimGreen * 2.0f);
			Lamp(Paint, TEXT("NOSE"), FVector2D(52.0, 274.0), FVector2D(64.0, 28.0), Color, bLit);
			Lamp(Paint, TEXT("LEFT"), FVector2D(14.0, 308.0), FVector2D(64.0, 28.0), Color, bLit);
			Lamp(Paint, TEXT("RIGHT"), FVector2D(90.0, 308.0), FVector2D(64.0, 28.0), Color, bLit);
		}
		const FVector2D Cell(112.0, 30.0);
		Lamp(Paint, FString::Printf(TEXT("FLAPS %d"), S.Plane->GetFlaps()), FVector2D(208.0, 274.0), Cell, Green, S.Plane->GetFlaps() > 0);
		Lamp(Paint, TEXT("AIR BRAKE"), FVector2D(208.0, 308.0), Cell, Amber, S.Plane->IsAirBrakeOut());
		Lamp(Paint, TEXT("PARK BRAKE"), FVector2D(328.0, 274.0), Cell, Amber, S.Plane->IsParkingBrakeOn());
		Lamp(Paint, TEXT("HELP OFF"), FVector2D(328.0, 308.0), Cell, Amber, !S.Plane->HasAssist());
		Lamp(Paint, TEXT("STALL"), FVector2D(208.0, 342.0), Cell, Red, Now.stalled > 0.25 && bFlash);
		Lamp(Paint, TEXT("BRAKES"), FVector2D(328.0, 342.0), Cell, Green, S.Plane->IsOnWheels() && S.Plane->GetControls().wheelBrake > 0.1);
	}

	// --- The radio strip: the way home, and the time ------------------------------------------------------

	void DrawRadio(FHudPaint& Paint, const FVector2D& Size, const FState& S, AUniverseDirector& Director)
	{
		const FLinearColor Lcd(0.36f, 1.0f, 0.30f);
		if (S.bHome && S.RunwayFar < 1.0e8)
		{
			Paint.Text(3, FString::Printf(TEXT("RWY %03.0f° %5.1f"), S.RunwayBearing, S.RunwayFar / 1000.0), FVector2D(16.0, 0.43 * Size.Y), Figures(36.0f), Lcd);
		}
		else
		{
			Paint.Text(3, TEXT("NO STATION"), FVector2D(16.0, 0.43 * Size.Y), Figures(36.0f), Lcd * 0.6f);
		}
		const UUniverseSubsystem* Universe = Director.GetGameInstance() ? Director.GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
		FString Clock = Universe ? Universe->GetDateTimeString() : FString();
		int32 Space = INDEX_NONE;
		if (Clock.FindLastChar(TEXT(' '), Space))
		{
			Clock = Clock.Mid(Space + 1);
		}
		Paint.Text(3, TEXT("COM 121.50"), FVector2D(16.0, 0.85 * Size.Y), Figures(28.0f), Lcd * 0.75f);
		Paint.Text(3, Clock + TEXT(" UT"), FVector2D(Size.X - 16.0, 0.85 * Size.Y), Figures(28.0f), Lcd * 0.75f, 1.0);
	}
}

const TCHAR* PlanetSimCockpitScreens::SlotName(EScreen Screen)
{
	switch (Screen)
	{
	case EScreen::Flight: return TEXT("Screen0");
	case EScreen::Map: return TEXT("Screen1");
	case EScreen::Systems: return TEXT("Screen2");
	default: return TEXT("ScreenRadio");
	}
}

FIntPoint PlanetSimCockpitScreens::Pixels(EScreen Screen)
{
	// As wide as the glass (4 by 3, the radio's 110 by 42 mm).
	return Screen == EScreen::Radio ? FIntPoint(512, 196) : FIntPoint(512, 384);
}

double PlanetSimCockpitScreens::MapRange(double RunwayFar, bool bOnGround)
{
	static const double Steps[] = {2000.0, 5000.0, 10000.0, 20000.0, 50000.0, 100000.0};
	for (const double Step : Steps)
	{
		if ((bOnGround || Step >= 5000.0) && RunwayFar < 0.9 * Step)
		{
			return Step;
		}
	}
	return Steps[UE_ARRAY_COUNT(Steps) - 1];
}

double PlanetSimCockpitScreens::FuelOnBoard(const AVessel& Vessel, double& OutRoom)
{
	double Fuel = 0.0;
	OutRoom = 0.0;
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
			OutRoom += Model.Definition(Part).tank ? Model.Definition(Part).tank->capacity[Index] : 0.0;
		}
	}
	return Fuel;
}

void PlanetSimCockpitScreens::Remember(FScreenMemory& Memory, AUniverseDirector& Director, const AVessel& Vessel, double Time)
{
	const FVesselAirplane* Plane = Vessel.GetAirplane();
	if (!Plane)
	{
		return;
	}
	Memory.MaxLoad = Plane->IsOnWheels() ? 1.0 : FMath::Max(Memory.MaxLoad, Plane->GetReadings().load);
	// The jet's fuel flow, steadied over about a second.
	const double Step = FMath::Clamp(Time - Memory.FuelAt, 0.0, 1.0);
	Memory.FuelFlow = FMath::Lerp(Memory.FuelFlow, FMath::Max(Plane->GetReadings().massFlow, 0.0), Step);
	Memory.FuelAt = Time;
	if (Director.GetReferenceBody() != astro::BodyId::Earth)
	{
		return;
	}
	const FAtmosphereState Air = Director.GetAtmosphereState(&Vessel);
	double East = 0.0, North = 0.0;
	PlanetSim::Runway::Locate((Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Director.GetNavVectors(&Vessel).Up)).Normalized(), East, North);
	if (East > 1.0e8)
	{
		return;
	}
	if (Time < Memory.TrailAt)
	{
		Memory.Trail.Reset();
	}
	if (Time - Memory.TrailAt >= 1.5 || Time < Memory.TrailAt)
	{
		// A jump (a new flight, a reload): the old trail no longer leads here.
		if (Memory.Trail.Num() > 0 && FVector2D::Distance(Memory.Trail.Last(), FVector2D(East, North)) > 3000.0)
		{
			Memory.Trail.Reset();
		}
		Memory.Trail.Add(FVector2D(East, North));
		if (Memory.Trail.Num() > 300)
		{
			Memory.Trail.RemoveAt(0);
		}
		Memory.TrailAt = Time;
	}
	Memory.Range = MapRange(FMath::Sqrt(East * East + North * North), Plane->IsOnWheels());
}

void PlanetSimCockpitScreens::Draw(FHudPaint& Paint, EScreen Screen, AUniverseDirector& Director, const AVessel& Vessel, FScreenMemory& Memory, double Time)
{
	using namespace CockpitScreensPrivate;
	if (!Vessel.GetAirplane() || !Vessel.GetHull())
	{
		return;
	}
	const FVector2D Size(Pixels(Screen));
	Paint.Box(0, FVector2D::ZeroVector, Size, Back);
	const FState S = Gather(Director, Vessel);
	switch (Screen)
	{
	case EScreen::Flight: DrawFlight(Paint, Size, S); break;
	case EScreen::Map: DrawMap(Paint, Size, S, Director, Memory, Time); break;
	case EScreen::Systems: DrawSystems(Paint, Size, S, Vessel, Memory, Time); break;
	default: DrawRadio(Paint, Size, S, Director); break;
	}
}

// --- The textures ---------------------------------------------------------------------------------------

UTextureRenderTarget2D* UCockpitScreens::GetTarget(PlanetSimCockpitScreens::EScreen Screen) const
{
	const int32 Index = static_cast<int32>(Screen);
	return Targets.IsValidIndex(Index) ? Targets[Index].Get() : nullptr;
}

bool UCockpitScreens::Bind(AVessel& Vessel)
{
	using namespace PlanetSimCockpitScreens;
	if (Model.IsValid() && Model->GetOwner() == &Vessel)
	{
		return true;
	}
	Model = nullptr;
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Screen.M_Screen"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Base)
	{
		return false;
	}
	TInlineComponentArray<UStaticMeshComponent*> Pieces(&Vessel);
	for (UStaticMeshComponent* Piece : Pieces)
	{
		if (Piece->GetStaticMesh() && Piece->GetMaterialIndex(SlotName(EScreen::Flight)) != INDEX_NONE)
		{
			Model = Piece;
			break;
		}
	}
	if (!Model.IsValid())
	{
		return false;
	}
	if (!Renderer)
	{
		Renderer = new FWidgetRenderer(false);
		Layer = SNew(SHudLayer);
	}
	Targets.SetNum(ScreenCount);
	Materials.SetNum(ScreenCount);
	for (int32 Index = 0; Index < ScreenCount; ++Index)
	{
		const EScreen Screen = static_cast<EScreen>(Index);
		if (!Targets[Index])
		{
			const FIntPoint Size = Pixels(Screen);
			UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(this);
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(Size.X, Size.Y, FSlateApplication::Get().GetRenderer()->GetSlateRecommendedColorFormat(), false);
			Targets[Index] = Target;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetTextureParameterValue(TEXT("Picture"), Targets[Index]);
		Material->SetScalarParameterValue(TEXT("Glow"), Screen == EScreen::Radio ? 1.3f : 1.8f);
		Materials[Index] = Material;
		const int32 Slot = Model->GetMaterialIndex(SlotName(Screen));
		if (Slot != INDEX_NONE)
		{
			Model->SetMaterial(Slot, Material);
		}
		Drawn[Index] = -1.0e9;
	}
	return true;
}

void UCockpitScreens::Update(AUniverseDirector& Director, AVessel& Vessel, double Time)
{
	using namespace PlanetSimCockpitScreens;
	if (!Vessel.GetAirplane())
	{
		return;
	}
	Remember(Memory, Director, Vessel, Time);
	if (CVarCockpitScreens.GetValueOnGameThread() == 0)
	{
		return;
	}
	if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer() || !Bind(Vessel))
	{
		return;
	}
	static constexpr double Every[ScreenCount] = {1.0 / 30.0, 1.0 / 8.0, 1.0 / 8.0, 1.0 / 4.0};
	int32 Done = 0;
	for (int32 Index = 0; Index < ScreenCount && Done < 2; ++Index)
	{
		if (Time - Drawn[Index] < Every[Index] && Time >= Drawn[Index])
		{
			continue;
		}
		const EScreen Screen = static_cast<EScreen>(Index);
		const FIntPoint Size = Pixels(Screen);
		// (About 0.6 ms of the game thread a frame in all, measured at 1080p.)
		Layer->Paint.Begin(1.0f, FVector2D(Size));
		Draw(Layer->Paint, Screen, Director, Vessel, Memory, Time);
		Renderer->DrawWidget(Targets[Index].Get(), Layer.ToSharedRef(), FVector2D(Size), 0.0f);
		Layer->Paint.Clear();
		Drawn[Index] = Time;
		++Done;
	}
}

void UCockpitScreens::BeginDestroy()
{
	if (Renderer)
	{
		BeginCleanup(Renderer);
		Renderer = nullptr;
	}
	Layer.Reset();
	Super::BeginDestroy();
}
