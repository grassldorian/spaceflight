#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "Astro/SolarSystem.h"

#include <memory>

#include "TerrainSubsystem.generated.h"

namespace terrain
{
	class TerrainModel;
}

// Loads each body's terrain (Data/Terrain/<Body>: heights.r16 + terrain.json) once
// per game and hands out read-only surface models. They are immutable, so chunk
// builds on worker threads and contact queries on the game thread share them.
// Bodies without data get none and stay smooth spheres.
UCLASS()
class PLANETSIM_API UTerrainSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// The surface of a body, or null (a sphere at its mean radius).
	std::shared_ptr<const terrain::TerrainModel> GetTerrain(astro::BodyId Body) const;

	static FString TerrainDataDir(astro::BodyId Body);

private:
	std::shared_ptr<const terrain::TerrainModel> Terrains[astro::kBodyCount];
};
