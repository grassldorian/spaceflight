// End-to-end Phase 2 tests: a part-built rocket from JSON stands on the pad,
// lifts off, stages, and an ascent autopilot flies it to orbit; the dropped
// booster goes on rails.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/Constants.h"
#include "Astro/Rocketry.h"
#include "Astro/SolarSystem.h"
#include "Planets/LaunchPadActor.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVesselOnPadTest, "PlanetSim.Vessel.StandsOnPadAndLiftsOff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FVesselOnPadTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const vessel::VesselModel& Model = Vessel->GetModel();
		TestEqual(TEXT("Orbiter 2 has six parts"), Model.PartCount(), 6);
		TestEqual(TEXT("name"), Vessel->GetVesselName(), FString(TEXT("Orbiter 2")));

		// Expected launch mass from the part catalog: 3 + 4.5 + 95 + 0.9 + 0.8 + 22 + 380 + 4.5 tonnes.
		TestTrue(FString::Printf(TEXT("launch mass %.0f kg"), Vessel->GetMassProperties().mass),
			FMath::IsNearlyEqual(Vessel->GetMassProperties().mass, 510700.0, 1.0));

		// Two stages with rocket-equation delta-v.
		const TArray<vessel::StageInfo>& Stages = Vessel->GetStageInfo();
		TestEqual(TEXT("two stages"), Stages.Num(), 2);
		if (Stages.Num() == 2)
		{
			TestTrue(FString::Printf(TEXT("booster dv %.0f m/s"), Stages[0].deltaV),
				FMath::IsNearlyEqual(Stages[0].deltaV, astro::DeltaV(311.0, 510700.0, 130700.0), 1.0));
			TestTrue(FString::Printf(TEXT("upper stage dv %.0f m/s"), Stages[1].deltaV),
				FMath::IsNearlyEqual(Stages[1].deltaV, astro::DeltaV(348.0, 103400.0, 8400.0), 1.0));
		}

		// Resting on the pad: centre of mass above the pad top by (COM - lowest point).
		const double Expected = ALaunchPadActor::TopHeight + (Vessel->GetMassProperties().centerOfMass.z - Model.MinZ());
		const double Altitude = Director.GetActiveVesselAltitude();
		TestTrue(FString::Printf(TEXT("resting on the pad: COM altitude %.2f m (expected %.2f)"), Altitude, Expected),
			FMath::Abs(Altitude - Expected) < 0.5);
		TestTrue(FString::Printf(TEXT("at rest (%.3f m/s)"), Director.GetActiveVesselSurfaceSpeed()), Director.GetActiveVesselSurfaceSpeed() < 0.3);
		TestTrue(TEXT("upright"), FVector::DotProduct(Vessel->GetNoseDirection(), Director.GetLocalUp(Vessel->GetCenterOfMassWorld())) > 0.999);

		Vessel->ActivateNextStage();
		Vessel->SetThrottle(1.0f);
		return true;
	}));
	// The arms hold it while the engines build their thrust.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(static_cast<float>(AVessel::EngineStartSeconds) + 4.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const double Altitude = Director.GetActiveVesselAltitude();
		const double Start = ALaunchPadActor::TopHeight + (Vessel->GetMassProperties().centerOfMass.z - Vessel->GetModel().MinZ());
		TestTrue(FString::Printf(TEXT("climbed %.1f m in the 4 s after release at TWR ~1.5"), Altitude - Start), Altitude - Start > 20.0);
		TestTrue(FString::Printf(TEXT("thrust %.0f kN"), Vessel->GetCurrentThrust() / 1000.0), Vessel->GetCurrentThrust() > 7.0e6);
		TestTrue(TEXT("still upright under SAS"), FVector::DotProduct(Vessel->GetNoseDirection(), Director.GetLocalUp(Vessel->GetCenterOfMassWorld())) > 0.99);
		TestTrue(TEXT("propellant is being used"), Vessel->GetModel().ResourceTotal(vessel::Resource::LOX) < 341573.0 - 1000.0);
		Vessel->SetThrottle(0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAscentToOrbitTest, "PlanetSim.Vessel.AscentToOrbitWithStaging",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAscentToOrbitTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		int32 MaxVessels = 0;
		bool bSawPackedDebris = false;
		double LastReport = 0.0;
	};
	TSharedRef<FState> State = MakeShared<FState>();

	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		Vessel->StartAscentAutopilot(200e3);
		Director.RequestWarpIndex(FourX);
		return true;
	}));
	// About 8 minutes of flight at 4x physics warp.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		State->MaxVessels = FMath::Max(State->MaxVessels, Director.GetVessels().Num());
		State->bSawPackedDebris |= Director.GetPackedVesselCount() > 0;
		if (Director.IsCrashed())
		{
			AddError(TEXT("The rocket crashed during ascent."));
			return true;
		}
		const IVesselAutopilot* Autopilot = Vessel ? Vessel->GetAutopilot() : nullptr;
		if (Autopilot && Director.GetUniversalTime() - State->LastReport > 30.0)
		{
			State->LastReport = Director.GetUniversalTime();
			AddInfo(FString::Printf(TEXT("%s, altitude %.1f km"), *Autopilot->GetStatus(), Director.GetActiveVesselAltitude() / 1000.0));
		}
		return Autopilot && Autopilot->IsComplete();
	}, 400.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.RequestWarpIndex(0);
		const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
		const double Radius = astro::GetBody(astro::BodyId::Earth).meanRadius;
		const double Periapsis = (Orbit.PeriapsisRadius() - Radius) / 1000.0;
		const double Apoapsis = (Orbit.ApoapsisRadius() - Radius) / 1000.0;
		AddInfo(FString::Printf(TEXT("Final orbit %.0f x %.0f km"), Periapsis, Apoapsis));
		TestTrue(FString::Printf(TEXT("periapsis %.0f km is above the atmosphere"), Periapsis), Periapsis > 150.0);
		TestTrue(FString::Printf(TEXT("apoapsis %.0f km is sensible"), Apoapsis), Apoapsis > 150.0 && Apoapsis < 600.0);
		TestTrue(TEXT("the booster separated (two vessels existed)"), State->MaxVessels >= 2);
		TestTrue(TEXT("the dropped booster went on rails"), State->bSawPackedDebris);
		TestEqual(TEXT("the active vessel is the upper stage (pod, tank, engine)"), Director.GetActiveVesselActor()->GetModel().PartCount(), 3);
		TestTrue(TEXT("in the free-fall frame"), Director.GetFrame().Mode() == astro::FrameMode::FreeFall);
		// With the atmosphere (Phase 5): a real rocket's max-Q is a few tens of kPa.
		const double MaxQ = Director.GetActiveVesselActor()->GetConditions().MaxDynamicPressure / 1000.0;
		AddInfo(FString::Printf(TEXT("max-Q %.1f kPa"), MaxQ));
		TestTrue(FString::Printf(TEXT("max-Q %.1f kPa is realistic (10-60 kPa)"), MaxQ), MaxQ > 10.0 && MaxQ < 60.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
