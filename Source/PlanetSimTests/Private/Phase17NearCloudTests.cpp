// Phase 17 tests: the clouds near the camera, drawn by our own pass (PlanetSimShaders/CloudPass.h,
// UPlanetClouds). They belong to Earth's air below the far cloud layer, the engine's volumetric
// clouds stay away while they are on, and the wind never carries them faster than one can watch.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/SolarSystem.h"
#include "CloudPass.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Planets/PlanetClouds.h"
#include "Universe/UniverseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNearCloudsTest, "PlanetSim.Clouds.NearCloudsBelongToEarthsLowAir",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNearCloudsTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("our own clouds are on"), UPlanetClouds::IsOn());
	StartFlight();
	TSharedRef<double> CarriedBefore = MakeShared<double>(0.0);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, CarriedBefore](AUniverseDirector& Director) {
		const UPlanetClouds* Near = Director.GetNearClouds();
		if (!TestNotNull(TEXT("the director has them"), Near))
		{
			return true;
		}
		TestTrue(TEXT("shown from the pad"), Near->IsShown());
		const UVolumetricCloudComponent* Old = Director.GetClouds();
		TestTrue(TEXT("instead of the engine's"), !Old || !Old->IsVisible());
		const FLinearColor Ambient = Near->GetAmbient();
		TestTrue(TEXT("what they leave of the sky's light is a share of it"), Ambient.GetMin() > 0.2f && Ambient.GetMax() <= 1.0f);
		// Six hours pass at once.
		*CarriedBefore = Near->GetCarried();
		UUniverseSubsystem* Universe = Director.GetGameInstance()->GetSubsystem<UUniverseSubsystem>();
		Universe->AdvanceTime(6.0 * 3600.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, CarriedBefore](AUniverseDirector& Director) {
		const double Angle = FMath::Abs(FMath::UnwindRadians(Director.GetNearClouds()->GetCarried() - *CarriedBefore));
		const double Km = Angle * astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0;
		TestTrue(FString::Printf(TEXT("the wind has carried them on, but not by hours (%.2f km)"), Km), Km > 0.0 && Km < 5.0);
		Director.PlaceActiveVesselInOrbit(300e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("still shown in orbit, from the maps"), Director.GetNearClouds()->IsShown());
		Director.PlaceActiveVesselInOrbit(5000e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestFalse(TEXT("put away far out: the far layer is enough"), Director.GetNearClouds()->IsShown());
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Earth, 10.0, 20.0, 3000.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestTrue(TEXT("back again low over the ground"), Director.GetNearClouds()->IsShown());
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Mars, 0.0, 0.0, 2000.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestFalse(TEXT("none over Mars"), Director.GetNearClouds()->IsShown());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNearCloudsShadowTest, "PlanetSim.Clouds.ShadowsStayWhileRedrawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNearCloudsShadowTest::RunTest(const FString& Parameters)
{
	constexpr double Frame = 1.0 / 60.0;
	PlanetSimClouds::FShadowFade Fade;
	float Before = 0.0f, Largest = 0.0f;
	auto Run = [&](bool bFollowed, bool bElsewhere, double SunMoved, int32 Frames) {
		bool bSettled = false;
		for (int32 I = 0; I < Frames; ++I)
		{
			bSettled = Fade.Advance(bFollowed, bElsewhere, SunMoved, Frame);
			Largest = FMath::Max(Largest, FMath::Abs(Fade.Share - Before));
			Before = Fade.Share;
		}
		return bSettled;
	};
	TestTrue(TEXT("nothing drawn yet: nothing shown"), Run(true, false, 0.0, 60) && Fade.Share == 0.0f);
	Fade.bDrawn = true;
	TestTrue(TEXT("there within half a second"), Run(true, false, 0.0, 30) && Fade.Share == 1.0f);
	// Its box is made anew every few seconds and the Sun moves on: the old picture stays in use meanwhile.
	Run(true, false, 0.5, 600);
	TestEqual(TEXT("it stays while the camera is followed"), Fade.Share, 1.0f);
	TestTrue(TEXT("and can be drawn again at once"), Fade.CanDraw(false));
	Run(false, false, 0.01, 600);
	TestEqual(TEXT("it stays from high up too, while the Sun is about where it was"), Fade.Share, 1.0f);
	Run(true, true, 0.0, 5);
	TestFalse(TEXT("another place has to wait until it has faded"), Fade.CanDraw(true));
	Run(true, true, 0.0, 30);
	TestTrue(TEXT("then it is drawn there"), Fade.Share == 0.0f && Fade.CanDraw(true));
	Run(true, false, 0.0, 30);
	Run(false, false, 0.1, 30);
	TestEqual(TEXT("gone once the Sun has moved on and nobody redraws it"), Fade.Share, 0.0f);
	TestTrue(FString::Printf(TEXT("never from one frame to the next (%.3f)"), Largest), Largest < 0.05f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNearCloudsContentTest, "PlanetSim.Clouds.NearCloudsHaveTheirTextures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNearCloudsContentTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("the shape noise"), LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudShape.T_CloudShape")));
	TestNotNull(TEXT("the billow noise"), LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudBillows.T_CloudBillows")));
	TestNotNull(TEXT("the high clouds' feathers"), LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudFeathers.T_CloudFeathers")));
	const UTextureRenderTarget2D* Cover = LoadObject<UTextureRenderTarget2D>(nullptr, TEXT("/Game/PlanetSim/Sky/RT_CloudCover.RT_CloudCover"));
	if (TestNotNull(TEXT("what the sky's materials read the cover from"), Cover))
	{
		TestTrue(TEXT("one channel, starting without clouds"), Cover->RenderTargetFormat == RTF_R16f && Cover->ClearColor == FLinearColor::Transparent);
	}
	return true;
}

#endif
