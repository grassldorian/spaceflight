// End-to-end Phase 5 tests: reentry heating, heat shields, parachutes and
// splashdown with the real capsule parts. (The ascent's max-Q is checked in
// PlanetSim.Vessel.AscentToOrbitWithStaging.)
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/SolarSystem.h"
#include "Universe/UniverseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase5TestsPrivate
{
	struct FReentryState
	{
		double PeakFraction = 0.0;
		double PeakG = 0.0;
		double PeakQ = 0.0;
		double LastReport = 0.0;
		double SplashSpeed = 0.0;
		bool bChuteSeen = false;
		FString Craft;
	};

	// Relaunches with a craft, then puts it on a reentry path at 4x physics warp.
	TFunction<bool(AUniverseDirector&)> StartReentry(const FString& Craft, double Speed, double FlightPathDeg)
	{
		return [Craft, Speed, FlightPathDeg](AUniverseDirector& Director) {
			Director.LaunchCraftName = Craft;
			Director.RelaunchCraft();
			Director.PlaceActiveVesselOnReentry(Speed, FlightPathDeg, 120e3);
			Director.GetActiveVesselActor()->ActivateNextStage();  // arm the parachute
			Director.RequestWarpIndex(FourX);
			return true;
		};
	}

	// Watches the descent until the capsule floats, is destroyed, or time runs out.
	TFunction<bool(AUniverseDirector&)> WatchDescent(FAutomationTestBase* Test, TSharedRef<FReentryState> State)
	{
		return [Test, State](AUniverseDirector& Director) {
			AVessel* Vessel = Director.GetActiveVesselActor();
			if (Director.IsCrashed() || !Vessel)
			{
				Test->AddInfo(FString::Printf(TEXT("%s: %s"), *State->Craft, *Director.GetStatusMessage()));
				return true;
			}
			const AVessel::FFlightConditions& Conditions = Vessel->GetConditions();
			State->PeakFraction = FMath::Max(State->PeakFraction, Conditions.HottestFraction);
			State->PeakG = FMath::Max(State->PeakG, Conditions.GForce);
			State->PeakQ = FMath::Max(State->PeakQ, Conditions.DynamicPressure);
			for (const vessel::CraftPart& Part : Vessel->GetModel().GetCraft().parts)
			{
				State->bChuteSeen |= Part.chuteDeploy > 0.5;
			}
			const double Now = FPlatformTime::Seconds();
			if (Now - State->LastReport > 15.0)
			{
				State->LastReport = Now;
				Test->AddInfo(FString::Printf(TEXT("%s: altitude %.1f km, speed %.0f m/s, q %.1f kPa, %.1f g, hottest %.0f%%"), *State->Craft,
					Director.GetActiveVesselAltitude() / 1000.0, Director.GetActiveVesselSurfaceSpeed(), Conditions.DynamicPressure / 1000.0,
					Conditions.GForce, Conditions.HottestFraction * 100.0));
			}
			if (Conditions.bSplashed)
			{
				State->SplashSpeed = FMath::Max(State->SplashSpeed, Director.GetActiveVesselSurfaceSpeed());
				Director.RequestWarpIndex(0);
				return true;
			}
			// Track the speed just before touching the water.
			if (Director.GetActiveVesselAltitude() < 50.0)
			{
				State->SplashSpeed = Director.GetActiveVesselSurfaceSpeed();
			}
			return false;
		};
	}
}

using namespace Phase5TestsPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeoReentryTest, "PlanetSim.Aero.LeoReentryWithShieldSplashesDown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLeoReentryTest::RunTest(const FString& Parameters)
{
	TSharedRef<FReentryState> State = MakeShared<FReentryState>();
	State->Craft = TEXT("Capsule");
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, StartReentry(TEXT("Capsule"), 7800.0, -1.2)));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, WatchDescent(this, State), 500.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const AVessel::FFlightConditions& Conditions = Vessel->GetConditions();
		AddInfo(FString::Printf(TEXT("peak %.1f g, peak q %.1f kPa, hottest part at %.0f%% of its limit, ablator used %.1f kg, splashdown %.1f m/s"),
			State->PeakG, State->PeakQ / 1000.0, State->PeakFraction * 100.0, Conditions.AblatorUsed, State->SplashSpeed));
		TestTrue(TEXT("the capsule survived"), !Director.IsCrashed() && Vessel->GetModel().PartCount() == 3);
		TestTrue(TEXT("floating in the ocean"), Conditions.bSplashed);
		TestTrue(TEXT("the parachute opened"), State->bChuteSeen);
		TestTrue(FString::Printf(TEXT("splashdown at %.1f m/s, under the capsule's 14 m/s"), State->SplashSpeed), State->SplashSpeed < 14.0);
		TestTrue(FString::Printf(TEXT("peak deceleration %.1f g is a ballistic entry's"), State->PeakG), State->PeakG > 3.0 && State->PeakG < 14.0);
		TestTrue(TEXT("the shield ablated"), Conditions.AblatorUsed > 1.0 && Conditions.AblatorUsed < 400.0);
		TestTrue(TEXT("nothing overheated"), State->PeakFraction < 1.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNoShieldTest, "PlanetSim.Aero.CapsuleWithoutShieldBurnsUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNoShieldTest::RunTest(const FString& Parameters)
{
	TSharedRef<FReentryState> State = MakeShared<FReentryState>();
	State->Craft = TEXT("CapsuleNoShield");
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, StartReentry(TEXT("CapsuleNoShield"), 7800.0, -1.2)));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, WatchDescent(this, State), 500.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		TestTrue(TEXT("the capsule was destroyed"), Director.IsCrashed());
		TestTrue(FString::Printf(TEXT("it burned up ('%s')"), *Director.GetStatusMessage()), Director.GetStatusMessage().Contains(TEXT("burned up")));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLunarReturnTest, "PlanetSim.Aero.LunarReturnReentrySurvives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLunarReturnTest::RunTest(const FString& Parameters)
{
	TSharedRef<FReentryState> State = MakeShared<FReentryState>();
	State->Craft = TEXT("Capsule");
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, StartReentry(TEXT("Capsule"), 11000.0, -6.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, WatchDescent(this, State), 500.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const AVessel::FFlightConditions& Conditions = Vessel->GetConditions();
		AddInfo(FString::Printf(TEXT("11 km/s entry: peak %.1f g, peak q %.1f kPa, hottest %.0f%%, ablator %.1f kg"), State->PeakG,
			State->PeakQ / 1000.0, State->PeakFraction * 100.0, Conditions.AblatorUsed));
		TestTrue(TEXT("the capsule survived an 11 km/s entry"), !Director.IsCrashed() && Vessel->GetModel().PartCount() == 3);
		TestTrue(TEXT("floating in the ocean"), Conditions.bSplashed);
		TestTrue(TEXT("nothing overheated"), State->PeakFraction < 1.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
