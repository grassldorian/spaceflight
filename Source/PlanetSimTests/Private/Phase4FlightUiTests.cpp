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
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSasModesTest, "PlanetSim.FlightUi.SasModesPointTheNose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSasModesTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(400e3);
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
		Director.PlaceActiveVesselInOrbit(400e3);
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
		Director.PlaceActiveVesselInOrbit(300e3);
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
		Director.PlaceActiveVesselInOrbit(400e3);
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
		Director.PlaceActiveVesselInOrbit(200e3);
		DropBooster(*Director.GetActiveVesselActor());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	// 1. Plan the transfer.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("transfer planned"), Director.PlanTransferToBody(astro::BodyId::Moon, 100e3));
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
		const bool bPlanned = Director.PlanCourseCorrection(100e3, 600.0);
		AddInfo(FString::Printf(TEXT("correction: %s"), *Director.GetStatusMessage()));
		TestTrue(TEXT("correction planned"), bPlanned);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNextNode(this, TEXT("Correction"), false), 200.0));
	// 3b. Right after the transfer a 0.1 m/s error moves the lunar periapsis by tens
	// of km, so (like real missions) trim again halfway there if needed.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		if (Encounter && FMath::Abs(Encounter->periapsisAltitude - 100e3) > 10e3)
		{
			const double Delay = 0.5 * (Encounter->entryTime - Director.GetUniversalTime());
			AddInfo(FString::Printf(TEXT("periapsis %.1f km after the first correction; second correction: %s"), Encounter->periapsisAltitude / 1000.0,
				Director.PlanCourseCorrection(100e3, Delay) ? *Director.GetStatusMessage() : TEXT("not possible")));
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
			TestTrue(FString::Printf(TEXT("periapsis %.1f km within 30 km of 100 km"), Encounter->periapsisAltitude / 1000.0),
				FMath::Abs(Encounter->periapsisAltitude - 100e3) < 30e3);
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
		TestTrue(FString::Printf(TEXT("periapsis %.1f km is safely above the surface"), Periapsis), Periapsis > 40.0);
		TestTrue(FString::Printf(TEXT("apoapsis %.1f km: a low lunar orbit"), Apoapsis), Apoapsis < 300.0);
		TestTrue(TEXT("not crashed"), !Director.IsCrashed());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
