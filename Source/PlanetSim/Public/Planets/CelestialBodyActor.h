#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Terrain/Quadtree.h"

#include <atomic>
#include <memory>
#include <unordered_map>

#include "CelestialBodyActor.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;

// A planet or moon drawn as quadtree terrain (TerrainCore): each frame the chunks
// to draw are chosen for the camera, missing ones are built on worker threads,
// and until they arrive their nearest built ancestor stands in. Chunks are
// placed relative to the actor (the body's centre, rotated body-fixed axes) with
// positions relative to each chunk's centre, so they stay precise at 1:1 scale.
// AUniverseDirector moves, rotates and (for scaled space) scales the actor.
// Earth also gets a flat cloud shell, for when it is small in the sky.
UCLASS()
class PLANETSIM_API ACelestialBodyActor : public AActor
{
	GENERATED_BODY()

public:
	ACelestialBodyActor();

	// InTerrain may be null: a smooth sphere at the mean radius in FallbackColor.
	void Setup(astro::BodyId InBody, std::shared_ptr<const terrain::TerrainModel> InTerrain, const FLinearColor& FallbackColor);

	astro::BodyId GetBody() const { return Body; }
	const terrain::TerrainModel& GetTerrain() const { return *Terrain; }

	// Chooses, builds and shows chunks for a camera at a world location. Call after
	// the actor has been placed for this frame.
	void UpdateTerrain(const FVector& CameraWorld);

	// Builds everything the current camera needs before returning (tests, teleports).
	void FlushTerrain(const FVector& CameraWorld, double TimeoutSeconds = 20.0);

	// --- Read-outs for tests and the debug overlay
	int32 GetVisibleChunkCount() const { return VisibleCount; }
	int32 GetDeepestVisibleLevel() const { return DeepestVisible; }
	int32 GetBuiltChunkCount() const { return static_cast<int32>(Chunks.size()); }
	int32 GetPendingBuildCount() const { return Jobs.Num(); }
	int32 GetWantedMissingCount() const { return WantedMissing; }
	int32 GetMaxLevel() const { return Lod.maxLevel; }
	bool HasClouds() const { return Clouds != nullptr; }
	// The home planet's trees near the camera (none on other bodies).
	class UForestComponent* GetForest() const { return Forest; }
	// The weather map (WeatherCore map A) the far cloud shell draws.
	void SetWeatherMap(class UTexture2D* Map, class UTexture2D* WindMap);
	// Paints the launch site's roads and aprons on the ground (M_Terrain).
	void SetSite(const class ASiteActor& Site);
	float GetCloudFade() const { return CloudFade; }
	// The cloud shell's material (M_CloudLayer, or M_Clouds before that is made); null without clouds.
	UMaterialInstanceDynamic* GetCloudMaterial() const { return CloudMaterials.IsEmpty() ? nullptr : CloudMaterials[0].Get(); }
	// How much of Earth's clouds the far shell draws for a camera this high (0..1): the
	// volumetric clouds draw the rest.
	static double CloudShellShare(double AltitudeKm);
	// The red light in the Earth's shadow, on the same scale as ps.NightLight (moonlight and earthshine).
	static constexpr float EclipseEmber = 0.9f;

	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	struct FBuildJob
	{
		terrain::ChunkKey Key;
		terrain::ChunkMesh Mesh;
		std::atomic<bool> bDone{false};
	};

	struct FChunk
	{
		int32 Component = INDEX_NONE;  // index into ChunkComponents
		double MinHeight = 0.0;
		double MaxHeight = 0.0;
		uint64 LastUsed = 0;
		uint32 CoarserSides = 0;  // terrain::CoarserNeighbours, as the material has it
	};

	void BuildMaterials(const FLinearColor& FallbackColor);
	void BuildClouds();
	void BuildRings();
	void LaunchBuilds(const TArray<terrain::ChunkKey>& Missing, const astro::Vec3d& Camera);
	int32 CompleteBuilds(int32 MaxUploads);
	void UploadChunk(FBuildJob& Job);
	void EvictChunks(const TSet<uint64>& Keep);
	astro::Vec3d CameraBodyFixed(const FVector& CameraWorld) const;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> ChunkComponents;
	TArray<int32> FreeComponents;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FaceMaterials;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Clouds;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CloudMaterials;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Rings;

	// The home planet's trees near the camera.
	UPROPERTY()
	TObjectPtr<class UForestComponent> Forest;
	float ForestCanopyFrom = -1.0f;  // what the ground material was last told (ForestFrom, m)
	float GullyOctavesShown = -1.0f; // and how many octaves of gullies it may draw (GullyOctaves)
	float GullyDistanceShown = -1.0f; // and how far (GullyDistance, m)

	astro::BodyId Body = astro::BodyId::Earth;
	std::shared_ptr<const terrain::TerrainModel> Terrain;
	terrain::LodSettings Lod;

	std::unordered_map<uint64, FChunk> Chunks;  // built chunks by packed key
	TArray<TSharedPtr<FBuildJob, ESPMode::ThreadSafe>> Jobs;
	TSet<uint64> PendingKeys;
	TSet<uint64> Displayed;
	uint64 FrameCounter = 0;

	int32 VisibleCount = 0;
	int32 DeepestVisible = 0;
	int32 WantedMissing = 0;
	float CloudFade = -1.0f;
	int32 CloudQuality = -1;  // the preset the cloud layer's steps were set for
};
