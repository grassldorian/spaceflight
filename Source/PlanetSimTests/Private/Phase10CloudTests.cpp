// Phase 10 tests: Earth's weather in the game. The weather maps exist from the
// start, rebuild as game time passes, depend only on UT (so saves and jumps agree),
// and the volumetric clouds belong to Earth's air: drawn from the pad and from low
// orbit, handed to the far shell high up, gone when the sky atmosphere is on Mars.
// WeatherCore's own behaviour is checked by the standalone tests.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Astro/Constants.h"
#include "Planets/CelestialBodyActor.h"
#include "Planets/PlanetWeather.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase10TestsPrivate
{
	double MeanCover(const TArray<uint8>& Pixels)
	{
		double Sum = 0.0;
		for (int32 Index = 0; Index + 3 < Pixels.Num(); Index += 4)
		{
			const double Low = Pixels[Index] / 255.0, Mid = Pixels[Index + 2] / 255.0, High = Pixels[Index + 3] / 255.0;
			Sum += 1.0 - (1.0 - Low) * (1.0 - Mid) * (1.0 - High);
		}
		return Pixels.Num() > 0 ? Sum / (Pixels.Num() / 4) : 0.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeatherMapsTest, "PlanetSim.Clouds.WeatherMapsFollowGameTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FWeatherMapsTest::RunTest(const FString& Parameters)
{
	using namespace Phase10TestsPrivate;
	StartFlight();
	TSharedRef<int32> BuildsBefore = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, BuildsBefore](AUniverseDirector& Director) {
		UPlanetWeather* Weather = Director.GetWeather();
		if (!TestNotNull(TEXT("Earth has weather"), Weather))
		{
			return true;
		}
		TestTrue(TEXT("the climate grid loaded"), Weather->HasClimate());
		TestTrue(TEXT("maps exist from the start"), Weather->GetBuildCount() >= 1 && Weather->GetMapA() && Weather->GetMapB());
		const double Cover = MeanCover(Weather->GetPixelsA());
		AddInfo(FString::Printf(TEXT("mean cloud cover on the map (unweighted): %.2f"), Cover));
		TestTrue(TEXT("a cloudy planet, not overcast"), Cover > 0.45 && Cover < 0.85);

		// The same UT gives the same maps (what a loaded save sees).
		const double Ut = Director.GetUniversalTime();
		Weather->Rebuild(Ut);
		const TArray<uint8> First = Weather->GetPixelsA();
		Weather->Rebuild(Ut);
		TestTrue(TEXT("the same time, the same sky"), First == Weather->GetPixelsA());
		// Hours later the sky has moved on.
		Weather->Rebuild(Ut + 6.0 * 3600.0);
		int32 Changed = 0;
		for (int32 Index = 0; Index < First.Num(); ++Index)
		{
			Changed += FMath::Abs(static_cast<int32>(First[Index]) - static_cast<int32>(Weather->GetPixelsA()[Index])) > 16 ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("six hours later the clouds have changed (%d texels)"), Changed), Changed > First.Num() / 50);
		Weather->Rebuild(Ut);

		// The clouds draw the cyclone nearest to the camera: it is one of the storms, and stays the
		// one shown until another is clearly nearer. (None while the weather leaves them out.)
		Weather->DayOffset = 283.0;  // September: their season
		Weather->Rebuild(Ut);
		TArray<FVector> Centres;
		for (const weather::Storm& Storm : Weather->GetContext().storms)
		{
			if (weather::CoreOf(Storm).reach > 1.0)
			{
				uint64 Id = 0;
				const double Lat = FMath::DegreesToRadians(Storm.latitude), Lon = FMath::DegreesToRadians(Storm.longitude);
				const FVector Centre(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
				const FVector4 Found = Weather->NearestCyclone(Centre, Id);
				TestTrue(TEXT("the cyclone overhead is the one drawn"), Id == Storm.id && FVector::DotProduct(FVector(Found).GetSafeNormal(), Centre) > 0.999999);
				TestEqual(TEXT("with the model's eye, in km of this planet"), Found.W, weather::CoreOf(Storm).eye * astro::kUniverseScale);
				Centres.Add(Centre);
			}
		}
		TestEqual(FString::Printf(TEXT("cyclones in September only if they are switched on (%d)"), Centres.Num()), Centres.Num() > 0, weather::WeatherSettings().tropicalCyclones);
		if (Centres.Num() > 1)
		{
			uint64 Id = 0;
			Weather->NearestCyclone(Centres[0], Id);
			const uint64 Shown = Id;
			Weather->NearestCyclone((Centres[0] * 0.95 + Centres[1]).GetSafeNormal(), Id);
			TestTrue(TEXT("no flickering between two cyclones"), Id == Shown || Centres.Num() > 2);
		}
		Weather->DayOffset = 0.0;
		Weather->Rebuild(Ut);

		// As game time passes, a rebuild starts on a worker and lands a few frames later.
		*BuildsBefore = Weather->GetBuildCount();
		Weather->Update(Ut + 2.0 * UPlanetWeather::UpdateInterval);
		return true;
	}));
	// How long depends on what else the workers have to do (the terrain is loading): the step's
	// own time limit decides when it has been too long.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [BuildsBefore](AUniverseDirector& Director) {
		UPlanetWeather* Weather = Director.GetWeather();
		Weather->Update(Director.GetUniversalTime() + 2.0 * UPlanetWeather::UpdateInterval);
		return Weather->GetBuildCount() > *BuildsBefore;
	}, 30.0));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudLayerTest, "PlanetSim.Clouds.LayerBelongsToEarthsAir",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCloudLayerTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestEqual(TEXT("volumetric clouds drawn from the pad"), Director.GetVolumetricCloudFade(), 1.0f);
		const ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		TestTrue(TEXT("Earth keeps a far cloud shell"), Earth && Earth->HasClouds());
		// Far out, the flat shell takes over.
		Director.PlaceActiveVesselInOrbit(30000e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestEqual(TEXT("no volumetric clouds from 30,000 km"), Director.GetVolumetricCloudFade(), 0.0f);
		ACelestialBodyActor* Earth = Director.GetBodyActor(astro::BodyId::Earth);
		Earth->FlushTerrain(Director.GetCameraLocation());
		TestEqual(TEXT("the far shell is drawn instead"), Earth->GetCloudFade(), 1.0f);
		// Near Mars the sky atmosphere moves there, and Earth's clouds go with Earth's air.
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Mars, 0.0, 0.0, 2000.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestEqual(TEXT("no Earth clouds over Mars"), Director.GetVolumetricCloudFade(), 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
