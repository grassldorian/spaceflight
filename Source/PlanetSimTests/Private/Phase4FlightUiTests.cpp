// End-to-end Phase 4 tests: SAS modes, maneuver nodes flown by the node
// autopilot, warp to a node, the map view, saving and loading, and the phase
// milestone: plan and fly from low Earth orbit into lunar orbit with maneuver
// nodes (transfer, mid-course correction, capture).
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/SolarSystem.h"
#include "Astro/Trajectory.h"
#include "Flight/MapView.h"
#include "Flight/ManeuverAutopilot.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "GameFramework/WorldSettings.h"
#include "Components/PrimitiveComponent.h"
#include "ProceduralMeshComponent.h"
#include "UI/Navball.h"
#include "Universe/UniverseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase4TestsPrivate
{
	double AngleDeg(const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0)));
	}

	// Drops the booster in orbit: stage 0 lights the booster engines (throttle is
	// zero), stage 1 fires the decoupler and lights the upper stage.
	void DropBooster(AVessel& Vessel)
	{
		Vessel.SetThrottle(0.0f);
		Vessel.ActivateNextStage();
		Vessel.ActivateNextStage();
	}

	// A step that warps to the active vessel's next node and flies it with the node
	// autopilot (at 4x physics warp when bFast). Finishes at once without a node.
	struct FFlyNodeState
	{
		int32 Phase = 0;
		double NodeUt = 0.0;
		double LastReport = 0.0;
		astro::Vec3d VelocityBefore;
		FString Name;
	};

	FString DescribeOrbit(const astro::Orbit& O)
	{
		return FString::Printf(TEXT("a=%.17g e=%.17g i=%.17g raan=%.17g w=%.17g M=%.17g epoch=%.17g"), O.semiMajorAxis, O.eccentricity, O.inclination,
			O.raan, O.argumentOfPeriapsis, O.meanAnomalyAtEpoch, O.epoch);
	}

	TFunction<bool(AUniverseDirector&)> FlyNextNode(FAutomationTestBase* Test, const FString& Name, bool bFast)
	{
		TSharedRef<FFlyNodeState> State = MakeShared<FFlyNodeState>();
		State->Name = Name;
		return [Test, State, bFast](AUniverseDirector& Director) {
			AVessel* Vessel = Director.GetActiveVesselActor();
			switch (State->Phase)
			{
			case 0:
				if (!Vessel || Vessel->GetManeuverNodes().Num() == 0)
				{
					Test->AddInfo(FString::Printf(TEXT("%s: no node to fly."), *State->Name));
					return true;
				}
				State->NodeUt = Vessel->GetManeuverNodes()[0].ut;
				Director.WarpToNextNode();  // false when the burn is less than a minute away
				State->Phase = 1;
				return false;
			case 1:
				if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
				{
					return false;
				}
				Test->AddInfo(FString::Printf(TEXT("%s: arrived %.0f s before the node; flying it."), *State->Name, State->NodeUt - Director.GetUniversalTime()));
				Test->AddInfo(FString::Printf(TEXT("%s: orbit before %s"), *State->Name, *DescribeOrbit(Director.GetActiveVesselOrbit())));
				State->VelocityBefore = Director.GetActiveVesselState().velocity;
				State->LastReport = FPlatformTime::Seconds();
				Director.ExecuteNextNode();
				if (bFast)
				{
					Director.RequestWarpIndex(FourX);
				}
				State->Phase = 2;
				return false;
			default:
			{
				const IVesselAutopilot* Autopilot = Vessel ? Vessel->GetAutopilot() : nullptr;
				if (Autopilot && !Autopilot->IsComplete())
				{
					if (FPlatformTime::Seconds() - State->LastReport > 10.0)
					{
						State->LastReport = FPlatformTime::Seconds();
						Test->AddInfo(FString::Printf(TEXT("%s: %s (throttle %.2f, thrust %.0f kN, warp %d)"), *State->Name, *Autopilot->GetStatus(),
							Vessel->GetThrottle(), Vessel->GetCurrentThrust() / 1000.0, Director.GetWarpIndex()));
					}
					return false;
				}
				Director.RequestWarpIndex(0);
				Test->AddInfo(FString::Printf(TEXT("%s: %s"), *State->Name, Autopilot ? *Autopilot->GetStatus() : TEXT("no autopilot")));
				Test->AddInfo(FString::Printf(TEXT("%s: velocity change %.2f m/s; orbit after %s"), *State->Name,
					(Director.GetActiveVesselState().velocity - State->VelocityBefore).Length(), *DescribeOrbit(Director.GetActiveVesselOrbit())));
				return true;
			}
			}
		};
	}
}

using namespace Phase4TestsPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavballAnglesTest, "PlanetSim.FlightUi.NavballAngles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNavballAnglesTest::RunTest(const FString& Parameters)
{
	PlanetSimNavball::FInput Input;
	Input.Nav.North = FVector(0.0, -1.0, 0.0);  // Unreal axes of the pad frame: X east, Y south, Z up
	Input.Nav.East = FVector(1.0, 0.0, 0.0);
	Input.Nav.Up = FVector(0.0, 0.0, 1.0);
	double Heading = 0.0, Pitch = 0.0;

	// Standing on the pad.
	Input.Attitude = FQuat::Identity;
	PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
	TestTrue(FString::Printf(TEXT("pitch %.1f is 90 on the pad"), Pitch), FMath::IsNearlyEqual(Pitch, 90.0, 1e-6));

	// Tipped 45 degrees towards the east by pitch input (rotation about the craft's +Y).
	const FVector Nose = (Input.Nav.East + Input.Nav.Up).GetSafeNormal();
	Input.Attitude = FQuat::FindBetweenNormals(FVector::UpVector, Nose);
	PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
	TestTrue(FString::Printf(TEXT("heading %.1f is 90 (east)"), Heading), FMath::IsNearlyEqual(Heading, 90.0, 1e-6));
	TestTrue(FString::Printf(TEXT("pitch %.1f is 45"), Pitch), FMath::IsNearlyEqual(Pitch, 45.0, 1e-6));

	// Straight up, a sway of a tenth of a degree to any side leaves the heading where W will tip the craft...
	double Farthest = 0.0;
	for (int32 Side = 0; Side < 360; Side += 15)
	{
		const FVector Axis(FMath::Cos(FMath::DegreesToRadians(Side)), FMath::Sin(FMath::DegreesToRadians(Side)), 0.0);
		Input.Attitude = FQuat(Axis, FMath::DegreesToRadians(0.1));
		PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
		Farthest = FMath::Max(Farthest, FMath::Abs(Heading - 90.0));
	}
	TestTrue(FString::Printf(TEXT("a sway of 0.1 deg moves the heading by %.3f deg, under 0.01"), Farthest), Farthest < 0.01);
	// ... and from a degree on it is the nose's own, to every side.
	double Off = 0.0;
	for (int32 Side = 0; Side < 360; Side += 15)
	{
		const double Angle = FMath::DegreesToRadians(Side);
		const FVector Level = Input.Nav.North * FMath::Cos(Angle) + Input.Nav.East * FMath::Sin(Angle);
		Input.Attitude = FQuat::FindBetweenNormals(FVector::UpVector, (Input.Nav.Up + Level * FMath::Tan(FMath::DegreesToRadians(1.01))).GetSafeNormal());
		PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
		Off = FMath::Max(Off, FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, static_cast<double>(Side))));
	}
	TestTrue(FString::Printf(TEXT("a degree off the vertical the heading is the nose's (%.6f deg off)"), Off), Off < 1e-3);
	return true;
}

// A craft standing on the pad: nothing on the ball moves. Once it flies, the velocity's markers are there at once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavballOnThePadTest, "PlanetSim.FlightUi.NavballStillOnThePad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNavballOnThePadTest::RunTest(const FString& Parameters)
{
	struct FSeen
	{
		double Since = -1.0, LowHeading = 1e9, HighHeading = -1e9, MostShown = 0.0, MostSpeed = 0.0, Sway = 0.0;
		FVector Up = FVector::ZeroVector, North = FVector::ZeroVector;
		int32 Frames = 0;
	};
	const TSharedRef<FSeen> Seen = MakeShared<FSeen>();
	auto Look = [](AUniverseDirector& Director) {
		PlanetSimNavball::FInput Input;
		Input.Attitude = Director.GetActiveVesselActor()->GetHull()->GetComponentQuat();
		Input.Nav = Director.GetNavVectors(Director.GetActiveVesselActor());
		return Input;
	};
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		// A nudge, as a slow frame at the start can give it: it tips about its foot, the middle at 0.25 m/s.
		// The pad's arms have to stop it, or it goes on rolling round its rim.
		AVessel& Vessel = *Director.GetActiveVesselActor();
		UPrimitiveComponent* Hull = Vessel.GetHull();
		const FVector Foot = Hull->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, Vessel.GetModel().MinZ() * 100.0));
		const FVector Arm = Hull->GetCenterOfMass() - Foot;
		const FVector Turn = Hull->GetRightVector() * (25.0 / Arm.Size());
		Hull->SetPhysicsAngularVelocityInRadians(Turn);
		Hull->SetPhysicsLinearVelocity(FVector::CrossProduct(Turn, Arm));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Seen, Look](AUniverseDirector& Director) {
		const PlanetSimNavball::FInput Input = Look(Director);
		const double Now = Director.GetWorld()->GetTimeSeconds();
		const FVector Up = Input.Attitude.UnrotateVector(Input.Nav.Up), North = Input.Attitude.UnrotateVector(Input.Nav.North);
		if (Seen->Since < 0.0)
		{
			Seen->Since = Now;
			Seen->Up = Up;
			Seen->North = North;
		}
		double Heading = 0.0, Pitch = 0.0;
		PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
		Seen->LowHeading = FMath::Min(Seen->LowHeading, Heading);
		Seen->HighHeading = FMath::Max(Seen->HighHeading, Heading);
		Seen->MostShown = FMath::Max(Seen->MostShown, static_cast<double>(PlanetSimNavball::VelocityOpacity(Input.Nav)));
		Seen->MostSpeed = FMath::Max(Seen->MostSpeed, Input.Nav.Speed);
		Seen->Sway = FMath::Max3(Seen->Sway, AngleDeg(Up, Seen->Up), AngleDeg(North, Seen->North));
		++Seen->Frames;
		if (Now < Seen->Since + 4.0)
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("%d frames: heading %.3f to %.3f, the ball sways by %.4f deg, up to %.4f m/s"), Seen->Frames, Seen->LowHeading, Seen->HighHeading, Seen->Sway, Seen->MostSpeed));
		TestTrue(TEXT("the heading stays within half a degree"), Seen->HighHeading - Seen->LowHeading < 0.5);
		TestTrue(TEXT("the ball sways by less than a tenth of a degree"), Seen->Sway < 0.1);
		TestEqual(TEXT("the velocity's markers are hidden"), Seen->MostShown, 0.0);
		Director.GetActiveVesselActor()->SetThrottle(1.0f);
		Director.GetActiveVesselActor()->ActivateNextStage();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Look](AUniverseDirector& Director) {
		// At a metre a second they show in full, and they point where the craft goes.
		const PlanetSimNavball::FInput Input = Look(Director);
		if (Input.Nav.Speed < 1.0)
		{
			return false;
		}
		TestEqual(TEXT("the velocity's markers show"), PlanetSimNavball::VelocityOpacity(Input.Nav), 1.0f);
		const double Off = AngleDeg(Input.Nav.Prograde, Input.Nav.Up);
		TestTrue(FString::Printf(TEXT("prograde is up (%.1f deg off) while it rises"), Off), Off < 15.0);
		return true;
	}, 30.0));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSasModesTest, "PlanetSim.FlightUi.SasModesPointTheNose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSasModesTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(150e3);
		DropBooster(*Director.GetActiveVesselActor());
		Director.GetActiveVesselActor()->SetSasMode(ESasMode::Prograde);
		Director.RequestWarpIndex(FourX);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(8.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const FNavVectors Nav = Director.GetNavVectors(Vessel);
		TestTrue(TEXT("speed mode switched to orbit in space"), Nav.Mode == ENavSpeedMode::Orbit);
		const double Error = AngleDeg(Vessel->GetNoseDirection(), Nav.Prograde);
		TestTrue(FString::Printf(TEXT("prograde hold within 3 deg (%.2f)"), Error), Error < 3.0);
		Vessel->SetSasMode(ESasMode::Normal);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(8.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const FNavVectors Nav = Director.GetNavVectors(Vessel);
		const double Error = AngleDeg(Vessel->GetNoseDirection(), Nav.Normal);
		TestTrue(FString::Printf(TEXT("normal hold within 3 deg (%.2f)"), Error), Error < 3.0);
		// Maneuver mode without a node falls back to stability.
		Vessel->SetSasMode(ESasMode::Maneuver);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("maneuver mode without a node falls back to stability"),
			Director.GetActiveVesselActor()->GetSasMode() == ESasMode::Stability);
		Director.RequestWarpIndex(0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTurnAfterWarpTest, "PlanetSim.FlightUi.TurnRateAfterRailsWarp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

namespace Phase4TestsPrivate
{
	// Applies 60 kN m about the vessel's +X for a second (SAS off), then reports the spin.
	struct FTorqueProbe
	{
		double Start = -1.0;
		double StartGameTime = 0.0;
		double StartUt = 0.0;
		double LongestFrame = 0.0;
		int32 Frames = 0;
		double Result = 0.0;
	};

	TFunction<bool(AUniverseDirector&)> ProbeTorque(FAutomationTestBase* Test, TSharedRef<FTorqueProbe> Probe, const FString& Label)
	{
		return [Test, Probe, Label](AUniverseDirector& Director) {
			AVessel* Vessel = Director.GetActiveVesselActor();
			UPrimitiveComponent* Hull = Vessel->GetHull();
			if (Probe->Start < 0.0)
			{
				Test->AddInfo(FString::Printf(TEXT("%s: %s"), *Label, *Vessel->DescribePhysicsBody()));
				Vessel->SetSasEnabled(false);
				Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
				Probe->Start = FPlatformTime::Seconds();
				Probe->StartGameTime = Director.GetWorld()->GetTimeSeconds();
				Probe->StartUt = Director.GetUniversalTime();
				Probe->LongestFrame = 0.0;
				Probe->Frames = 0;
			}
			++Probe->Frames;
			Probe->LongestFrame = FMath::Max(Probe->LongestFrame, static_cast<double>(FApp::GetDeltaTime()));
			Hull->AddTorqueInRadians(Hull->GetComponentQuat().GetForwardVector() * 60000.0 * 1e4);
			const double Elapsed = FPlatformTime::Seconds() - Probe->Start;
			if (Elapsed < 1.0)
			{
				return false;
			}
			// Against UT, the clock the physics advances: a frame longer than the physics step
			// limit moves UT (and the vessel) on by the limit only, not by its whole length.
			const double GameElapsed = Director.GetWorld()->GetTimeSeconds() - Probe->StartGameTime;
			const double UtElapsed = FMath::Max(Director.GetUniversalTime() - Probe->StartUt, 1e-3);
			Probe->Result = Hull->GetPhysicsAngularVelocityInRadians().Size() / (60000.0 / Vessel->GetMassProperties().principalMoments.x * UtElapsed);
			Test->AddInfo(FString::Printf(TEXT("%s: spin %.1f%% of the expected over %.2f s of UT (%.2f s game time, %.2f s wall clock, %d frames, longest %.0f ms)"),
				*Label, Probe->Result * 100.0, UtElapsed, GameElapsed, Elapsed, Probe->Frames, Probe->LongestFrame * 1000.0));
			Probe->Start = -1.0;
			return true;
		};
	}
}

bool FTurnAfterWarpTest::RunTest(const FString& Parameters)
{
	TSharedRef<FTorqueProbe> Fresh = MakeShared<FTorqueProbe>();
	TSharedRef<FTorqueProbe> Toggled = MakeShared<FTorqueProbe>();
	TSharedRef<FTorqueProbe> Warped = MakeShared<FTorqueProbe>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(150e3);
		DropBooster(*Director.GetActiveVesselActor());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, ProbeTorque(this, Fresh, TEXT("fresh"))));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		Vessel->GetHull()->SetSimulatePhysics(false);
		Vessel->ResumePhysics();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, ProbeTorque(this, Toggled, TEXT("after switching simulation off and on"))));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("rails warp"), Director.RequestWarpIndex(HundredThousandX));
		Director.AdvanceOnRails(2000.0);
		Director.RequestWarpIndex(0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, ProbeTorque(this, Warped, TEXT("after a rails warp"))));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Fresh, Toggled, Warped](AUniverseDirector& Director) {
		TestTrue(TEXT("full torque response when fresh"), Fresh->Result > 0.8);
		TestTrue(TEXT("full torque response after switching simulation off and on"), Toggled->Result > 0.8);
		TestTrue(TEXT("full torque response after a rails warp"), Warped->Result > 0.8);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNodeExecutionTest, "PlanetSim.FlightUi.NodeAutopilotMatchesPrediction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNodeExecutionTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		double PredictedApoapsis = 0.0;
		double NodeUt = 0.0;
		double WarpArrival = 0.0;
	};
	TSharedRef<FState> State = MakeShared<FState>();

	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(120e3);
		AVessel* Vessel = Director.GetActiveVesselActor();
		DropBooster(*Vessel);
		// A prograde burn half an orbit away.
		State->NodeUt = Director.GetUniversalTime() + 2700.0;
		const int32 Index = Director.AddNodeAt(State->NodeUt);
		TestEqual(TEXT("node added"), Index, 0);
		Vessel->SetManeuverNode(Index, {State->NodeUt, astro::Vec3d(250.0, 0.0, 0.0)});
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		const std::vector<astro::TrajectoryPatch>& Patches = Director.GetActiveTrajectory();
		TestTrue(TEXT("two patches: before and after the node"), Patches.size() >= 2 && Patches[0].end == astro::PatchEnd::Maneuver);
		if (Patches.size() >= 2)
		{
			State->PredictedApoapsis = Patches[1].orbit.ApoapsisRadius();
		}
		FVector Direction;
		TestTrue(TEXT("SAS can point at the node"), Director.GetSasDirection(Director.GetActiveVesselActor(), ESasMode::Maneuver, Direction));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("250 m/s prograde"), false), 240.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		TestEqual(TEXT("the node was used up"), Vessel->GetManeuverNodes().Num(), 0);
		const double Apoapsis = Director.GetActiveVesselOrbit().ApoapsisRadius();
		const double Radius = astro::GetBody(astro::BodyId::Earth).meanRadius;
		const double Error = FMath::Abs(Apoapsis - State->PredictedApoapsis) / (State->PredictedApoapsis - Radius);
		AddInfo(FString::Printf(TEXT("apoapsis %.1f km, predicted %.1f km"), (Apoapsis - Radius) / 1000.0, (State->PredictedApoapsis - Radius) / 1000.0));
		TestTrue(FString::Printf(TEXT("apoapsis altitude within 2%% of the prediction (%.2f%%)"), Error * 100.0), Error < 0.02);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapAndTrackingTest, "PlanetSim.FlightUi.MapViewAndVesselSwitching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMapAndTrackingTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(150e3);
		DropBooster(*Director.GetActiveVesselActor());
		Director.SetMapActive(true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		APlayerController* Controller = Director.GetWorld()->GetFirstPlayerController();
		AMapView* Map = Director.GetMapView();
		TestTrue(TEXT("map is open"), Director.IsMapActive());
		TestTrue(TEXT("the map camera is the view target"), Controller && Map && Controller->GetViewTarget() == Map);
		if (Map)
		{
			const double Distance = FVector::Dist(Map->GetActorLocation(), Director.GetActiveVessel()->GetComponentLocation()) / 100.0;
			TestTrue(FString::Printf(TEXT("map camera is far out (%.0f km)"), Distance / 1000.0), Distance > 1.0e6);
			Map->CycleFocus();
			TestTrue(TEXT("focus moved to Earth"), !Map->IsFocusOnVessel() && Map->GetFocusBody() == astro::BodyId::Earth);
		}
		TestEqual(TEXT("two vessels after staging"), Director.GetVessels().Num(), 2);
		// Fly the booster from the tracking list; the map stays open.
		for (AVessel* Vessel : Director.GetVessels())
		{
			if (Vessel != Director.GetActiveVesselActor())
			{
				Director.SetTargetVessel(Vessel);
				TestEqual(TEXT("target name"), Director.GetTargetName(), Vessel->GetVesselName());
				Director.SwitchToVessel(Vessel);
				break;
			}
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		APlayerController* Controller = Director.GetWorld()->GetFirstPlayerController();
		TestTrue(TEXT("still looking through the map after switching"), Controller && Controller->GetViewTarget() == Director.GetMapView());
		TestTrue(TEXT("now flying the booster"), Director.GetActiveVesselActor()->GetModel().PartCount() < 6);
		Director.SetMapActive(false);
		TestTrue(TEXT("back to the vessel camera"), Controller && Controller->GetViewTarget() == Director.GetActiveVesselActor());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSaveLoadTest, "PlanetSim.FlightUi.SaveAndLoadRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSaveLoadTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		double Ut = 0.0;
		astro::Orbit Orbit;
		int32 VesselCount = 0;
		int32 PartCount = 0;
		double Fuel = 0.0;
		astro::ManeuverNode Node;
		FString TargetName;
	};
	TSharedRef<FState> State = MakeShared<FState>();

	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(350e3);
		AVessel* Vessel = Director.GetActiveVesselActor();
		DropBooster(*Vessel);
		Vessel->AddManeuverNode({Director.GetUniversalTime() + 1000.0, astro::Vec3d(12.5, -3.0, 4.0)});
		Director.SetTargetBody(astro::BodyId::Moon);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		State->Ut = Director.GetUniversalTime();
		State->Orbit = Director.GetActiveVesselOrbit();
		State->VesselCount = Director.GetVessels().Num();
		State->PartCount = Vessel->GetModel().PartCount();
		State->Fuel = Vessel->GetModel().ResourceTotal(vessel::Resource::LOX);
		State->Node = Vessel->GetManeuverNodes()[0];
		State->TargetName = Director.GetTargetName();
		TestTrue(TEXT("saved"), Director.SaveGame(TEXT("automation_test")));
		Director.RelaunchCraft();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		TestEqual(TEXT("relaunch left one vessel on the pad"), Director.GetVessels().Num(), 1);
		TestTrue(TEXT("loaded"), Director.LoadGame(TEXT("automation_test")));
		AVessel* Vessel = Director.GetActiveVesselActor();
		TestTrue(FString::Printf(TEXT("time restored (%.3f s off)"), Director.GetUniversalTime() - State->Ut),
			FMath::Abs(Director.GetUniversalTime() - State->Ut) < 1e-3);
		TestEqual(TEXT("vessel count"), Director.GetVessels().Num(), State->VesselCount);
		TestEqual(TEXT("part count of the active vessel"), Vessel->GetModel().PartCount(), State->PartCount);
		TestTrue(TEXT("propellant restored"), FMath::IsNearlyEqual(Vessel->GetModel().ResourceTotal(vessel::Resource::LOX), State->Fuel, 1e-6));
		const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
		TestTrue(FString::Printf(TEXT("semi-major axis restored (%.3f m off)"), Orbit.semiMajorAxis - State->Orbit.semiMajorAxis),
			FMath::Abs(Orbit.semiMajorAxis - State->Orbit.semiMajorAxis) < 1.0);
		TestTrue(TEXT("eccentricity restored"), FMath::Abs(Orbit.eccentricity - State->Orbit.eccentricity) < 1e-6);
		TestEqual(TEXT("one node"), Vessel->GetManeuverNodes().Num(), 1);
		if (Vessel->GetManeuverNodes().Num() == 1)
		{
			const astro::ManeuverNode& Node = Vessel->GetManeuverNodes()[0];
			TestTrue(TEXT("node restored"), FMath::IsNearlyEqual(Node.ut, State->Node.ut, 1e-6) && astro::Distance(Node.deltaV, State->Node.deltaV) < 1e-9);
		}
		TestEqual(TEXT("target restored"), Director.GetTargetName(), State->TargetName);
		TestTrue(TEXT("the active vessel is flying, not packed"), !Vessel->Rails.bPacked);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		// A second later the orbit is still the saved one (no kick on load).
		const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
		TestTrue(FString::Printf(TEXT("orbit steady after loading (%.3f m)"), Orbit.semiMajorAxis - State->Orbit.semiMajorAxis),
			FMath::Abs(Orbit.semiMajorAxis - State->Orbit.semiMajorAxis) < 5.0);
		IFileManager::Get().Delete(*AUniverseDirector::GetSavePath(TEXT("automation_test")));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLunarMissionTest, "PlanetSim.FlightUi.LowEarthOrbitToLunarOrbit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLunarMissionTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(110e3);
		DropBooster(*Director.GetActiveVesselActor());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	// 1. Plan the transfer.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("transfer planned"), Director.PlanTransferToBody(astro::BodyId::Moon, 40e3));
		AddInfo(Director.GetStatusMessage());
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		TestTrue(TEXT("the plan shows a Moon encounter"), Encounter.IsSet() && Encounter->body == astro::BodyId::Moon);
		return true;
	}));
	// 2. Fly it.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("Transfer burn"), true), 300.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		AddInfo(Encounter ? FString::Printf(TEXT("after the burn: Moon periapsis %.0f km"), Encounter->periapsisAltitude / 1000.0)
						  : FString(TEXT("after the burn: no encounter yet")));
		// 3. Mid-course correction ten minutes later.
		const bool bPlanned = Director.PlanCourseCorrection(40e3, 300.0);
		AddInfo(FString::Printf(TEXT("correction: %s"), *Director.GetStatusMessage()));
		TestTrue(TEXT("correction planned"), bPlanned);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("Correction"), false), 200.0));
	// 3b. Right after the transfer a 0.1 m/s error moves the lunar periapsis by tens
	// of km, so (like real missions) trim again halfway there if needed.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		if (Encounter && FMath::Abs(Encounter->periapsisAltitude - 40e3) > 5e3)
		{
			const double Delay = 0.5 * (Encounter->entryTime - Director.GetUniversalTime());
			AddInfo(FString::Printf(TEXT("periapsis %.1f km after the first correction; second correction: %s"), Encounter->periapsisAltitude / 1000.0,
				Director.PlanCourseCorrection(40e3, Delay) ? *Director.GetStatusMessage() : TEXT("not possible")));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("Second correction"), false), 200.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		TestTrue(TEXT("Moon encounter after the correction"), Encounter.IsSet());
		if (Encounter)
		{
			AddInfo(FString::Printf(TEXT("Moon periapsis %.1f km"), Encounter->periapsisAltitude / 1000.0));
			TestTrue(FString::Printf(TEXT("periapsis %.1f km within 15 km of 40 km"), Encounter->periapsisAltitude / 1000.0),
				FMath::Abs(Encounter->periapsisAltitude - 40e3) < 15e3);
		}
		// 4. Capture at the lunar periapsis.
		TestTrue(TEXT("capture planned"), Director.PlanCapture());
		AddInfo(Director.GetStatusMessage());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("Capture burn"), true), 300.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
		const double Radius = astro::GetBody(astro::BodyId::Moon).meanRadius;
		const double Periapsis = (Orbit.PeriapsisRadius() - Radius) / 1000.0;
		const double Apoapsis = (Orbit.ApoapsisRadius() - Radius) / 1000.0;
		AddInfo(FString::Printf(TEXT("Lunar orbit %.1f x %.1f km, e %.4f, %d SOI changes"), Periapsis, Apoapsis, Orbit.eccentricity,
			Director.GetSoiTransitionCount()));
		TestEqual(TEXT("orbiting the Moon"), static_cast<int32>(Director.GetReferenceBody()), static_cast<int32>(astro::BodyId::Moon));
		TestTrue(TEXT("closed orbit"), Orbit.IsElliptic());
		TestTrue(FString::Printf(TEXT("periapsis %.1f km is safely above the surface"), Periapsis), Periapsis > 15.0);
		TestTrue(FString::Printf(TEXT("apoapsis %.1f km: a low lunar orbit"), Apoapsis), Apoapsis < 100.0);
		TestTrue(TEXT("not crashed"), !Director.IsCrashed());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
