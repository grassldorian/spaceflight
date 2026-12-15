// Phase 7 tests: quadtree terrain refines around the camera from real height
// data, a lander touches down on real Moon terrain at the Apollo 11 site, the sky
// shows the star catalogue and the planets where the ephemeris puts them, and
// bodies beyond the render distance keep their apparent size in scaled space.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Planets/CelestialBodyActor.h"
#include "Planets/PlanetClouds.h"
#include "Planets/SkyActor.h"
#include "Astro/Constants.h"
#include "Terrain/Quadtree.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase7TestsPrivate
{
	constexpr double Apollo11Latitude = 0.67408;
	constexpr double Apollo11Longitude = 23.47297;

	astro::Vec3d LatLon(double LatitudeDeg, double LongitudeDeg)
	{
		return astro::LatLonAltToBodyFixed(FMath::DegreesToRadians(LatitudeDeg), FMath::DegreesToRadians(LongitudeDeg), 0.0, 1.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainRefinesTest, "PlanetSim.Planets.TerrainRefinesAroundTheCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTerrainRefinesTest::RunTest(const FString& Parameters)
{
	using namespace Phase7TestsPrivate;
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const terrain::TerrainModel* Earth = Director.GetTerrain(astro::BodyId::Earth);
		const terrain::TerrainModel* Moon = Director.GetTerrain(astro::BodyId::Moon);
		if (!TestNotNull(TEXT("Earth terrain"), Earth) || !TestNotNull(TEXT("Moon terrain"), Moon))
		{
			return true;
		}
		TestTrue(TEXT("Earth has measured heights"), Earth->HasData());
		TestTrue(TEXT("the Moon has measured heights"), Moon->HasData());
		// The home planet (Data/Planet/home.txt).
		TestTrue(TEXT("the open ocean is sea"), Earth->IsWater(LatLon(0.0, -150.0)) && Earth->SurfaceHeight(LatLon(0.0, -150.0)) == 0.0);
		// The Spine: its crests within half a degree (the rivers cut valleys deep into it).
		double Crest = -1.0e9;
		for (int32 A = -5; A <= 5; ++A)
		{
			for (int32 B = -5; B <= 5; ++B)
			{
				Crest = FMath::Max(Crest, Earth->DataHeight(LatLon(12.0 + 0.1 * A, 30.0 + 0.1 * B)));
			}
		}
		TestTrue(FString::Printf(TEXT("Sunland's Spine is land, high up (%.0f m)"), Crest), !Earth->IsWater(LatLon(12.0, 30.0)) && Crest > 3500.0);
		// Some 600 m out from its shore; its level on the 8192 map is 386 m.
		const double Astrum = Earth->SurfaceHeight(LatLon(53.0, -103.0));
		TestTrue(FString::Printf(TEXT("the lake in crater Astrum is water, high up (%.1f m)"), Astrum), Earth->IsWater(LatLon(53.0, -103.0)) &&
			Astrum > 376.0 && Astrum < 396.0);
		TestEqual(TEXT("the pad's disc is flat at sea level"), Earth->Height(LatLon(28.5729, -80.649)), 0.0, 1e-6);

		ACelestialBodyActor* EarthActor = Director.GetBodyActor(astro::BodyId::Earth);
		if (!TestNotNull(TEXT("Earth actor"), EarthActor))
		{
			return true;
		}
		EarthActor->FlushTerrain(Director.GetCameraLocation());
		AddInfo(FString::Printf(TEXT("Earth at the pad: %d chunks drawn, deepest level %d of %d, %d built"), EarthActor->GetVisibleChunkCount(),
			EarthActor->GetDeepestVisibleLevel(), EarthActor->GetMaxLevel(), EarthActor->GetBuiltChunkCount()));
		TestTrue(TEXT("full detail under the camera"), EarthActor->GetDeepestVisibleLevel() >= EarthActor->GetMaxLevel() - 1);
		TestTrue(TEXT("a sensible number of chunks"), EarthActor->GetVisibleChunkCount() > 50 && EarthActor->GetVisibleChunkCount() < 2500);
		TestEqual(TEXT("nothing left to build"), EarthActor->GetWantedMissingCount(), 0);
		TestTrue(TEXT("Earth has a cloud shell"), EarthActor->HasClouds());
		TestEqual(TEXT("no clouds drawn from the ground"), EarthActor->GetCloudFade(), 0.0f);
		const double Radar = Director.GetActiveVesselSurfaceAltitude();
		TestTrue(FString::Printf(TEXT("the rocket stands on the pad (%.1f m above the ground)"), Radar), Radar > 1.0 && Radar < 60.0);
		return true;
	}));
	// Still standing after a few seconds: the pad and its flat disc agree.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		TestFalse(TEXT("not crashed"), Director.IsCrashed());
		TestTrue(TEXT("still on the pad"), Director.GetActiveVesselSurfaceAltitude() < 60.0);
		// From orbit the clouds appear and the terrain coarsens.
		Director.PlaceActiveVesselInOrbit(150e3);
		ACelestialBodyActor* EarthActor = Director.GetBodyActor(astro::BodyId::Earth);
		EarthActor->FlushTerrain(Director.GetCameraLocation());
		AddInfo(FString::Printf(TEXT("Earth from 150 km: %d chunks, deepest level %d"), EarthActor->GetVisibleChunkCount(),
			EarthActor->GetDeepestVisibleLevel()));
		TestTrue(TEXT("coarser from orbit"), EarthActor->GetDeepestVisibleLevel() < EarthActor->GetMaxLevel() - 4);
		// In low orbit our own clouds draw the weather; the far layer waits until 1500 km (Phase17CloudTests.cpp).
		TestTrue(TEXT("our own clouds from low orbit"), Director.GetNearClouds() && Director.GetNearClouds()->IsShown());
		TestEqual(TEXT("without the far layer"), EarthActor->GetCloudFade(), 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoonLandingTest, "PlanetSim.Planets.LandOnRealMoonTerrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMoonLandingTest::RunTest(const FString& Parameters)
{
	using namespace Phase7TestsPrivate;
	struct FState
	{
		double Integral = 0.0;
		double LandedTime = 0.0;
		double LowestSpeed = 0.0;
		int32 Parts = 0;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		Director.LaunchCraftName = TEXT("Lander");
		Director.RelaunchCraft();
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Moon, Apollo11Latitude, Apollo11Longitude, 300.0);
		AVessel* Vessel = Director.GetActiveVesselActor();
		State->Parts = Vessel->GetModel().PartCount();
		TestEqual(TEXT("the lander has a pod, tank, engine and three legs"), State->Parts, 6);
		TestEqual(TEXT("in the Moon's frame"), Director.GetReferenceBody(), astro::BodyId::Moon);
		Vessel->SetSasEnabled(true);
		Vessel->SetSasMode(ESasMode::Stability);
		Vessel->ActivateNextStage();  // descent engine
		if (ACelestialBodyActor* Moon = Director.GetBodyActor(astro::BodyId::Moon))
		{
			Moon->FlushTerrain(Director.GetCameraLocation());
			AddInfo(FString::Printf(TEXT("Moon terrain under the lander: %d chunks, deepest level %d of %d"), Moon->GetVisibleChunkCount(),
				Moon->GetDeepestVisibleLevel(), Moon->GetMaxLevel()));
			// Vertices a few metres apart, 300 m up (the deepest level is the one for 1 m features).
			const double Spacing = UE_DOUBLE_HALF_PI * astro::GetBody(astro::BodyId::Moon).meanRadius / (terrain::kChunkQuads * double(1 << Moon->GetDeepestVisibleLevel()));
			TestTrue(FString::Printf(TEXT("fine detail under the lander (%.1f m between vertices)"), Spacing), Spacing < 10.0);
		}
		const double Radar = Director.GetActiveVesselSurfaceAltitude();
		TestTrue(FString::Printf(TEXT("hovering about 300 m up (%.0f m)"), Radar), FMath::Abs(Radar - 300.0) < 5.0);
		return true;
	}));
	// A simple descent controller: aim for a sink rate that shrinks with height.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		if (Director.IsCrashed() || !Vessel)
		{
			AddError(TEXT("The lander crashed."));
			return true;
		}
		const FAtmosphereState Air = Director.GetAtmosphereState(Vessel);
		const FVector Up = Director.GetLocalUp(Vessel->GetCenterOfMassWorld());
		const double Sink = FVector::DotProduct(Air.AirVelocityWorld, Up);
		const double Height = Air.SurfaceAltitude - 2.5;  // centre of mass to feet, roughly
		const double Target = Height > 3.0 ? -FMath::Clamp(0.12 * Height + 1.0, 1.0, 12.0) : -0.8;
		const double Dt = Vessel->GetWorld()->GetDeltaSeconds();
		State->Integral = FMath::Clamp(State->Integral + (Target - Sink) * Dt * 0.15, -0.3, 0.6);
		const double Hover = 0.36;
		Vessel->SetThrottle(Vessel->GetConditions().bLanded ? 0.0f : static_cast<float>(FMath::Clamp(Hover + State->Integral + 0.35 * (Target - Sink), 0.0, 1.0)));
		if (Vessel->GetConditions().bLanded)
		{
			State->LandedTime += Dt;
			if (State->LandedTime > 3.0)
			{
				return true;
			}
		}
		return false;
	}, 180.0));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, State](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		const FAtmosphereState Air = Director.GetAtmosphereState(Vessel);
		const double Speed = Air.AirVelocityWorld.Size();
		const terrain::TerrainModel* Moon = Director.GetTerrain(astro::BodyId::Moon);
		const astro::Vec3d BodyFixed =
			(astro::BodyFixedToEcliptic(astro::BodyId::Moon, Director.GetUniversalTime()).Transposed() * Director.GetActiveVesselState().position).Normalized();
		const double Ground = Moon->SurfaceHeight(BodyFixed);
		const double Data = Moon->DataHeight(BodyFixed);
		AddInfo(FString::Printf(TEXT("Landed: ground %.1f m (LOLA %.1f m) below the reference sphere, centre of mass %.2f m above it, %.2f m/s"), Ground,
			Data, Air.SurfaceAltitude, Speed));
		TestFalse(TEXT("not crashed"), Director.IsCrashed());
		TestTrue(TEXT("landed"), Vessel->GetConditions().bLanded);
		TestEqual(TEXT("nothing broke"), Vessel->GetModel().PartCount(), State->Parts);
		TestTrue(TEXT("at rest"), Speed < 0.3);
		TestTrue(TEXT("standing on its legs"), Air.SurfaceAltitude > 1.0 && Air.SurfaceAltitude < 4.0);
		TestEqual(TEXT("Tranquility Base lies about 770 m below the reference sphere (LOLA, relief x0.4)"), Data, -1921.0 * 0.4, 15.0);
		TestTrue(TEXT("detail and craters stay close to the measured surface"), FMath::Abs(Ground - Data) < 100.0);
		TestTrue(TEXT("the legs took the landing"), Vessel->GetConditions().bLanded && !Vessel->GetConditions().bSplashed);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkyTest, "PlanetSim.Planets.StarsAndPlanetsInTheSky",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSkyTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const ASkyActor* Sky = Director.GetSky();
		if (!TestNotNull(TEXT("sky"), Sky))
		{
			return true;
		}
		TestTrue(FString::Printf(TEXT("the Bright Star Catalog (%d stars)"), Sky->GetStarCount()), Sky->GetStarCount() > 9000);
		// Polaris sits next to the celestial pole: in ecliptic axes (0, sin e, cos e).
		const astro::Vec3d Polaris = ASkyActor::EquatorialToEcliptic(37.9529, 89.2641);
		const double Obliquity = FMath::DegreesToRadians(23.4393);
		TestTrue(TEXT("Polaris is within a degree of the pole"),
			FMath::RadiansToDegrees(astro::AngleBetween(Polaris, astro::Vec3d(0.0, FMath::Sin(Obliquity), FMath::Cos(Obliquity)))) < 1.0);

		const double Ut = Director.GetUniversalTime();
		const ASkyActor::FPlanetPoint* Mars = Sky->FindPlanet(astro::BodyId::Mars);
		if (!TestNotNull(TEXT("Mars"), Mars))
		{
			return true;
		}
		const astro::Vec3d FromEarth = astro::BodyStateRelativeTo(astro::BodyId::Mars, astro::BodyId::Earth, Ut).position;
		const double Error = FMath::RadiansToDegrees(astro::AngleBetween(Mars->Direction, FromEarth));
		AddInfo(FString::Printf(TEXT("Mars: magnitude %.2f, %.4f deg from its ephemeris direction, %.3f AU away"), Mars->Magnitude, Error,
			FromEarth.Length() / astro::kAU));
		TestTrue(TEXT("Mars is where the ephemeris puts it"), Error < 0.05);
		TestTrue(TEXT("Mars shines like a bright star"), Mars->Magnitude > -3.0 && Mars->Magnitude < 2.0);
		TestTrue(TEXT("Mars is a point of light"), Mars->bShown);
		const ASkyActor::FPlanetPoint* Venus = Sky->FindPlanet(astro::BodyId::Venus);
		const ASkyActor::FPlanetPoint* Jupiter = Sky->FindPlanet(astro::BodyId::Jupiter);
		TestTrue(TEXT("Venus is the brightest planet"), Venus && Venus->Magnitude < -3.5 && Venus->Magnitude > -4.9);
		TestTrue(TEXT("Jupiter is bright too"), Jupiter && Jupiter->Magnitude < -1.5 && Jupiter->Magnitude > -3.0);
		const ASkyActor::FPlanetPoint* Moon = Sky->FindPlanet(astro::BodyId::Moon);
		TestTrue(TEXT("the Moon is drawn in 3D, not as a point"), Moon && !Moon->bShown);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScaledSpaceTest, "PlanetSim.Planets.ScaledSpaceKeepsApparentSize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FScaledSpaceTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		// Pull the render distance in so the Moon (about 77,000 km away) is drawn in scaled space.
		Director.SetRenderDistance(2.0e7);
		const double Ut = Director.GetUniversalTime();
		const astro::ReferenceFrame& Frame = Director.GetFrame();
		const astro::Mat3d AxesT = Frame.Axes(Ut).Transposed();
		int32 Scaled = 0;
		for (const astro::BodyId Body : {astro::BodyId::Earth, astro::BodyId::Moon})
		{
			ACelestialBodyActor* Actor = Director.GetBodyActor(Body);
			if (!TestNotNull(TEXT("body actor"), Actor))
			{
				continue;
			}
			const astro::Vec3d Local = AxesT * (astro::BodyStateRelativeTo(Body, Frame.Body(), Ut).position - Frame.Origin(Ut).position);
			const double TrueDistance = Local.Length();
			const double Scale = Actor->GetActorScale3D().X;
			const double Drawn = Actor->GetActorLocation().Size() / PlanetSim::UnrealUnitsPerMeter;
			const double Radius = astro::GetBody(Body).meanRadius;
			AddInfo(FString::Printf(TEXT("%s: %.0f km away, drawn %.0f km away at scale %.4g"), *PlanetSim::BodyName(Body), TrueDistance / 1000.0,
				Drawn / 1000.0, Scale));
			TestTrue(TEXT("drawn inside the render distance"), Drawn <= Director.GetRenderDistance() * 1.0001);
			TestEqual(TEXT("same apparent size"), Scale * Radius / Drawn, Radius / TrueDistance, 1e-6 * Radius / TrueDistance);
			Scaled += Scale < 1.0 ? 1 : 0;
		}
		TestEqual(TEXT("the Moon is in scaled space, Earth is not"), Scaled, 1);
		// Its terrain still refines for a camera at the true distance: a few coarse chunks.
		ACelestialBodyActor* Moon = Director.GetBodyActor(astro::BodyId::Moon);
		Moon->FlushTerrain(Director.GetCameraLocation());
		TestTrue(TEXT("the scaled Moon is drawn coarse"), Moon->GetVisibleChunkCount() >= 6 && Moon->GetDeepestVisibleLevel() <= 3);
		Director.SetRenderDistance(1.0e9);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
