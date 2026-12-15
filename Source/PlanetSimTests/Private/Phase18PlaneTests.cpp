// Phase 18 tests: planes in the game. The FC-1's data is what the flight model's own tests fly; the
// flight stick's shaping and choice; and, with a made-up stick, parking on the runway, a take-off
// with the wheels going up, and a landing from 5 km out that stops on the runway.
#include "FlightTestUtils.h"

#include "Algo/Reverse.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Tests/AutomationEditorCommon.h"

#include "Flight/FlightStick.h"
#include "Flight/GameSettings.h"
#include "Flight/OrbitCameraComponent.h"
#include "Planets/Runway.h"
#include "ProceduralMeshComponent.h"
#include "UI/CockpitHud.h"
#include "UI/CockpitScreens.h"
#include "UI/HudDraw.h"
#include "Universe/AstroConversions.h"
#include "Vessels/VesselAirplane.h"
#include "Vessels/VesselData.h"
#include "VesselCore/AirplaneTestData.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase18TestsPrivate
{
	using PlanetSimStick::FReading;

	FReading Stick(double Right, double Back, double Twist, double Throttle, uint32 Buttons = 0)
	{
		FReading Reading;
		Reading.bConnected = true;
		Reading.Name = TEXT("test stick");
		Reading.Right = static_cast<float>(Right);
		Reading.Back = static_cast<float>(Back);
		Reading.Twist = static_cast<float>(Twist);
		Reading.Throttle = static_cast<float>(Throttle);
		Reading.Buttons = Buttons;
		return Reading;
	}

	// Where the active plane is and how it goes: metres along and left of the runway, height above it, m/s.
	struct FPlace
	{
		double Along = 0.0, Left = 0.0, Height = 0.0, Speed = 0.0, Climb = 0.0, Bank = 0.0, Heading = 0.0, Drift = 0.0;
	};
	FPlace Where(AUniverseDirector& Director)
	{
		const AVessel& Vessel = *Director.GetActiveVesselActor();
		const FAtmosphereState Air = Director.GetAtmosphereState(&Vessel);
		const FVector Up = (Vessel.GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal();
		FPlace Place;
		const astro::Vec3d Direction = (Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized();
		PlanetSim::Runway::Locate(Direction, Place.Along, Place.Left);
		double Stands = 0.0;
		for (const vessel::Airplane::Wheel& Wheel : Vessel.GetAirplane()->GetPlane().Wheels())
		{
			Stands = Wheel.contact.x - Vessel.GetMassProperties().centerOfMass.x;
		}
		Place.Height = Air.Altitude - PlanetSim::Runway::Height - PlanetSim::Runway::Lift - Stands;
		Place.Speed = Air.AirVelocityWorld.Size();
		Place.Climb = Air.AirVelocityWorld | Up;
		const FTransform& Hull = Vessel.GetHull()->GetComponentTransform();
		const FVector Belly = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal({1.0, 0.0, 0.0})), Left = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal({0.0, 1.0, 0.0}));
		Place.Bank = FMath::Atan2(Left | Up, -(Belly | Up));
		const astro::Vec3d Nose = Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Vessel.GetNoseDirection()), Going = Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Air.AirVelocityWorld);
		const astro::Vec3d Along = PlanetSim::Runway::AlongIt(), Aside = astro::Cross(Direction, Along).Normalized();
		Place.Heading = FMath::Atan2(-astro::Dot(Nose, Aside), astro::Dot(Nose, Along));  // + right of the runway's
		Place.Drift = astro::Dot(Going, Aside);                                             // m/s to the left
		return Place;
	}

	// Keeps to the runway's middle line: banks in the air, steers on the ground.
	void KeepMiddle(const FPlace& Place, bool bGround, FReading& Out)
	{
		const double Wanted = FMath::Clamp(Place.Left * 0.12, -6.0, 6.0);  // m/s to the right
		const double Off = Wanted + Place.Drift;
		if (bGround)
		{
			Out.Twist = static_cast<float>(FMath::Clamp(Off * 0.10 - Place.Heading * 3.0, -0.6, 0.6));
			Out.Right = 0.0f;
		}
		else
		{
			Out.Right = static_cast<float>(FMath::Clamp((FMath::Clamp(Off * 0.03, -0.25, 0.25) - Place.Bank) * 1.5, -0.6, 0.6));
		}
	}

	class FLetGoOfStick : public IAutomationLatentCommand
	{
	public:
		virtual bool Update() override
		{
			PlanetSimStick::Pretend({});
			return true;
		}
	};

	void StartPlane(FAutomationTestBase* Test)
	{
		StartFlight();
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(Test, [](AUniverseDirector& Director) {
			Director.GetActiveVesselActor()->PsCraft(TEXT("FC-1"));
			return true;
		}));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneDataTest, "PlanetSim.Plane.DataIsWhatTheTestsFly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneDataTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("planes.json loads"), PlanetSim::LoadPartCatalogFile(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"), TEXT("planes.json")), Catalog, Error)))
	{
		AddError(Error);
		return false;
	}
	const vessel::PartDefinition* Game = Catalog.Find("plane_fc1");
	const vessel::PartCatalog Tests = airplanetest::Catalog();
	const vessel::PartDefinition& Test = *Tests.Find("plane_fc1");
	if (!TestTrue(TEXT("the FC-1 has wings"), Game && Game->airframe.has_value()))
	{
		return false;
	}
	auto Same = [this](const TCHAR* What, double A, double B) {
		TestTrue(FString::Printf(TEXT("%s: %g and %g"), What, A, B), FMath::IsNearlyEqual(A, B, 1.0e-6 * FMath::Max(1.0, FMath::Abs(B))));
	};
	auto SamePlace = [&Same](const TCHAR* What, const astro::Vec3d& A, const astro::Vec3d& B) { Same(What, (A - B).Length(), 0.0); };
	const vessel::AirframeModule &A = *Game->airframe, &B = *Test.airframe;
	Same(TEXT("dry mass"), Game->dryMass, Test.dryMass);
	Same(TEXT("fuel"), Game->tank->capacity[static_cast<size_t>(vessel::Resource::RP1)], Test.tank->capacity[static_cast<size_t>(vessel::Resource::RP1)]);
	Same(TEXT("crash speed"), Game->crashTolerance, Test.crashTolerance);
	if (!TestEqual(TEXT("wings"), static_cast<int32>(A.wings.size()), static_cast<int32>(B.wings.size())) || !TestEqual(TEXT("wheels"), static_cast<int32>(A.wheels.size()), static_cast<int32>(B.wheels.size())) ||
		!TestEqual(TEXT("masses"), static_cast<int32>(A.masses.size()), static_cast<int32>(B.masses.size())) || !TestTrue(TEXT("a jet"), A.jet.has_value()))
	{
		return false;
	}
	for (size_t Index = 0; Index < B.wings.size(); ++Index)
	{
		const vessel::WingModule &One = A.wings[Index], &Two = B.wings[Index];
		SamePlace(TEXT("wing root"), One.root, Two.root);
		SamePlace(TEXT("wing tip"), One.tip, Two.tip);
		Same(TEXT("root chord"), One.rootChord, Two.rootChord);
		Same(TEXT("tip chord"), One.tipChord, Two.tipChord);
		Same(TEXT("strips"), One.strips, Two.strips);
		Same(TEXT("most lift"), One.maxLift, Two.maxLift);
		Same(TEXT("both sides"), One.mirrored, Two.mirrored);
		if (TestEqual(TEXT("control surfaces"), static_cast<int32>(One.controls.size()), static_cast<int32>(Two.controls.size())))
		{
			for (size_t Each = 0; Each < Two.controls.size(); ++Each)
			{
				const vessel::ControlSurface &First = One.controls[Each], &Second = Two.controls[Each];
				TestTrue(TEXT("kind of control surface"), First.kind == Second.kind);
				Same(TEXT("from"), First.from, Second.from);
				Same(TEXT("to"), First.to, Second.to);
				Same(TEXT("chord"), First.chord, Second.chord);
				Same(TEXT("up"), First.up, Second.up);
				Same(TEXT("down"), First.down, Second.down);
				Same(TEXT("rate"), First.rate, Second.rate);
				Same(TEXT("roll share"), First.rollShare, Second.rollShare);
				Same(TEXT("flap share"), First.flapShare, Second.flapShare);
			}
		}
	}
	for (size_t Index = 0; Index < B.wheels.size(); ++Index)
	{
		const vessel::WheelModule &One = A.wheels[Index], &Two = B.wheels[Index];
		SamePlace(TEXT("wheel"), One.contact, Two.contact);
		Same(TEXT("wheel load"), One.load, Two.load);
		Same(TEXT("wheel give"), One.give, Two.give);
		Same(TEXT("wheel travel"), One.travel, Two.travel);
		Same(TEXT("wheel steering"), One.steer, Two.steer);
		Same(TEXT("wheel brake"), One.brake, Two.brake);
		Same(TEXT("wheel radius"), One.radius, Two.radius);
	}
	for (size_t Index = 0; Index < B.masses.size(); ++Index)
	{
		Same(TEXT("lump"), A.masses[Index].mass, B.masses[Index].mass);
		SamePlace(TEXT("lump's place"), A.masses[Index].position, B.masses[Index].position);
		SamePlace(TEXT("lump's size"), A.masses[Index].size, B.masses[Index].size);
	}
	Same(TEXT("dry thrust"), A.jet->dryThrust, B.jet->dryThrust);
	Same(TEXT("thrust with the afterburner"), A.jet->reheatThrust, B.jet->reheatThrust);
	SamePlace(TEXT("jet"), A.jet->point, B.jet->point);
	SamePlace(TEXT("fuel's place"), A.fuel.position, B.fuel.position);
	TestTrue(TEXT("a pilot's eye"), A.eye.has_value());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneHudTest, "PlanetSim.Plane.HeadUpDisplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneHudTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	PlanetSim::LoadPartCatalogFile(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"), TEXT("planes.json")), Catalog, Error);
	const vessel::PartDefinition* Plane = Catalog.Find("plane_fc1");
	if (!TestTrue(TEXT("the FC-1 has a glass for its display, and an eye behind it"), Plane && Plane->airframe && Plane->airframe->hud.size() == 4 && Plane->airframe->eye))
	{
		return false;
	}
	// Seen from the eye (degrees right of and above the nose): it reaches over the nose's line and well below it,
	// where the plane goes when it comes in to land.
	const vessel::AirframeModule& Frame = *Plane->airframe;
	double Low = 90.0, High = -90.0, Narrow = 90.0;
	for (const astro::Vec3d& Corner : Frame.hud)
	{
		const astro::Vec3d Way = Corner - *Frame.eye;
		TestTrue(TEXT("the glass is ahead of the eye"), Way.z > 0.3 && Way.z < 1.0);
		const double El = FMath::RadiansToDegrees(FMath::Atan2(-Way.x, Way.z)), Az = FMath::RadiansToDegrees(FMath::Atan2(-Way.y, Way.z));
		Low = FMath::Min(Low, El);
		High = FMath::Max(High, El);
		Narrow = FMath::Min(Narrow, FMath::Abs(Az));
	}
	TestTrue(FString::Printf(TEXT("from %.1f to %.1f degrees up, 4 above the nose and 9 below at least"), Low, High), High > 4.0 && Low < -9.0);
	TestTrue(FString::Printf(TEXT("%.1f degrees either side"), Narrow), Narrow > 7.5);
	TestTrue(TEXT("lower left, lower right, upper right, upper left"), Frame.hud[0].y > Frame.hud[1].y && Frame.hud[3].y > Frame.hud[2].y && Frame.hud[0].x > Frame.hud[3].x);

	// Lines are cut at the glass's rim, whichever way round it is given.
	TArray<FVector2D> Square = {FVector2D(0.0, 0.0), FVector2D(10.0, 0.0), FVector2D(10.0, 10.0), FVector2D(0.0, 10.0)};
	for (int32 Round = 0; Round < 2; ++Round)
	{
		FVector2D A(-5.0, 5.0), B(15.0, 5.0);
		TestTrue(TEXT("a line across is kept"), PlanetSimCockpitHud::Clip(Square, A, B));
		TestTrue(TEXT("from rim to rim"), A.Equals(FVector2D(0.0, 5.0), 1e-9) && B.Equals(FVector2D(10.0, 5.0), 1e-9));
		FVector2D C(2.0, 3.0), D(4.0, 6.0);
		TestTrue(TEXT("one inside is left as it is"), PlanetSimCockpitHud::Clip(Square, C, D) && C.Equals(FVector2D(2.0, 3.0)) && D.Equals(FVector2D(4.0, 6.0)));
		FVector2D E(-5.0, -1.0), F(15.0, -1.0);
		TestFalse(TEXT("one outside is gone"), PlanetSimCockpitHud::Clip(Square, E, F));
		FVector2D G(-5.0, 6.0), H(4.0, 15.0);
		TestFalse(TEXT("one past a corner is gone"), PlanetSimCockpitHud::Clip(Square, G, H));
		TestTrue(TEXT("inside by its distance from the rim"), FMath::IsNearlyEqual(PlanetSimCockpitHud::Inside(Square, FVector2D(3.0, 5.0)), 3.0) &&
			PlanetSimCockpitHud::Inside(Square, FVector2D(-1.0, 5.0)) < 0.0);
		Algo::Reverse(Square);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneHeadTest, "PlanetSim.Plane.HeadMoves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneHeadTest::RunTest(const FString& Parameters)
{
	constexpr double G = 9.80665;
	FHeadMotion Head;
	for (int32 Frame = 0; Frame < 180; ++Frame)
	{
		Head.Step(FVector(-G, 0.0, 0.0), 1.0 / 60.0);
	}
	TestTrue(TEXT("still at 1 g"), Head.Offset.Size() < 1e-6);
	// A pull of 5 g, at 30 frames a second: the head sinks about 4 cm, and nods past it first.
	double Deepest = 0.0;
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		Head.Step(FVector(-5.0 * G, 0.0, 0.0), 1.0 / 30.0);
		Deepest = FMath::Max(Deepest, Head.Offset.X);
	}
	TestTrue(FString::Printf(TEXT("down %.1f cm at 5 g"), 100.0 * Head.Offset.X), Head.Offset.X > 0.03 && Head.Offset.X < 0.045);
	TestTrue(FString::Printf(TEXT("first down to %.1f cm"), 100.0 * Deepest), Deepest > Head.Offset.X + 0.003);
	// Let go: it comes back up, a little past where it rests, and settles.
	double Highest = 0.0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Head.Step(FVector(-G, 0.0, 0.0), 1.0 / 60.0);
		Highest = FMath::Min(Highest, Head.Offset.X);
	}
	TestTrue(FString::Printf(TEXT("bobs %.1f mm up"), -1000.0 * Highest), Highest < -0.002);
	TestTrue(FString::Printf(TEXT("and settles: %.2f mm"), 1000.0 * Head.Offset.Size()), Head.Offset.Size() < 0.0015);
	// The jet pushes: back. A push to the left: to the right. Never out of the helmet's room, nor unstable at a long frame.
	Head.Reset();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Head.Step(FVector(-G, 0.5 * G, 1.2 * G), 1.0 / 60.0);
	}
	TestTrue(TEXT("back and to the right"), Head.Offset.Z < -0.015 && Head.Offset.Y < -0.007);
	Head.Reset();
	for (int32 Frame = 0; Frame < 20; ++Frame)
	{
		Head.Step(FVector(-9.0 * G, -3.0 * G, 3.0 * G), 0.25);
		Head.Kick(FVector(5.0, -5.0, 5.0));
	}
	TestTrue(TEXT("kept in the cockpit"), FMath::Abs(Head.Offset.X) <= 0.08 && FMath::Abs(Head.Offset.Y) <= 0.06 && FMath::Abs(Head.Offset.Z) <= 0.05 && !Head.Offset.ContainsNaN());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneScreensTest, "PlanetSim.Plane.CockpitScreens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneScreensTest::RunTest(const FString& Parameters)
{
	using namespace Phase18TestsPrivate;
	using namespace PlanetSimCockpitScreens;
	TestEqual(TEXT("on the runway the map shows 2 km"), MapRange(1500.0, true), 2000.0);
	TestEqual(TEXT("in the air it starts at 5 km"), MapRange(1500.0, false), 5000.0);
	TestEqual(TEXT("the runway 30 km away: 50 km"), MapRange(30000.0, false), 50000.0);
	TestEqual(TEXT("farther than 100 km: 100 km"), MapRange(4.0e5, false), 100000.0);

	StartPlane(this);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel& Vessel = *Director.GetActiveVesselActor();
		if (!TestNotNull(TEXT("it flies like a plane"), Vessel.GetAirplane()))
		{
			return true;
		}
		// The panel's model: four screens, and no mirrors on the canopy bow any more.
		const UStaticMeshComponent* Panel = nullptr;
		TInlineComponentArray<UStaticMeshComponent*> Pieces(&Vessel);
		for (const UStaticMeshComponent* Piece : Pieces)
		{
			if (Piece->GetStaticMesh() && Piece->GetMaterialIndex(SlotName(EScreen::Flight)) != INDEX_NONE)
			{
				Panel = Piece;
			}
		}
		if (TestNotNull(TEXT("the FC-1's model has its screens"), Panel))
		{
			for (int32 Index = 0; Index < ScreenCount; ++Index)
			{
				TestTrue(FString::Printf(TEXT("slot %s"), SlotName(static_cast<EScreen>(Index))), Panel->GetMaterialIndex(SlotName(static_cast<EScreen>(Index))) != INDEX_NONE);
			}
			// (A re-import keeps a slot that is no longer used: nothing may be drawn with it.)
			const int32 Mirror = Panel->GetMaterialIndex(TEXT("Mirror"));
			int32 Mirrors = 0;
			const FStaticMeshRenderData* Data = Panel->GetStaticMesh()->GetRenderData();
			if (Mirror != INDEX_NONE && Data)
			{
				for (const FStaticMeshLODResources& Level : Data->LODResources)
				{
					for (const FStaticMeshSection& Section : Level.Sections)
					{
						Mirrors += Section.MaterialIndex == Mirror && Section.NumTriangles > 0 ? 1 : 0;
					}
				}
			}
			TestEqual(TEXT("no mirrors"), Mirrors, 0);
		}

		// Each screen draws something, the map has the runway in reach, and the fuel adds up.
		FScreenMemory Memory;
		Remember(Memory, Director, Vessel, 10.0);
		TestEqual(TEXT("on the runway the map is at 2 km"), Memory.Range, 2000.0);
		TestEqual(TEXT("the trail starts where it stands"), Memory.Trail.Num(), 1);
		double Room = 0.0;
		const double Fuel = FuelOnBoard(Vessel, Room);
		TestTrue(FString::Printf(TEXT("fuel on board (%.0f of %.0f kg)"), Fuel, Room), Fuel > 100.0 && Fuel <= Room + 1.0);
		for (int32 Index = 0; Index < ScreenCount; ++Index)
		{
			FHudPaint Paint;
			const EScreen Screen = static_cast<EScreen>(Index);
			Paint.Begin(1.0f, FVector2D(Pixels(Screen)));
			Draw(Paint, Screen, Director, Vessel, Memory, 10.0);
			TestTrue(FString::Printf(TEXT("%s draws (%d things)"), SlotName(Screen), Paint.Count()), Paint.Count() > (Screen == EScreen::Radio ? 3 : 20));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStickShapeTest, "PlanetSim.Stick.ShapeAndChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStickShapeTest::RunTest(const FString& Parameters)
{
	using namespace PlanetSimStick;
	TestEqual(TEXT("nothing in the middle"), Shape(0.029f, 0.03f, 0.35f), 0.0f);
	TestEqual(TEXT("all the way"), Shape(1.0f, 0.03f, 0.35f), 1.0f, 1.0e-5f);
	TestEqual(TEXT("all the way back"), Shape(-1.0f, 0.03f, 1.0f), -1.0f, 1.0e-5f);
	float Last = -1.1f;
	for (int32 Step = -100; Step <= 100; ++Step)
	{
		const float Value = Shape(Step / 100.0f, 0.05f, 0.5f);
		if (Value < Last - 1.0e-6f || !FMath::IsNearlyEqual(Value, -Shape(-Step / 100.0f, 0.05f, 0.5f), 1.0e-5f))
		{
			AddError(FString::Printf(TEXT("not steady or not the same both ways at %d %%"), Step));
			break;
		}
		Last = Value;
	}
	TestTrue(TEXT("finer near the middle"), Shape(0.3f, 0.0f, 0.6f) < 0.2f);

	FPlanetSimSettings Settings;
	Settings.bStick = true;
	Settings.bStickTwist = true;
	Settings.bStickInvertPitch = Settings.bStickInvertThrottle = false;
	const FVector Ways = Steering(Phase18TestsPrivate::Stick(1.0, 1.0, 1.0, 0.25), Settings);
	TestTrue(TEXT("pulled, pushed right and twisted right: nose up, right wing down, nose right"), Ways.Equals(FVector(1.0, 1.0, 1.0), 1.0e-4));
	TestEqual(TEXT("lever"), Throttle(Phase18TestsPrivate::Stick(0.0, 0.0, 0.0, 0.5), Settings), 0.5f, 0.03f);
	Settings.bStickInvertPitch = Settings.bStickInvertThrottle = true;
	Settings.bStickTwist = false;
	const FVector Others = Steering(Phase18TestsPrivate::Stick(0.0, 1.0, 1.0, 0.25), Settings);
	TestTrue(TEXT("the other way round, without the twist"), Others.Equals(FVector(-1.0, 0.0, 0.0), 1.0e-4));
	TestEqual(TEXT("lever the other way round"), Throttle(Phase18TestsPrivate::Stick(0.0, 0.0, 0.0, 1.0), Settings), 0.0f, 1.0e-4f);
	TestEqual(TEXT("no lever"), Throttle(Phase18TestsPrivate::Stick(0.0, 0.0, 0.0, -1.0), Settings), -1.0f);
	TestTrue(TEXT("no stick, no steering"), Steering(FReading(), Settings).IsZero());

	constexpr uint8 Joystick = 0x14, Gamepad = 0x15, Driving = 0x16, Flight = 0x17, FirstPerson = 0x18;
	const int32 Airbus = Suits(Joystick, 0x044F, 0x0405, 4, true, true, true, TEXT("T.A320 Pilot"));
	const int32 StickX = Suits(Joystick, 0x044F, 0xB106, 4, true, true, true, TEXT("T.Flight Stick X"));
	TestTrue(TEXT("the Airbus stick, whatever Windows takes it for"), Airbus > 0 && Suits(Flight, 0x044F, 0x0405, 4, true, true, true, TEXT("T.A320 Pilot")) > 0 &&
		Suits(FirstPerson, 0x044F, 0x0405, 4, true, true, true, TEXT("T.A320 Pilot")) > 0);
	TestTrue(TEXT("the T.Flight Stick X"), StickX > 0);
	TestTrue(TEXT("no wheel"), Suits(Driving, 0x046D, 0xC266, 4, false, true, true, TEXT("G923 Racing Wheel")) < 0);
	TestTrue(TEXT("no pads"), Suits(Gamepad, 0x045E, 0x02EA, 5, true, true, true, TEXT("Controller (Xbox One For Windows)")) < 0 && Suits(Joystick, 0x054C, 0x0CE6, 6, true, true, true, TEXT("Wireless Controller")) < 0);
	TestTrue(TEXT("no keyboard"), Suits(Joystick, 0x8089, 0x0009, 4, true, true, true, TEXT("Keyboard")) < 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneParkedTest, "PlanetSim.Plane.StandsOnTheRunway",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneParkedTest::RunTest(const FString& Parameters)
{
	using namespace Phase18TestsPrivate;
	StartPlane(this);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(5.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const FVesselAirplane* Plane = Director.GetActiveVesselActor()->GetAirplane();
		if (!TestNotNull(TEXT("it flies like a plane"), Plane))
		{
			return true;
		}
		const FPlace Place = Where(Director);
		TestEqual(TEXT("wheels on the ground"), Plane->GetReadings().wheelsDown, 3);
		TestTrue(FString::Printf(TEXT("stands still (%.3f m/s)"), Place.Speed), Place.Speed < 0.03);
		TestTrue(FString::Printf(TEXT("on the paving (%.3f m)"), Place.Height), FMath::Abs(Place.Height) < 0.05);
		TestTrue(FString::Printf(TEXT("150 m in, in the middle (%.1f, %.2f)"), Place.Along, Place.Left), FMath::Abs(Place.Along + 1350.0) < 1.0 && FMath::Abs(Place.Left) < 0.3);
		TestTrue(FString::Printf(TEXT("level (%.2f deg)"), FMath::RadiansToDegrees(Place.Bank)), FMath::Abs(Place.Bank) < 0.01);
		TestTrue(TEXT("down the runway"), FMath::Abs(Place.Heading) < 0.01);
		TestTrue(TEXT("nothing broken"), !Plane->bGearBroken && !Director.IsCrashed());
		TestTrue(TEXT("parking brake on, flaps for take-off"), Plane->IsParkingBrakeOn() && Plane->GetFlaps() == 1);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneTakeoffTest, "PlanetSim.Plane.TakesOffWithTheStick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneTakeoffTest::RunTest(const FString& Parameters)
{
	using namespace Phase18TestsPrivate;
	StartPlane(this);
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector&) {
		PlanetSimStick::Pretend(Stick(0.0, 0.0, 0.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	struct FRun
	{
		double Lifted = 0.0, Most = 0.0, Told = 0.0;
		bool bGearUp = false;
	};
	TSharedRef<FRun> Run = MakeShared<FRun>();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Run](AUniverseDirector& Director) {
		AVessel& Vessel = *Director.GetActiveVesselActor();
		FVesselAirplane& Plane = *Vessel.GetAirplane();
		const FPlace Place = Where(Director);
		const bool bGround = Plane.IsOnWheels();
		Run->Most = bGround ? FMath::Max(Run->Most, FMath::Abs(Place.Left)) : Run->Most;
		if (Place.Along > Run->Told - 1350.0)
		{
			AddInfo(FString::Printf(TEXT("at %.0f m: %.1f m left, drifting %.2f m/s left, nose %.2f deg right, bank %.2f deg, %.0f m/s, %.1f m up, %d wheels"), Place.Along + 1350.0, Place.Left, Place.Drift,
				FMath::RadiansToDegrees(Place.Heading), FMath::RadiansToDegrees(Place.Bank), Place.Speed, Place.Height, Plane.GetReadings().wheelsDown));
			Run->Told += 100.0;
		}
		FReading Hands = Stick(0.0, bGround ? (Place.Speed > 65.0 ? 0.5 : 0.0) : FMath::Clamp((15.0 - Place.Climb) * 0.15, -0.4, 0.6), 0.0, 1.0);
		KeepMiddle(Place, bGround, Hands);
		if (Run->Lifted == 0.0 && !bGround && Place.Speed > 50.0)
		{
			Run->Lifted = Place.Along + 1350.0;
		}
		if (Place.Height > 25.0 && !Run->bGearUp)
		{
			Hands.Buttons = 1u << 4;  // the gear's button
			Run->bGearUp = true;
		}
		PlanetSimStick::Pretend(Hands);
		if (Director.IsCrashed() || Plane.bGearBroken)
		{
			AddError(FString::Printf(TEXT("broken at %.0f m along, %.0f m up, %.0f m/s"), Place.Along, Place.Height, Place.Speed));
			return true;
		}
		if (Place.Height < 150.0)
		{
			return false;
		}
		TestTrue(FString::Printf(TEXT("off the ground after %.0f m"), Run->Lifted), Run->Lifted > 150.0 && Run->Lifted < 800.0);
		TestTrue(FString::Printf(TEXT("%.1f m off the middle at most"), Run->Most), Run->Most < 5.0);
		TestFalse(TEXT("wheels going up"), Vessel.AreLegsDown());
		TestFalse(TEXT("parking brake let go by itself"), Plane.IsParkingBrakeOn());
		TestTrue(TEXT("afterburner"), Plane.GetState().reheat > 0.9);
		return true;
	}, 90.0));
	ADD_LATENT_AUTOMATION_COMMAND(FLetGoOfStick());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneSaveTest, "PlanetSim.Plane.SavesAndCrashes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneSaveTest::RunTest(const FString& Parameters)
{
	using namespace Phase18TestsPrivate;
	static const FString Name = TEXT("plane_test");
	StartPlane(this);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		PlanetSimStick::Pretend(Stick(0.0, 0.0, 0.0, -1.0));
		Director.RestartPlane(AUniverseDirector::EPlaneStart::Air);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4.0f));
	struct FBefore
	{
		FPlace Place;
		double Spool = 0.0, Fuel = 0.0;
	};
	TSharedRef<FBefore> Before = MakeShared<FBefore>();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Before](AUniverseDirector& Director) {
		AVessel& Vessel = *Director.GetActiveVesselActor();
		Vessel.GetAirplane()->SetAirBrake(true);
		Vessel.GetAirplane()->SetFlaps(1);
		Before->Place = Where(Director);
		Before->Spool = Vessel.GetAirplane()->GetState().spool;
		Before->Fuel = Vessel.GetModel().ResourceTotal(vessel::Resource::RP1);
		TestTrue(FString::Printf(TEXT("flies by itself (%.0f m, %.0f m/s, spool %.2f)"), Before->Place.Height, Before->Place.Speed, Before->Spool),
			Before->Place.Height > 850.0 && Before->Place.Height < 1150.0 && Before->Place.Speed > 150.0 && Before->Spool > 0.3);
		TestTrue(TEXT("saves"), Director.SaveGame(Name));
		Director.RestartPlane(AUniverseDirector::EPlaneStart::Runway);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Before](AUniverseDirector& Director) {
		TestTrue(TEXT("loads"), Director.LoadGame(Name));
		const AVessel& Vessel = *Director.GetActiveVesselActor();
		const FVesselAirplane* Plane = Vessel.GetAirplane();
		if (!TestNotNull(TEXT("still a plane"), Plane))
		{
			return true;
		}
		const FPlace Place = Where(Director);
		TestTrue(FString::Printf(TEXT("where it was (%.1f, %.1f, %.1f)"), Place.Along - Before->Place.Along, Place.Left - Before->Place.Left, Place.Height - Before->Place.Height),
			FMath::Abs(Place.Along - Before->Place.Along) < 1.0 && FMath::Abs(Place.Left - Before->Place.Left) < 1.0 && FMath::Abs(Place.Height - Before->Place.Height) < 1.0);
		TestEqual(TEXT("as fast"), Place.Speed, Before->Place.Speed, 0.5);
		TestTrue(TEXT("air brake, flaps, wheels and engine as they were"), Plane->IsAirBrakeOut() && Plane->GetFlaps() == 1 && !Vessel.AreLegsDown() &&
			FMath::IsNearlyEqual(Plane->GetState().spool, Before->Spool, 0.05));
		TestEqual(TEXT("fuel"), Vessel.GetModel().ResourceTotal(vessel::Resource::RP1), Before->Fuel, 1.0);
		Vessel.GetAirplane()->SetAirBrake(false);
		return true;
	}));
	// Into the ground: that is the end of it, and a fresh one stands on the runway.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		PlanetSimStick::Pretend(Stick(0.0, -1.0, 0.0, -1.0));
		return Director.IsCrashed();
	}, 60.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		PlanetSimStick::Pretend(Stick(0.0, 0.0, 0.0, -1.0));
		Director.RestartPlane(AUniverseDirector::EPlaneStart::Runway);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const FVesselAirplane* Plane = Director.GetActiveVesselActor()->GetAirplane();
		TestTrue(TEXT("a fresh plane on its wheels"), Plane && Plane->GetReadings().wheelsDown == 3 && !Plane->bGearBroken && !Director.IsCrashed());
		IFileManager::Get().Delete(*AUniverseDirector::GetSavePath(Name));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FLetGoOfStick());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaneLandingTest, "PlanetSim.Plane.LandsWithTheStick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlaneLandingTest::RunTest(const FString& Parameters)
{
	using namespace Phase18TestsPrivate;
	StartPlane(this);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		PlanetSimStick::Pretend(Stick(0.0, 0.0, 0.0, 0.4));
		Director.RestartPlane(AUniverseDirector::EPlaneStart::Approach);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	struct FRun
	{
		double Touched = 0.0, Sinking = 0.0;
		bool bBraked = false;
	};
	TSharedRef<FRun> Run = MakeShared<FRun>();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Run](AUniverseDirector& Director) {
		AVessel& Vessel = *Director.GetActiveVesselActor();
		FVesselAirplane& Plane = *Vessel.GetAirplane();
		const FPlace Place = Where(Director);
		const bool bDown = Run->Touched != 0.0;
		FReading Hands = Stick(0.0, 0.0, 0.0, 0.0);
		if (!bDown)
		{
			const double Path = FMath::Max(-1200.0 - Place.Along, 0.0) * FMath::Tan(FMath::DegreesToRadians(3.0));  // m up, where it should be
			const double Climb = Place.Height > 14.0 ? FMath::Clamp(-4.0 + (Path - Place.Height) * 0.15, -8.0, 2.0) : -0.4 - 0.22 * FMath::Max(Place.Height, 0.0);
			Hands.Back = static_cast<float>(FMath::Clamp((Climb - Place.Climb) * 0.3, -0.6, 0.8));
			Hands.Throttle = static_cast<float>(Place.Height < 3.0 ? 0.0 : FMath::Clamp(0.30 + (74.0 - Place.Speed) * 0.08, 0.0, 0.86));
		}
		else
		{
			Hands.Buttons = Plane.GetReadings().wheelsDown == 3 ? 1u : 0u;  // wheel brakes, held
			if (!Run->bBraked)
			{
				Hands.Buttons |= 1u << 1;  // air brake
				Run->bBraked = true;
			}
		}
		KeepMiddle(Place, bDown, Hands);
		PlanetSimStick::Pretend(Hands);
		if (!bDown && Plane.IsOnWheels())
		{
			Run->Touched = Place.Along;
			Run->Sinking = -Place.Climb;
		}
		if (Director.IsCrashed() || Plane.bGearBroken)
		{
			AddError(FString::Printf(TEXT("broken at %.0f m along, %.1f m aside, %.1f m up, %.0f m/s, sinking %.1f"), Place.Along, Place.Left, Place.Height, Place.Speed, -Place.Climb));
			return true;
		}
		if (!bDown || Place.Speed > 0.1)
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("touched down at %.0f m, sinking %.1f m/s; stopped at %.0f m, %.1f m aside"), Run->Touched, Run->Sinking, Place.Along, Place.Left));
		TestTrue(FString::Printf(TEXT("touched the runway near its marks (%.0f m)"), Run->Touched), Run->Touched > -1500.0 && Run->Touched < -500.0);
		TestTrue(FString::Printf(TEXT("softly (%.1f m/s)"), Run->Sinking), Run->Sinking < 3.0);
		TestTrue(FString::Printf(TEXT("stopped on the runway (%.0f, %.1f)"), Place.Along, Place.Left), Place.Along < 1400.0 && FMath::Abs(Place.Left) < 20.0);
		TestEqual(TEXT("on all its wheels"), Plane.GetReadings().wheelsDown, 3);
		return true;
	}, 180.0));
	ADD_LATENT_AUTOMATION_COMMAND(FLetGoOfStick());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
