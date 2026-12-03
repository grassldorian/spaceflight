// Phase 11 tests: where the air condenses round a rocket near Mach 1 and the slope of its shock
// waves, the Milky Way behind the stars, and eclipses in play: the Moon's shadow dims the
// Earth's air and brings out the stars and the corona, and a ship behind the Moon is in its shadow.
// The eclipse search itself is checked by the standalone tests.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "FX/FxMath.h"
#include "Planets/SkyActor.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShockMathTest, "PlanetSim.Fx.CollarsAndMachCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FShockMathTest::RunTest(const FString& Parameters)
{
	using namespace PlanetSimFx;
	// A nose cone (4 m) on a 1.25 m radius stage (16 m), then one of 2 m radius by way of an adapter (2 m).
	TArray<double> Outline;
	constexpr double Step = 0.2;
	for (double X = 0.0; X <= 50.0; X += Step)
	{
		Outline.Add(X < 4.0 ? 1.25 * X / 4.0 : X < 20.0 ? 1.25 : X < 22.0 ? 1.25 + 0.75 * (X - 20.0) / 2.0 : 2.0);
	}
	const TArray<FCollar> Collars = CollarStations(Outline, Step, 4);
	TestEqual(TEXT("one collar behind each shoulder"), Collars.Num(), 2);
	if (Collars.Num() == 2)
	{
		TestTrue(FString::Printf(TEXT("the wide stage's is the strongest (at %.1f m)"), Collars[0].X), FMath::Abs(Collars[0].X - 22.0) < 1.0);
		TestTrue(FString::Printf(TEXT("the other is behind the nose (at %.1f m)"), Collars[1].X), FMath::Abs(Collars[1].X - 4.0) < 1.0);
		TestTrue(TEXT("each as wide as the body there"), FMath::Abs(Collars[0].Radius - 2.0) < 0.1 && FMath::Abs(Collars[1].Radius - 1.25) < 0.1);
	}
	TestEqual(TEXT("at most as many as asked for"), CollarStations(Outline, Step, 1).Num(), 1);
	TArray<double> Cylinder;
	Cylinder.Init(1.0, 100);
	TestEqual(TEXT("none on a plain cylinder"), CollarStations(Cylinder, Step, 4).Num(), 0);

	TestTrue(TEXT("the Mach cone is 45 degrees at Mach 1.41"), FMath::Abs(MachConeSlope(FMath::Sqrt(2.0)) - 1.0) < 1e-6);
	TestTrue(TEXT("and narrows with speed"), MachConeSlope(3.0) < MachConeSlope(2.0) && MachConeSlope(0.9) == 0.0);
	TestTrue(TEXT("shock waves show in dense air past Mach 1"),
		ShockWaveIntensity(1.5, 1.0) > 0.95 && ShockWaveIntensity(0.95, 1.0) == 0.0 && ShockWaveIntensity(2.0, 0.01) < 0.05);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEclipseTest, "PlanetSim.Sky.EclipsesAndTheMilkyWay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEclipseTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestFalse(TEXT("no shadow on the pad"), Director.IsSunShadowed());
		TestEqual(TEXT("full sunlight on the pad"), Director.GetEclipseHere(), 1.0);
		const UProceduralMeshComponent* Mesh = Director.GetSky() ? Director.GetSky()->FindComponentByClass<UProceduralMeshComponent>() : nullptr;
		TestTrue(TEXT("the sky has the Milky Way"), Mesh && Mesh->GetNumSections() >= 4);
		Director.GetActiveVesselActor()->PsEclipse(TEXT("total"), 300.0f, 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("the Moon's shadow is drawn"), Director.IsSunShadowed());
		TestTrue(FString::Printf(TEXT("the middle of the eclipse is dark (%.3f of the Sun)"), Director.GetEclipseShare()), Director.GetEclipseShare() < 0.02 && Director.GetEclipseHere() < 0.1);
		const UProceduralMeshComponent* Mesh = Director.GetSky()->FindComponentByClass<UProceduralMeshComponent>();
		TestTrue(TEXT("the corona is out"), Mesh && Mesh->GetNumSections() >= 5);
		Director.GetActiveVesselActor()->PsEclipse(TEXT("lunar"), 100000.0f, 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("over the eclipsed Moon"), Director.GetActiveVesselAltitude() < 200e3);
		TestEqual(TEXT("no air around the Moon to dim"), Director.GetEclipseHere(), 1.0);
		// Low over the Moon's night side: in its own shadow.
		Director.GetActiveVesselActor()->PsLandSunlit(TEXT("Moon"), -60.0f, 50000.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("a ship behind the Moon is in its shadow"), Director.IsSunShadowed());
		Director.PlaceActiveVesselInOrbit(400e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
