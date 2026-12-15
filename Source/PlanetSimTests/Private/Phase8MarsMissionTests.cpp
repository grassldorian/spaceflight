// Phase 8 milestone: an Earth to Mars landing flown end to end. From a parking
// orbit lined up with the December 2026 window: plan the transfer, fly the
// ejection burn, warp across interplanetary space with two mid-course
// corrections, drop the transfer stage, enter behind the 7 m heat shield, open
// the supersonic parachute, cut it and land on MOLA terrain under power.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/Constants.h"
#include "Astro/Planner.h"
#include "Flight/VesselAutopilot.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase8TestsPrivate
{
	struct FMission
	{
		// Node flying
		int32 NodePhase = 0;
		double NodeUt = 0.0;
		bool bOnCourse = false;  // the last correction planned needs no burn
		astro::Vec3d VelocityBefore;
		double LastReport = 0.0;
		// Arrival and landing
		int32 Phase = 0;
		double PeakG = 0.0;
		double PeakHeat = 0.0;
		double ChuteAltitude = -1.0;
		double Integral = 0.0;
		double LandedTime = 0.0;
		double EntrySpeed = 0.0;
		double EngineAltitude = 0.0;
	};

	// Warps to the next node, flies it with the node autopilot (at 4x physics warp when
	// bFast) and returns true when it is done.
	TFunction<bool(AUniverseDirector&)> FlyNode(FAutomationTestBase* Test, TSharedRef<FMission> State, const FString& Name, bool bFast)
	{
		return [Test, State, Name, bFast](AUniverseDirector& Director) {
			AVessel* Vessel = Director.GetActiveVesselActor();
			switch (State->NodePhase)
			{
			case 0:
				if (State->bOnCourse)
				{
					Test->AddInfo(FString::Printf(TEXT("%s: already on course"), *Name));
					State->bOnCourse = false;
					return true;
				}
				if (!Vessel || Vessel->GetManeuverNodes().Num() == 0)
				{
					Test->AddError(FString::Printf(TEXT("%s: no node to fly."), *Name));
					return true;
				}
				State->NodeUt = Vessel->GetManeuverNodes()[0].ut;
				Director.WarpToNextNode();
				State->NodePhase = 1;
				return false;
			case 1:
				if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
				{
					return false;
				}
				State->VelocityBefore = Director.GetActiveVesselState().velocity;
				State->LastReport = FPlatformTime::Seconds();
				Director.ExecuteNextNode();
				if (bFast)
				{
					Director.RequestWarpIndex(FourX);
				}
				State->NodePhase = 2;
				return false;
			default:
			{
				const IVesselAutopilot* Autopilot = Vessel ? Vessel->GetAutopilot() : nullptr;
				if (Autopilot && !Autopilot->IsComplete())
				{
					return false;
				}
				Director.RequestWarpIndex(0);
				Test->AddInfo(FString::Printf(TEXT("%s: %s, velocity change %.1f m/s"), *Name, Autopilot ? *Autopilot->GetStatus() : TEXT("no autopilot"),
					(Director.GetActiveVesselState().velocity - State->VelocityBefore).Length()));
				State->NodePhase = 0;
				return true;
			}
			}
		};
	}

	bool ChuteOpen(const AVessel& Vessel)
	{
		const vessel::VesselModel& Model = Vessel.GetModel();
		for (int32 Index = 0; Index < Model.PartCount(); ++Index)
		{
			const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
			if (Model.Definition(Index).parachute && !Part.chuteCut && Part.chuteDeploy > 0.9)
			{
				return true;
			}
		}
		return false;
	}

	double SurfaceSpeed(AUniverseDirector& Director)
	{
		return Director.GetAtmosphereState(Director.GetActiveVesselActor()).AirVelocityWorld.Size();
	}

	FString DescribeEncounter(AUniverseDirector& Director)
	{
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		if (!Encounter.IsSet())
		{
			return TEXT("no encounter");
		}
		return FString::Printf(TEXT("%s in %.1f days, periapsis %.1f km"), *PlanetSim::BodyName(Encounter->body),
			(Encounter->entryTime - Director.GetUniversalTime()) / astro::kSecondsPerDay, Encounter->periapsisAltitude / 1000.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarsMissionTest, "PlanetSim.Mars.EarthToMarsNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMarsMissionTest::RunTest(const FString& Parameters)
{
	using namespace Phase8TestsPrivate;
	constexpr double EntryPeriapsis = 15e3;  // m: an entry flight-path angle of about -19 degrees at 81 km
	TSharedRef<FMission> State = MakeShared<FMission>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	// 1. Parking orbit for the window, transfer engine lit, transfer planned.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.LaunchCraftName = TEXT("MarsLander");
		Director.RelaunchCraft();
		TestTrue(TEXT("parked for the Mars window"), Director.PlaceActiveVesselInParkingOrbitFor(astro::BodyId::Mars, 110e3));
		AddInfo(Director.GetStatusMessage());
		AVessel* Vessel = Director.GetActiveVesselActor();
		TestEqual(TEXT("the Mars lander stack"), Vessel->GetModel().PartCount(), 12);
		Vessel->ActivateNextStage();  // transfer engine
		TestTrue(TEXT("transfer planned"), Director.PlanTransferToBody(astro::BodyId::Mars, EntryPeriapsis));
		AddInfo(Director.GetStatusMessage());
		AddInfo(FString::Printf(TEXT("Planned: %s"), *DescribeEncounter(Director)));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNode(this, State, TEXT("Ejection burn"), true), 600.0));
	// 2. Coast out of Earth's SOI, then correct the aim twice on the way.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AddInfo(FString::Printf(TEXT("After the ejection: %s"), *DescribeEncounter(Director)));
		// A five-minute finite burn never quite matches the impulsive plan: escaping Earth
		// towards Mars's orbit is enough here; the corrections finish the aim.
		const std::vector<astro::TrajectoryPatch>& Patches = Director.GetActiveTrajectory();
		TestTrue(TEXT("escaping Earth onto a solar orbit"), Patches.size() >= 2 && Patches[0].end == astro::PatchEnd::SoiExit && Patches[1].body == astro::BodyId::Sun);
		Director.WarpTo(Director.GetUniversalTime() + 30.0 * astro::kSecondsPerDay);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
		{
			return false;
		}
		TestEqual(TEXT("cruising around the Sun"), Director.GetReferenceBody(), astro::BodyId::Sun);
		TestTrue(TEXT("first correction planned"), Director.PlanCourseCorrection(EntryPeriapsis, 600.0));
		AddInfo(Director.GetStatusMessage());
		const AVessel* Vessel = Director.GetActiveVesselActor();
		TestTrue(TEXT("the first correction is small (under 70 m/s)"),
			Vessel->GetManeuverNodes().Num() > 0 && Vessel->GetManeuverNodes()[0].deltaV.Length() < 70.0);
		return true;
	}, 120.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNode(this, State, TEXT("First correction"), false), 300.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		if (!Encounter.IsSet())
		{
			AddError(TEXT("Lost the Mars encounter."));
			return true;
		}
		Director.WarpTo(Encounter->entryTime - 15.0 * astro::kSecondsPerDay);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
		{
			return false;
		}
		const bool bPlanned = Director.PlanCourseCorrection(EntryPeriapsis, 600.0);
		TestTrue(TEXT("second correction planned"), bPlanned);
		State->bOnCourse = bPlanned && Director.GetActiveVesselActor()->GetManeuverNodes().Num() == 0;
		AddInfo(Director.GetStatusMessage());
		return true;
	}, 120.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNode(this, State, TEXT("Second correction"), false), 300.0));
	// 3. Into Mars's SOI; drop the transfer stage and turn the shield into the flow.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AddInfo(FString::Printf(TEXT("Approach: %s"), *DescribeEncounter(Director)));
		const TOptional<astro::Encounter> Encounter = Director.GetActiveEncounter();
		if (!Encounter.IsSet())
		{
			AddError(TEXT("Lost the Mars encounter."));
			return true;
		}
		AddInfo(FString::Printf(TEXT("Periapsis before the final correction: %.1f km"), Encounter->periapsisAltitude / 1000.0));
		Director.WarpTo(Encounter->entryTime + 1600.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
		{
			return false;
		}
		TestEqual(TEXT("in Mars's SOI"), Director.GetReferenceBody(), astro::BodyId::Mars);
		// Final aim on the approach hyperbola, with the transfer stage's engine.
		const bool bPlanned = Director.PlanCourseCorrection(EntryPeriapsis, 600.0);
		TestTrue(TEXT("final correction planned"), bPlanned);
		State->bOnCourse = bPlanned && Director.GetActiveVesselActor()->GetManeuverNodes().Num() == 0;
		AddInfo(Director.GetStatusMessage());
		return true;
	}, 120.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, FlyNode(this, State, TEXT("Final correction"), false), 300.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
		const double Periapsis = Orbit.PeriapsisRadius() - astro::GetBody(astro::BodyId::Mars).meanRadius;
		AddInfo(FString::Printf(TEXT("Approach periapsis %.1f km, %.0f m/s at %.0f km"), Periapsis / 1000.0, Director.GetActiveVesselState().velocity.Length(),
			Director.GetActiveVesselAltitude() / 1000.0));
		TestTrue(TEXT("entry periapsis within 6 km of the aim"), FMath::Abs(Periapsis - EntryPeriapsis) < 6e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarsLandingTest, "PlanetSim.Mars.EntryDescentLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMarsLandingTest::RunTest(const FString& Parameters)
{
	using namespace Phase8TestsPrivate;
	constexpr double EntryPeriapsis = 15e3;
	TSharedRef<FMission> State = MakeShared<FMission>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	// On the approach the navigation test reaches: 1.32 km/s excess, 15 km periapsis.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.LaunchCraftName = TEXT("MarsLander");
		Director.RelaunchCraft();
		AVessel* Vessel = Director.GetActiveVesselActor();
		Vessel->ActivateNextStage();  // transfer engine
		Vessel->ActivateNextStage();  // drop the transfer stage
		Director.PlaceActiveVesselOnApproach(astro::BodyId::Mars, 1319.0, EntryPeriapsis, 30e6);
		Vessel->SetSasEnabled(true);
		Vessel->SetSasMode(ESasMode::Retrograde);
		TestEqual(TEXT("in Mars's SOI"), Director.GetReferenceBody(), astro::BodyId::Mars);
		TestEqual(TEXT("the entry vehicle (lander, shield)"), Director.GetActiveVesselActor()->GetModel().PartCount(), 9);
		const bool bWarping = Director.WarpTo(Director.GetUniversalTime() + 2.0 * astro::kSecondsPerDay);  // stops at the atmosphere
		AddInfo(FString::Printf(TEXT("Warp towards the atmosphere: %s %s"), bWarping ? TEXT("warping") : TEXT("refused"), *Director.GetStatusMessage()));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		if (Director.IsOnRails() || Director.GetWarpIndex() != 0)
		{
			return false;
		}
		State->EntrySpeed = Director.GetActiveVesselState().velocity.Length();
		AddInfo(FString::Printf(TEXT("Warp stopped %.0f km up at %.0f m/s: %s"), Director.GetActiveVesselAltitude() / 1000.0, State->EntrySpeed,
			*Director.GetStatusMessage()));
		TestTrue(TEXT("warp stops at the top of the atmosphere"), Director.GetActiveVesselAltitude() < 85e3 && Director.GetActiveVesselAltitude() > 65e3);
		Director.RequestWarpIndex(FourX);
		return true;
	}, 120.0));
	// 4. Entry, parachute, powered landing.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		if (Director.IsCrashed() || !Vessel)
		{
			AddError(FString::Printf(TEXT("Lost the lander: %s"), *Director.GetStatusMessage()));
			return true;
		}
		const AVessel::FFlightConditions& Conditions = Vessel->GetConditions();
		State->PeakG = FMath::Max(State->PeakG, Conditions.GForce);
		State->PeakHeat = FMath::Max(State->PeakHeat, Conditions.PeakHeatFlux);
		const FAtmosphereState Air = Director.GetAtmosphereState(Vessel);
		const double Height = Air.SurfaceAltitude;
		const double Speed = Air.AirVelocityWorld.Size();
		const double Dt = Vessel->GetWorld()->GetDeltaSeconds();
		if (Height < 100e3 && FPlatformTime::Seconds() - State->LastReport > 3.0)
		{
			State->LastReport = FPlatformTime::Seconds();
			const FVector Nose = Vessel->GetNoseDirection();
			const double Attitude = Speed > 1.0 ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Nose, -Air.AirVelocityWorld / Speed), -1.0, 1.0))) : 0.0;
			AddInfo(FString::Printf(TEXT("  phase %d: %.1f km above the ground, %.0f m/s, %.1f g, q %.0f Pa, nose %.0f deg from retrograde, %d parts, warp %d"),
				State->Phase, Height / 1000.0, Speed, Conditions.GForce, Conditions.DynamicPressure, Attitude, Vessel->GetModel().PartCount(),
				Director.GetWarpIndex()));
		}
		switch (State->Phase)
		{
		case 0:  // hypersonic: wait for the parachute's envelope, then drop the shield and arm it
			if (Height > 130e3 && !Director.IsOnRails() && Director.GetWarpIndex() <= FourX)
			{
				// Still far out (a warp was refused or stopped early): warp on to the atmosphere.
				if (!Director.WarpTo(Director.GetUniversalTime() + 2.0 * astro::kSecondsPerDay))
				{
					AddInfo(FString::Printf(TEXT("Warp refused at %.0f km: %s"), Height / 1000.0, *Director.GetStatusMessage()));
					Director.RequestWarpIndex(FourX);
				}
				return false;
			}
			if (Director.GetWarpIndex() == 0 && !Director.IsOnRails() && Height < 130e3 && State->EntrySpeed == 0.0)
			{
				State->EntrySpeed = Speed;
				Director.RequestWarpIndex(FourX);
			}
			if (Height < 12000.0 && Speed < 520.0)
			{
				AddInfo(FString::Printf(TEXT("Shield off and parachute armed at %.1f km, %.0f m/s (peak %.1f g, %.0f kW/m^2)"), Height / 1000.0, Speed,
					State->PeakG, State->PeakHeat / 1000.0));
				Vessel->ActivateNextStage();
				State->Phase = 1;
			}
			return false;
		case 1:  // under the parachute
			if (State->ChuteAltitude < 0.0 && ChuteOpen(*Vessel))
			{
				State->ChuteAltitude = Height;
			}
			if (Height < 3000.0)
			{
				Director.RequestWarpIndex(0);
			}
			if (Height < 1200.0)
			{
				AddInfo(FString::Printf(TEXT("Engine on, parachute cut at %.0f m, %.0f m/s"), Height, Speed));
				State->EngineAltitude = Height;
				Vessel->ActivateNextStage();  // descent engine
				Vessel->CutParachutes();
				Vessel->SetSasMode(ESasMode::Retrograde);
				State->Phase = 2;
			}
			return false;
		default:  // powered descent: a sink rate that shrinks with height
		{
			const FVector Up = Director.GetLocalUp(Vessel->GetCenterOfMassWorld());
			const double Sink = FVector::DotProduct(Air.AirVelocityWorld, Up);
			const double Feet = Height - 2.6;
			const double Target = Feet > 4.0 ? -FMath::Clamp(0.1 * Feet + 1.0, 1.5, 60.0) : -0.8;
			const double Mass = Vessel->GetMassProperties().mass;
			const double Hover = Mass * Air.SurfaceGravity / 120000.0;
			State->Integral = FMath::Clamp(State->Integral + (Target - Sink) * Dt * 0.1, -0.2, 0.3);
			const bool bDown = Conditions.bLanded;
			Vessel->SetThrottle(bDown ? 0.0f : static_cast<float>(FMath::Clamp(Hover + State->Integral + 0.15 * (Target - Sink), 0.0, 1.0)));
			if (Feet < 30.0 && Vessel->GetSasMode() != ESasMode::Stability && Speed < 4.0)
			{
				Vessel->SetSasMode(ESasMode::Stability);  // retrograde wanders once nearly still
			}
			if (bDown)
			{
				State->LandedTime += Dt;
				return State->LandedTime > 4.0;
			}
			return false;
		}
		}
	}, 900.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const FAtmosphereState Air = Director.GetAtmosphereState(Vessel);
		const astro::Vec3d BodyFixed =
			(astro::BodyFixedToEcliptic(astro::BodyId::Mars, Director.GetUniversalTime()).Transposed() * Director.GetActiveVesselState().position).Normalized();
		const astro::LatLonAlt Site = astro::BodyFixedToLatLonAlt(BodyFixed, 1.0);
		const terrain::TerrainModel* Mars = Director.GetTerrain(astro::BodyId::Mars);
		const double Ground = Mars ? Mars->SurfaceHeight(BodyFixed) : 0.0;
		const double Data = Mars ? Mars->DataHeight(BodyFixed) : 0.0;
		AddInfo(FString::Printf(TEXT("Landed on Mars at %.2f, %.2f: ground %.0f m (MOLA %.0f m), parachute opened at %.1f km, engine at %.0f m, peak %.1f g"),
			FMath::RadiansToDegrees(Site.latitude), FMath::RadiansToDegrees(Site.longitude), Ground, Data, State->ChuteAltitude / 1000.0,
			State->EngineAltitude, State->PeakG));
		TestFalse(TEXT("not crashed"), Director.IsCrashed());
		TestEqual(TEXT("on Mars"), Director.GetReferenceBody(), astro::BodyId::Mars);
		TestTrue(TEXT("landed"), Vessel->GetConditions().bLanded);
		TestEqual(TEXT("the lander is whole (pod, chute, tank, engine, three legs)"), Vessel->GetModel().PartCount(), 7);
		TestTrue(TEXT("at rest"), Air.AirVelocityWorld.Size() < 0.5);
		TestTrue(TEXT("the parachute opened"), State->ChuteAltitude > 1500.0);
		TestTrue(TEXT("standing on MOLA terrain"), Mars && FMath::Abs(Ground - Data) < 400.0);
		TestTrue(TEXT("a Mars-like entry (peak deceleration)"), State->PeakG > 3.0 && State->PeakG < 25.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
