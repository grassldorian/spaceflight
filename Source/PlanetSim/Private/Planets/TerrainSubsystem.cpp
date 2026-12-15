#include "Planets/TerrainSubsystem.h"

#include "Misc/Paths.h"

#include "Astro/ReferenceFrame.h"
#include "Astro/Constants.h"
#include "Flight/PlanetSimGameMode.h"
#include "Planets/Runway.h"
#include "PlanetSim.h"
#include "Terrain/CoastMap.h"
#include "Terrain/HeightMap.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"

namespace
{
	// Relief: how much of the measured heights is left.
	std::shared_ptr<terrain::HeightMap> LoadHeights(astro::BodyId Body, double Relief = 1.0)
	{
		const FString Dir = UTerrainSubsystem::TerrainDataDir(Body);
		const std::string InfoPath = TCHAR_TO_UTF8(*FPaths::Combine(Dir, TEXT("terrain.json")));
		const std::string HeightsPath = TCHAR_TO_UTF8(*FPaths::Combine(Dir, TEXT("heights.r16")));
		terrain::TerrainInfo Info;
		std::string Error;
		auto Map = std::make_shared<terrain::HeightMap>();
		const bool bKnown = terrain::ReadTerrainInfo(InfoPath, Info, &Error);
		Info.heightScale *= Relief;
		Info.heightOffset *= Relief;
		if (!bKnown || !Map->Load(HeightsPath, Info, &Error))
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("No terrain data for %s: %s"), *PlanetSim::BodyName(Body), UTF8_TO_TCHAR(Error.c_str()));
			return nullptr;
		}
		UE_LOG(LogPlanetSim, Log, TEXT("Loaded %s terrain: %d x %d per face, %.0f to %.0f m"), *PlanetSim::BodyName(Body), Info.resolution,
			Info.resolution, Map->MinHeight(), Map->MaxHeight());
		return Map;
	}
}

FString UTerrainSubsystem::TerrainDataDir(astro::BodyId Body)
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Terrain"), PlanetSim::BodyName(Body)));
}

void UTerrainSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// On globes a fifth as wide, twice as steep as they are: flat enough to land on, and not flat to look at.
	constexpr double Relief = 2.0 * astro::kUniverseScale;
	const double MoonRadius = astro::GetBody(astro::BodyId::Moon).meanRadius;
	Terrains[static_cast<int>(astro::BodyId::Moon)] =
		std::make_shared<terrain::TerrainModel>(terrain::MoonTerrainSettings(MoonRadius), LoadHeights(astro::BodyId::Moon, Relief));

	if (std::shared_ptr<terrain::HeightMap> MarsHeights = LoadHeights(astro::BodyId::Mars, Relief))
	{
		Terrains[static_cast<int>(astro::BodyId::Mars)] =
			std::make_shared<terrain::TerrainModel>(terrain::MarsTerrainSettings(astro::GetBody(astro::BodyId::Mars).meanRadius), MarsHeights);
	}
	// Bodies without data: Mercury cratered, the gas and ice giants and Venus's cloud tops smooth.
	for (const astro::BodyId Body : {astro::BodyId::Mercury, astro::BodyId::Venus, astro::BodyId::Jupiter, astro::BodyId::Saturn,
			 astro::BodyId::Uranus, astro::BodyId::Neptune})
	{
		Terrains[static_cast<int>(Body)] = std::make_shared<terrain::TerrainModel>(
			terrain::GenericTerrainSettings(astro::GetBody(Body).meanRadius, Body == astro::BodyId::Mercury), nullptr);
	}

	// Earth needs its data for the oceans; without it, it stays a smooth ocean sphere.
	if (std::shared_ptr<terrain::HeightMap> EarthHeights = LoadHeights(astro::BodyId::Earth))
	{
		terrain::TerrainSettings Settings = terrain::EarthTerrainSettings(astro::GetBody(astro::BodyId::Earth).meanRadius);
		// The launch pad stands on a flat disc at sea level, and so does the space center west of it.
		const double Latitude = FMath::DegreesToRadians(APlanetSimGameMode::LaunchLatitudeDeg);
		const double Longitude = FMath::DegreesToRadians(APlanetSimGameMode::LaunchLongitudeDeg);
		terrain::FlatSite Pad;
		Pad.direction = astro::LatLonAltToBodyFixed(Latitude, Longitude, 0.0, 1.0);
		Pad.height = 0.0;
		Pad.radius = 900.0;
		Pad.blendRadius = 2200.0;
		Settings.flatSites.push_back(Pad);
		terrain::FlatSite Center = Pad;
		Center.direction = (Pad.direction + astro::EastNorthUp(Latitude, Longitude) * astro::Vec3d(-1900.0, 400.0, 0.0) / Settings.radius).Normalized();
		Center.radius = 2300.0;
		Center.blendRadius = 4200.0;
		Settings.flatSites.push_back(Center);
		terrain::FlatSite Strip;
		Strip.direction = PlanetSim::Runway::Middle();
		Strip.along = PlanetSim::Runway::AlongIt();
		Strip.halfLength = 0.5 * PlanetSim::Runway::Length + PlanetSim::Runway::LevelBeyond;
		Strip.height = PlanetSim::Runway::Height;
		Strip.radius = PlanetSim::Runway::LevelAside;
		Strip.blendRadius = PlanetSim::Runway::BlendAside;
		Settings.flatSites.push_back(Strip);
		auto Coast = std::make_shared<terrain::CoastMap>();
		std::string Error;
		if (!Coast->Load(TCHAR_TO_UTF8(*FPaths::Combine(TerrainDataDir(astro::BodyId::Earth), TEXT("coast.bin"))), &Error))
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("Coastlines from the height data only: %s"), UTF8_TO_TCHAR(Error.c_str()));
		}
		auto Surfaces = std::make_shared<terrain::SurfaceMap>();
		if (!Surfaces->Load(TCHAR_TO_UTF8(*FPaths::Combine(TerrainDataDir(astro::BodyId::Earth), TEXT("surface.bin"))), &Error))
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("No forests or dune seas: %s"), UTF8_TO_TCHAR(Error.c_str()));
		}
		Terrains[static_cast<int>(astro::BodyId::Earth)] = std::make_shared<terrain::TerrainModel>(Settings, EarthHeights, Coast, Surfaces);
	}
}

std::shared_ptr<const terrain::TerrainModel> UTerrainSubsystem::GetTerrain(astro::BodyId Body) const
{
	const int32 Index = static_cast<int32>(Body);
	return Index >= 0 && Index < astro::kBodyCount ? Terrains[Index] : nullptr;
}
