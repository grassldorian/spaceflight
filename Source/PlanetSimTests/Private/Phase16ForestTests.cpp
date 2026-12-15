// The home planet's forests (Phase 16): trees round the camera where the surface map has cover, none
// left from orbit, the same ones on every visit, and fewer on Low than on High.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Flight/QualitySettings.h"
#include "Planets/CelestialBodyActor.h"
#include "Planets/ForestComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase16TestsPrivate
{
	// Rain forest in the hills of Sunland (as in the shots home_trees and home_forest).
	constexpr double ForestLatitude = -2.0;
	constexpr double ForestLongitude = 23.0;

	struct FState
	{
		int32 Trees = 0;
		int32 Tiles = 0;
		int32 Landscape = 0;  // the player's own choice, put back at the end
	};

	UForestComponent* Settle(AUniverseDirector& Director, double Height)
	{
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Earth, ForestLatitude, ForestLongitude, Height);
		ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		if (!Earth)
		{
			return nullptr;
		}
		Earth->FlushTerrain(Director.GetCameraLocation(), 30.0);
		return Earth->GetForest();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForestAroundTheCameraTest, "PlanetSim.Planets.ForestsAroundTheCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FForestAroundTheCameraTest::RunTest(const FString& Parameters)
{
	using namespace Phase16TestsPrivate;
	TSharedRef<FState> State = MakeShared<FState>();
	State->Landscape = PlanetSimQuality::GetOwn(EQualityOption::Landscape);
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		PlanetSimQuality::SetOwn(EQualityOption::Landscape, 2);  // High
		UForestComponent* Forest = Settle(Director, 30.0);
		if (!TestNotNull(TEXT("Earth has a forest"), Forest))
		{
			return true;
		}
		State->Trees = Forest->GetTreeCount();
		State->Tiles = Forest->GetTileCount();
		AddInfo(FString::Printf(TEXT("High, 30 m over the rain forest: %d trees in %d tiles, drawn to %.0f m"), State->Trees, State->Tiles,
			UForestComponent::DrawDistance()));
		TestTrue(TEXT("settled"), Forest->IsSettled());
		TestTrue(TEXT("a forest round the camera"), State->Trees > 20000 && State->Tiles > 10);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		// From orbit the trees are dropped, and coming back brings the same ones.
		Director.PlaceActiveVesselInOrbit(150e3);
		ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		Earth->FlushTerrain(Director.GetCameraLocation(), 30.0);
		TestEqual(TEXT("no trees from orbit"), Earth->GetForest()->GetTreeCount(), 0);
		UForestComponent* Forest = Settle(Director, 30.0);
		TestEqual(TEXT("the same trees on coming back"), Forest->GetTreeCount(), State->Trees);
		TestEqual(TEXT("in the same tiles"), Forest->GetTileCount(), State->Tiles);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		// Low draws fewer trees, less far.
		PlanetSimQuality::SetOwn(EQualityOption::Landscape, 0);
		UForestComponent* Forest = Settle(Director, 30.0);
		const int32 LowTrees = Forest->GetTreeCount();
		AddInfo(FString::Printf(TEXT("Low: %d trees in %d tiles, drawn to %.0f m"), LowTrees, Forest->GetTileCount(), UForestComponent::DrawDistance()));
		TestTrue(TEXT("Low draws far fewer trees"), LowTrees > 0 && LowTrees < State->Trees / 4);
		TestTrue(TEXT("Low draws them less far"), UForestComponent::DrawDistance() < 1000.0);
		PlanetSimQuality::SetOwn(EQualityOption::Landscape, State->Landscape);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
