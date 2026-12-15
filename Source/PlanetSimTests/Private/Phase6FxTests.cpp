// Phase 6 tests: the effects maths (colours and plume shapes), and in play that
// plumes widen with altitude, reentry wraps the capsule in plasma and sparks,
// explosions and separations make particles, and engine noise muffles in vacuum.
#include "FlightTestUtils.h"

#include "ProceduralMeshComponent.h"
#include "Tests/AutomationEditorCommon.h"

#include "FX/FxManager.h"
#include "FX/FxMath.h"
#include "FX/VesselFxComponent.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFxMathTest, "PlanetSim.Fx.ColoursAndPlumeShapes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFxMathTest::RunTest(const FString& Parameters)
{
	using namespace PlanetSimFx;
	const FLinearColor Red = BlackBodyColor(1500.0);
	TestTrue(TEXT("1500 K glows red-orange"), Red.R >= Red.G && Red.G > Red.B);
	const FLinearColor White = BlackBodyColor(6500.0);
	TestTrue(TEXT("6500 K is near white"), White.R > 0.9f && White.G > 0.85f && White.B > 0.8f);
	auto Glow = [](double Kelvin) { const FLinearColor C = HeatGlow(Kelvin); return FMath::Max3(C.R, C.G, C.B); };
	TestTrue(TEXT("no glow below 750 K"), Glow(700.0) == 0.0f);
	TestTrue(TEXT("hotter is brighter"), Glow(1800.0) > 2.0f * Glow(1200.0));

	const FPlumeShape SeaLevel = PlumeShape(1.6, 101325.0, 1.0, EPropellantKind::Kerolox);
	const FPlumeShape Vacuum = PlumeShape(1.6, 0.0, 1.0, EPropellantKind::Kerolox);
	const FPlumeShape High = PlumeShape(1.6, 5000.0, 1.0, EPropellantKind::Kerolox);
	TestTrue(TEXT("a sea-level plume is a narrow column"), SeaLevel.EndRadius < 1.3 * SeaLevel.ExitRadius);
	TestTrue(TEXT("a vacuum plume spreads wide"), Vacuum.EndRadius > 4.0 * SeaLevel.EndRadius);
	TestTrue(TEXT("the plume widens steadily with altitude"), High.EndRadius > SeaLevel.EndRadius && High.EndRadius < Vacuum.EndRadius);
	TestTrue(TEXT("shock diamonds at sea level, none in vacuum"), SeaLevel.Diamonds > 0 && Vacuum.Diamonds == 0);
	TestTrue(TEXT("a diamond is a bright band"), PlumeBrightness(SeaLevel, 0.6 * 0.6 / SeaLevel.Diamonds) > PlumeBrightness(SeaLevel, 0.6 * 1.1 / SeaLevel.Diamonds));
	TestTrue(TEXT("hydrogen burns fainter than kerosene"),
		PlumeShape(1.6, 101325.0, 1.0, EPropellantKind::Hydrolox).Brightness < SeaLevel.Brightness);

	const FLinearColor Bright = HeatGlow(1800.0), Hottest = HeatGlow(3000.0);
	TestTrue(TEXT("bright orange metal keeps a trace of blue, so that it doesn't turn lemon"), Bright.G < 0.45f * Bright.R && Bright.B > 0.1f * Bright.G);
	TestTrue(TEXT("the hottest is bright, not blinding"), Hottest.R > 4.0f && Hottest.R < 10.0f);

	const FReentryLook First = ReentryLook(1.0e5, 7600.0, 1.85, 3.0, 1.85);
	const FReentryLook Orbit = ReentryLook(1.5e6, 7600.0, 1.85, 3.0, 1.85);
	const FReentryLook Moon = ReentryLook(3.4e6, 10800.0, 1.85, 3.0, 1.85);
	TestTrue(TEXT("no glow without heat"), ReentryLook(4.0e4, 7600.0, 1.85, 3.0, 1.85).Brightness == 0.0);
	TestTrue(TEXT("more heat, more glow, without an end"), First.Brightness < 0.5 * Orbit.Brightness && Orbit.Brightness < 0.8 * Moon.Brightness);
	TestTrue(TEXT("and a longer wake"), First.WakeLength < Orbit.WakeLength && Orbit.WakeLength < Moon.WakeLength);
	TestTrue(TEXT("pink at first, orange from orbit, magenta from the Moon"),
		First.Wake.B > 0.8f * First.Wake.G && Orbit.Wake.B < 0.5f * Orbit.Wake.G && Moon.Wake.B > Moon.Wake.G);
	TestTrue(TEXT("a larger craft has a longer wake"), ReentryLook(1.5e6, 7600.0, 1.85, 30.0, 15.0).WakeLength > 1.5 * Orbit.WakeLength);
	TestTrue(TEXT("no plasma without heating"), PlasmaIntensity(1.0e4) == 0.0 && PlasmaIntensity(2.0e6) == 1.0);
	TestTrue(TEXT("the vapour cone peaks at Mach 1 in dense air"),
		VaporConeIntensity(1.0, 1.0) > 0.9 && VaporConeIntensity(1.5, 1.0) < 0.01 && VaporConeIntensity(1.0, 0.1) == 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlumeAltitudeTest, "PlanetSim.Fx.PlumesWidenWithAltitude",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlumeAltitudeTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		double SeaLevelRadius = 0.0;
		float SeaLevelSound = 0.0f;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		Vessel->ActivateNextStage();  // light the booster
		Vessel->SetThrottle(1.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		const UVesselFxComponent* Fx = Director.GetActiveVesselActor()->GetFx();
		TestEqual(TEXT("one engine burning"), Fx->GetBurningEngineCount(), 1);
		State->SeaLevelRadius = Fx->GetPlumeEndRadius();
		State->SeaLevelSound = Fx->GetEngineSoundLevel();
		AddInfo(FString::Printf(TEXT("sea level: plume %.1f m long, %.1f m wide at the end; engine sound %.2f"), Fx->GetPlumeLength(),
			2.0 * State->SeaLevelRadius, State->SeaLevelSound));
		TestTrue(TEXT("exhaust smoke and ground clouds"), Director.GetFx()->GetParticleCount() > 20);
		TestTrue(TEXT("the engines shake the camera near the ground"), Fx->GetShake() > 0.05f);
		TestTrue(TEXT("the engine is heard"), State->SeaLevelSound > 0.3f);
		// Same engine, same throttle, now in vacuum.
		Director.PlaceActiveVesselInOrbit(120e3);
		Director.GetActiveVesselActor()->SetThrottle(1.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		const UVesselFxComponent* Fx = Director.GetActiveVesselActor()->GetFx();
		AddInfo(FString::Printf(TEXT("vacuum: plume %.1f m long, %.1f m wide at the end; engine sound %.2f"), Fx->GetPlumeLength(),
			2.0 * Fx->GetPlumeEndRadius(), Fx->GetEngineSoundLevel()));
		TestTrue(FString::Printf(TEXT("the plume is far wider in vacuum (%.1f m vs %.1f m)"), Fx->GetPlumeEndRadius(), State->SeaLevelRadius),
			Fx->GetPlumeEndRadius() > 3.0 * State->SeaLevelRadius);
		TestTrue(TEXT("the engine sounds muffled in vacuum"), Fx->GetEngineSoundLevel() < 0.6f * State->SeaLevelSound);
		Director.GetActiveVesselActor()->SetThrottle(0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const UVesselFxComponent* Fx = Director.GetActiveVesselActor()->GetFx();
		TestEqual(TEXT("no plume with the throttle closed"), Fx->GetBurningEngineCount(), 0);
		TestTrue(TEXT("silent with the throttle closed"), Fx->GetEngineSoundLevel() == 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReentryFxTest, "PlanetSim.Fx.ReentryPlasmaAt7And11KmPerSecond",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FReentryFxTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		double Peak[2] = {0.0, 0.0};
		double Thickness[2] = {0.0, 0.0};
		double Off = 0.0;
		float PeakShake = 0.0f;
		int32 PeakParticles = 0;
		float PeakWind = 0.0f;
		int32 Run = 0;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto Start = [](double Speed, double Angle) {
		return [Speed, Angle](AUniverseDirector& Director) {
			Director.LaunchCraftName = TEXT("Capsule");
			Director.RelaunchCraft();
			Director.PlaceActiveVesselOnReentry(Speed, Angle, 78e3);
			Director.RequestWarpIndex(FourX);
			return true;
		};
	};
	// Watches the entry down to 30 km.
	auto Watch = [this, State](int32 Run) {
		return [this, State, Run](AUniverseDirector& Director) {
			const UVesselFxComponent* Fx = Director.GetActiveVesselActor()->GetFx();
			if (Fx->GetPlasmaIntensity() > 0.5)
			{
				// The map of the craft's shape keeps up with the air.
				State->Thickness[Run] = Fx->GetFlowMap().thickness;
				const FVector Air = Director.GetAtmosphereState(Director.GetActiveVesselActor()).AirVelocityWorld.GetSafeNormal();
				const FVector Mapped = Director.GetActiveVesselActor()->GetHull()->GetComponentQuat().RotateVector(PlanetSim::DirectionToUnreal(Fx->GetFlowMap().downstream));
				State->Off = FMath::Max(State->Off, 1.0 + FVector::DotProduct(Air, Mapped));
			}
			State->Peak[Run] = FMath::Max(State->Peak[Run], Fx->GetPlasmaIntensity());
			State->PeakShake = FMath::Max(State->PeakShake, Fx->GetShake());
			State->PeakWind = FMath::Max(State->PeakWind, Fx->GetWindSoundLevel());
			State->PeakParticles = FMath::Max(State->PeakParticles, Director.GetFx()->GetParticleCount());
			if (Director.IsCrashed() || Director.GetActiveVesselAltitude() < 20e3)
			{
				Director.RequestWarpIndex(0);
				return true;
			}
			return false;
		};
	};
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, Start(3415.0, -2.2)));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("no plasma in the thin air at 78 km"), Director.GetActiveVesselActor()->GetFx()->GetPlasmaIntensity() < 0.05);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, Watch(0), 400.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AddInfo(FString::Printf(TEXT("From low orbit: peak plasma %.2f, shake %.2f, wind %.2f, particles %d"), State->Peak[0], State->PeakShake,
			State->PeakWind, State->PeakParticles));
		TestTrue(TEXT("a LEO entry glows"), State->Peak[0] > 0.3);
		TestTrue(TEXT("sparks stream off the shield"), State->PeakParticles > 10);
		TestTrue(TEXT("the glow is drawn round the capsule's shape"), State->Thickness[0] > 1.0 && State->Thickness[0] < 2.5 && State->Off < 0.02);
		TestTrue(TEXT("the capsule shakes"), State->PeakShake > 0.2f);
		TestTrue(TEXT("the air roars"), State->PeakWind > 0.3f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, Start(4840.0, -10.5)));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, Watch(1), 400.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AddInfo(FString::Printf(TEXT("Lunar return: peak plasma %.2f"), State->Peak[1]));
		TestTrue(TEXT("a lunar return glows at least as hard"), State->Peak[1] >= State->Peak[0] && State->Peak[1] > 0.8);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventFxTest, "PlanetSim.Fx.ExplosionsAndSeparations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEventFxTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		int32 Before = 0;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.PlaceActiveVesselInOrbit(120e3);  // no smoke or ground clouds up here
		Director.GetFx()->ClearAll();
		AVessel* Vessel = Director.GetActiveVesselActor();
		Vessel->ActivateNextStage();  // booster engines (no particles at zero throttle)
		Vessel->ActivateNextStage();  // separation
		TestTrue(FString::Printf(TEXT("separation puffs (%d particles)"), Director.GetFx()->GetParticleCount()), Director.GetFx()->GetParticleCount() >= 20);
		State->Before = Director.GetFx()->GetParticleCount();
		// Blow up the booster's engine.
		for (AVessel* Other : Director.GetVessels())
		{
			if (Other != Vessel)
			{
				Other->DestroyParts({Other->GetModel().GetCraft().parts.back().id}, TEXT("exploded"));
				break;
			}
		}
		TestTrue(FString::Printf(TEXT("an explosion (%d -> %d particles)"), State->Before, Director.GetFx()->GetParticleCount()),
			Director.GetFx()->GetParticleCount() > State->Before + 30);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(10.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(FString::Printf(TEXT("fireballs and sparks die away (%d left)"), Director.GetFx()->GetParticleCount()),
			Director.GetFx()->GetParticleCount() < 30);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
