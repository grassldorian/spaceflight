#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"

#include "Astro/Vec3d.h"
#include "Terrain/Forest.h"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

#include "ForestComponent.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

namespace terrain { class TerrainModel; }

// The home planet's trees near the camera (TerrainCore's ScatterTrees): tiles about a kilometre
// across, each with its fixed set of trees, built on worker threads as the camera comes within
// reach and dropped again behind it. Each tile draws each kind of tree as one hierarchical
// instanced mesh placed at the tile's middle (so the instances stay precise far from the body's
// centre), with levels of detail down to a card; further off the ground's material draws the
// forest. How far and how many follow the Landscape quality option.
UCLASS()
class PLANETSIM_API UForestComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UForestComponent();

	void Setup(std::shared_ptr<const terrain::TerrainModel> InTerrain);

	// Body-fixed camera position, m.
	void UpdateForest(const astro::Vec3d& Camera);

	// Whether every tile the camera wants is built and shown.
	bool IsSettled() const { return Jobs.Num() == 0 && WantedMissing == 0; }

	// How far trees are drawn (m) at the current quality.
	static double DrawDistance();

	int32 GetTileCount() const { return static_cast<int32>(Tiles.size()); }
	int32 GetTreeCount() const { return TreeCount; }

	virtual void OnUnregister() override;

private:
	struct FJob
	{
		terrain::ForestTile Tile;
		std::atomic<bool> bDone{false};
	};

	struct FTile
	{
		TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Kinds;
		TArray<bool> Shade;  // whether each casts shadows when near
		astro::Vec3d Origin;
		int32 Trees = 0;
		bool bShadows = false;
		bool bFerns = false;  // a tile of the fern layer
		// Its square on the ground: half its sides (m) along two axes through Origin, and its up.
		astro::Vec3d AxisU, AxisV, Up;
		double HalfU = 0.0, HalfV = 0.0;
		double Ground = 0.0;  // the ground's mean height over Origin, along Up (m)
		// How far a body-fixed position is from the nearest part of it (m).
		double DistanceTo(const astro::Vec3d& Position) const;
	};

	void Upload(const terrain::ForestTile& Tile);
	void Drop(uint64 Key);
	UHierarchicalInstancedStaticMeshComponent* TakeComponent(int32 Model);

	std::shared_ptr<const terrain::TerrainModel> Terrain;
	terrain::ForestSettings Settings;      // the trees, in tiles about a kilometre across
	terrain::ForestSettings FernSettings;  // the ferns under them, in tiles a quarter of that, only near the camera
	int32 Level = -1;  // the Landscape option the tiles were made for

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Meshes;  // by kind and variant (kind * terrain::kTreeVariants + variant)

	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Components;  // all, used or not

	TArray<TArray<int32>> Free;  // unused components by model (indices into Components)
	std::unordered_map<uint64, FTile> Tiles;
	// The tiles the camera wants, worked out again when it has moved some way.
	std::vector<terrain::ChunkKey> WantedKeys;
	astro::Vec3d WantedFrom{1.0e30, 0.0, 0.0};
	TArray<TSharedPtr<FJob, ESPMode::ThreadSafe>> Jobs;
	TSet<uint64> Pending;
	int32 WantedMissing = 0;
	int32 TreeCount = 0;
};
