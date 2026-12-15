// Phase 17 tests: the cloud layer seen from high up (M_CloudLayer, drawn by
// Shaders/Public/CloudLayer.ush). It takes over from the volumetric clouds between
// 20 and 40 km, its relief and shadow steps follow the Clouds option, and at every height
// the Sun's light function draws the clouds' shadows (M_SunClouds), not the engine's shadow map.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Flight/QualitySettings.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Planets/CelestialBodyActor.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudLayerHandOverTest, "PlanetSim.Clouds.LayerTakesOverFromOrbit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCloudLayerHandOverTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("our own clouds alone in low orbit"), ACelestialBodyActor::CloudShellShare(300.0), 0.0);
	const double Halfway = ACelestialBodyActor::CloudShellShare(2250.0);
	TestTrue(FString::Printf(TEXT("both at 2250 km (layer %.2f)"), Halfway), Halfway > 0.2 && Halfway < 0.8);
	TestEqual(TEXT("the layer alone above 3000 km"), ACelestialBodyActor::CloudShellShare(3100.0), 1.0);

	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		if (!TestNotNull(TEXT("Earth actor"), Earth) || !TestTrue(TEXT("Earth has a cloud shell"), Earth->HasClouds()))
		{
			return true;
		}
		const UMaterialInstanceDynamic* Layer = Earth->GetCloudMaterial();
		TestTrue(TEXT("the shell draws the cloud layer (M_CloudLayer)"), Layer && Layer->GetMaterial() && Layer->GetMaterial()->GetName() == TEXT("M_CloudLayer"));
		TestTrue(TEXT("cloud shadows from the pad (the light function)"), Director.AreCloudShadowsDrawn());
		TestFalse(TEXT("no cloud shadow map"), Director.IsCloudShadowMapOn());
		Director.PlaceActiveVesselInOrbit(4000e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		Earth->FlushTerrain(Director.GetCameraLocation());
		TestEqual(TEXT("the layer from 4000 km"), Earth->GetCloudFade(), 1.0f);
		TestEqual(TEXT("none of our own from 4000 km"), Director.GetVolumetricCloudFade(), 0.0f);
		TestTrue(TEXT("the layer's shadows are drawn"), Director.AreCloudShadowsDrawn());
		TestFalse(TEXT("they are not a body's shadow"), Director.IsSunShadowed());
		if (UMaterialInstanceDynamic* Layer = Earth->GetCloudMaterial())
		{
			const float Wanted[4] = {4.0f, 6.0f, 12.0f, 24.0f};
			const int32 Quality = FMath::Clamp(PlanetSimQuality::GetLevel(EQualityOption::Clouds), 0, 3);
			TestEqual(TEXT("relief steps follow the Clouds option"), Layer->K2_GetScalarParameterValue(TEXT("Steps")), Wanted[Quality]);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
