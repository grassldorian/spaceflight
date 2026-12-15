// End-to-end Phase 1 tests: frames, rails warp and SOI transitions in a real
// play-in-editor session.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Planets/LaunchPadActor.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailsWarpKeepsOrbitTest, "PlanetSim.Flight.RailsWarpKeepsOrbit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRailsWarpKeepsOrbitTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		double Periapsis = 0.0;
		double StartTime = 0.0;
	};
	TSharedRef<FState> State = MakeShared<FState>();

	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(150e3);
		TestTrue(TEXT("100,000x warp allowed in a 150 km orbit"), Director.RequestWarpIndex(HundredThousandX));
		TestTrue(TEXT("on rails"), Director.IsOnRails());
		State->Periapsis = Director.GetActiveVesselOrbit().PeriapsisRadius();
		State->StartTime = Director.GetUniversalTime();

		// 30 days in 715 s steps: about one frame at 100,000x and 60 fps.
		for (int32 Index = 0; Index < 1620; ++Index)
		{
			Director.AdvanceOnRails(1600.0 * astro::kTimeScale);
		}
		TestTrue(TEXT("30 days passed"), Director.GetUniversalTime() - State->StartTime >= 30.0 * astro::kSecondsPerDay);
		const double Drift = FMath::Abs(Director.GetActiveVesselOrbit().PeriapsisRadius() - State->Periapsis);
		TestTrue(FString::Printf(TEXT("periapsis drift after 30 days on rails is %.6f m (< 1 m)"), Drift), Drift < 1.0);
		TestEqual(TEXT("still orbiting Earth"), static_cast<int32>(Director.GetReferenceBody()), static_cast<int32>(astro::BodyId::Earth));

		// Back to physics for a while; the next step re-packs the orbit from physics state.
		TestTrue(TEXT("back to 1x"), Director.RequestWarpIndex(0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		TestTrue(TEXT("rails again"), Director.RequestWarpIndex(HundredThousandX));
		const double Drift = FMath::Abs(Director.GetActiveVesselOrbit().PeriapsisRadius() - State->Periapsis);
		TestTrue(FString::Printf(TEXT("periapsis drift after physics -> rails round trip is %.6f m (< 1 m)"), Drift), Drift < 1.0);
		Director.RequestWarpIndex(0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoonSoiTransitionTest, "PlanetSim.Flight.MoonSoiTransition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMoonSoiTransitionTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		Director.PlaceActiveVesselOnLunarTransfer();
		TestTrue(TEXT("100,000x warp allowed on the transfer"), Director.RequestWarpIndex(HundredThousandX));
		const int32 TransitionsBefore = Director.GetSoiTransitionCount();

		bool bReachedMoon = false;
		double ClosestToMoonKm = TNumericLimits<double>::Max();
		for (int32 Index = 0; Index < 600 && Director.IsOnRails(); ++Index)  // up to ~11 days
		{
			Director.AdvanceOnRails(1600.0 * astro::kTimeScale);
			if (Director.GetReferenceBody() == astro::BodyId::Moon)
			{
				bReachedMoon = true;
				ClosestToMoonKm = FMath::Min(ClosestToMoonKm, Director.GetActiveVesselState().position.Length() / 1000.0);
				TestTrue(TEXT("inside the Moon's SOI while it is the reference body"),
					Director.GetActiveVesselState().position.Length() <= astro::BodySoiRadius(astro::BodyId::Moon) * 1.0001);
			}
		}
		TestTrue(TEXT("entered the Moon's SOI"), bReachedMoon);
		TestTrue(TEXT("SOI transitions were counted"), Director.GetSoiTransitionCount() > TransitionsBefore);
		AddInfo(FString::Printf(TEXT("Closest sampled distance to the Moon's centre: %.0f km"), ClosestToMoonKm));
		Director.RequestWarpIndex(0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
