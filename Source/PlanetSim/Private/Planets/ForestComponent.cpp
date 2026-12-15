#include "Planets/ForestComponent.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "Tasks/Task.h"

#include "Flight/QualitySettings.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"

#include <algorithm>
#include <cmath>

namespace ForestPrivate
{
	TAutoConsoleVariable<int32> CVarForest(TEXT("ps.Forest"), 1, TEXT("Draw the home planet's trees (0: none, to measure what they cost)."), ECVF_Default);
	TAutoConsoleVariable<float> CVarForestShadows(TEXT("ps.ForestShadows"), -1.0f,
		TEXT("Trees cast shadows within this many metres (below 0: the quality preset's)."), ECVF_Default);
	constexpr int32 MaxJobs = 4;
	constexpr int32 MaxUploadsPerFrame = 2;
	// By the Landscape option (Low, Medium, High, Epic).
	constexpr double DrawReach[] = {700.0, 1500.0, 3000.0, 5000.0};  // trees drawn to, m
	constexpr double Shadows[] = {0.0, 300.0, 1500.0, 3000.0};     // trees cast shadows within, m
	constexpr double Density[] = {0.35, 0.55, 1.0, 1.0};             // share of the trees
	constexpr float LodScale[] = {0.6f, 0.7f, 1.6f, 2.4f};           // how much further each finer level is kept
	// Small kinds are gone sooner (share of the distance); ferns are seen only close by.
	double KindReach(terrain::TreeKind Kind)
	{
		return terrain::IsUndergrowth(Kind) ? 0.1 : Kind == terrain::TreeKind::Bush ? 0.35
			: Kind == terrain::TreeKind::Acacia || Kind == terrain::TreeKind::Palm ? 0.8 : 1.0;
	}
	// Meshes are by kind and model: kind * kTreeVariants + variant.
	terrain::TreeKind KindOf(int32 Model)
	{
		return static_cast<terrain::TreeKind>(Model / terrain::kTreeVariants);
	}
}

UForestComponent::UForestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetMobility(EComponentMobility::Movable);
}

double UForestComponent::DrawDistance()
{
	return ForestPrivate::DrawReach[PlanetSimQuality::GetLevel(EQualityOption::Landscape)];
}

void UForestComponent::Setup(std::shared_ptr<const terrain::TerrainModel> InTerrain)
{
	Terrain = MoveTemp(InTerrain);
	Settings.undergrowth = false;
	FernSettings = Settings;
	FernSettings.trees = false;
	FernSettings.undergrowth = true;
	FernSettings.tileLevel = Settings.tileLevel + 2;
	FernSettings.cellsPerTile = Settings.cellsPerTile / 4;
	const int32 Models = static_cast<int32>(terrain::TreeKind::Count) * terrain::kTreeVariants;
	Meshes.SetNum(Models);
	Free.SetNum(Models);
	for (int32 Model = 0; Model < Models; ++Model)
	{
		// SM_Tree_Oak, SM_Tree_Oak_B, ...; a missing model stands in for by the first.
		const int32 Variant = Model % terrain::kTreeVariants;
		const FString Name = FString(UTF8_TO_TCHAR(terrain::TreeKindName(ForestPrivate::KindOf(Model)))) +
			(Variant == 0 ? FString() : FString::Printf(TEXT("_%c"), TCHAR('A' + Variant)));
		const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Trees/SM_Tree_%s.SM_Tree_%s"), *Name, *Name);
		Meshes[Model] = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Meshes[Model] && Variant > 0)
		{
			Meshes[Model] = Meshes[Model - Variant];
		}
	}
}

double UForestComponent::FTile::DistanceTo(const astro::Vec3d& Position) const
{
	const astro::Vec3d D = Position - Origin;
	const double U = FMath::Max(0.0, std::fabs(astro::Dot(D, AxisU)) - HalfU);
	const double V = FMath::Max(0.0, std::fabs(astro::Dot(D, AxisV)) - HalfV);
	const double H = astro::Dot(D, Up) - Ground;
	return std::sqrt(U * U + V * V + H * H);
}

UHierarchicalInstancedStaticMeshComponent* UForestComponent::TakeComponent(int32 K)
{
	if (Free[K].Num() > 0)
	{
		UHierarchicalInstancedStaticMeshComponent* Component = Components[Free[K].Pop(EAllowShrinking::No)];
		Component->AttachToComponent(this, FAttachmentTransformRules::KeepRelativeTransform);
		return Component;
	}
	UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(GetOwner());
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->SetStaticMesh(Meshes[K]);
	Component->SetupAttachment(this);
	Component->RegisterComponent();
	Component->ComponentTags.Add(FName(*FString::FromInt(K)));
	Components.Add(Component);
	return Component;
}

void UForestComponent::Upload(const terrain::ForestTile& Tile)
{
	using namespace ForestPrivate;
	const int32 Kinds = Meshes.Num();  // models, by kind and variant
	TArray<TArray<FTransform>> ByKind;
	ByKind.SetNum(Kinds);
	const FVector Up = PlanetSim::DirectionToUnreal(Tile.up);
	const FQuat Stand = FQuat::FindBetweenNormals(FVector::UpVector, Up);
	for (const terrain::TreeInstance& Tree : Tile.trees)
	{
		const int32 K = static_cast<int32>(Tree.kind) * terrain::kTreeVariants + FMath::Min<int32>(Tree.variant, terrain::kTreeVariants - 1);
		if (!Meshes.IsValidIndex(K) || !Meshes[K])
		{
			continue;
		}
		const FQuat Rotation = Stand * FQuat(FVector::UpVector, Tree.yaw);
		ByKind[K].Add(FTransform(Rotation, PlanetSim::ToUnreal(astro::Vec3d(Tree.x, Tree.y, Tree.z)), FVector(Tree.scale, Tree.scale, Tree.scale * Tree.stretch)));
	}
	FTile Entry;
	Entry.Origin = Tile.origin;
	Entry.bFerns = Tile.key.level == FernSettings.tileLevel;
	{
		// Its corners, from the face rectangle.
		const terrain::ChunkBounds Square = terrain::ComputeChunkBounds(Tile.key, Terrain->Radius(), 0.0, 0.0);
		auto Corner = [&](double A, double B) {
			return terrain::FaceToDirection(Tile.key.face, Square.u0 + A * Square.size, Square.v0 + B * Square.size) * Terrain->Radius();
		};
		const astro::Vec3d C00 = Corner(0, 0), C10 = Corner(1, 0), C01 = Corner(0, 1), C11 = Corner(1, 1);
		const astro::Vec3d SideU = (C10 - C00 + C11 - C01) * 0.5, SideV = (C01 - C00 + C11 - C10) * 0.5;
		Entry.Up = Tile.up;
		Entry.AxisU = SideU.Normalized();
		Entry.AxisV = (SideV - Entry.AxisU * astro::Dot(SideV, Entry.AxisU)).Normalized();
		Entry.HalfU = 0.5 * SideU.Length();
		Entry.HalfV = 0.5 * std::fabs(astro::Dot(SideV, Entry.AxisV));
		double Sum = 0.0;
		for (const terrain::TreeInstance& Tree : Tile.trees)
		{
			Sum += astro::Dot(astro::Vec3d(Tree.x, Tree.y, Tree.z), Tile.up);
		}
		Entry.Ground = Tile.trees.empty() ? 0.0 : Sum / static_cast<double>(Tile.trees.size());
	}
	const double Reach = DrawDistance() * PlanetSim::UnrealUnitsPerMeter;
	for (int32 K = 0; K < Kinds; ++K)
	{
		if (ByKind[K].Num() == 0)
		{
			continue;
		}
		UHierarchicalInstancedStaticMeshComponent* Component = TakeComponent(K);
		Component->SetRelativeLocation(PlanetSim::ToUnreal(Tile.origin));
		Component->SetRelativeRotation(FQuat::Identity);
		const double End = Reach * KindReach(KindOf(K));
		Component->SetCullDistances(static_cast<int32>(0.85 * End), static_cast<int32>(End));
		Component->InstanceLODDistanceScale = LodScale[FMath::Clamp(Level, 0, 3)];
		Component->SetCastShadow(false);
		Component->AddInstances(ByKind[K], false);
		Component->SetVisibility(true);
		Entry.Kinds.Add(Component);
		Entry.Shade.Add(!terrain::IsUndergrowth(KindOf(K)));
		Entry.Trees += ByKind[K].Num();
	}
	TreeCount += Entry.Trees;
	Tiles[Tile.key.Packed()] = MoveTemp(Entry);
}

void UForestComponent::Drop(uint64 Key)
{
	const auto Found = Tiles.find(Key);
	if (Found == Tiles.end())
	{
		return;
	}
	for (UHierarchicalInstancedStaticMeshComponent* Component : Found->second.Kinds)
	{
		Component->ClearInstances();
		Component->SetVisibility(false);
		Component->SetCastShadow(false);
		// Off the planet while unused: what hangs on it moves with it whenever the world moves.
		Component->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		const int32 Index = Components.Find(Component);
		if (Index != INDEX_NONE && Component->ComponentTags.Num() > 0)
		{
			Free[FCString::Atoi(*Component->ComponentTags[0].ToString())].Add(Index);
		}
	}
	TreeCount -= Found->second.Trees;
	Tiles.erase(Found);
}

void UForestComponent::UpdateForest(const astro::Vec3d& Camera)
{
	using namespace ForestPrivate;
	if (!Terrain || !Terrain->Surfaces())
	{
		return;
	}
	const int32 Quality = CVarForest.GetValueOnGameThread() > 0 ? PlanetSimQuality::GetLevel(EQualityOption::Landscape) : -1;
	if (Quality < 0)
	{
		// Switched off: no tiles, and what is being made is thrown away when done.
		for (int32 Index = Jobs.Num() - 1; Index >= 0; --Index)
		{
			if (Jobs[Index]->bDone.load(std::memory_order_acquire))
			{
				Pending.Remove(Jobs[Index]->Tile.key.Packed());
				Jobs.RemoveAtSwap(Index);
			}
		}
	}
	if (Quality != Level)
	{
		// Another preset: other distances and another share of the trees.
		TArray<uint64> All;
		for (const auto& Entry : Tiles)
		{
			All.Add(Entry.first);
		}
		for (const uint64 Key : All)
		{
			Drop(Key);
		}
		Level = Quality;
		Settings.density = Density[FMath::Max(Quality, 0)];
		FernSettings.density = Settings.density;
		WantedFrom = astro::Vec3d(1.0e30, 0.0, 0.0);
	}
	if (Quality < 0)
	{
		WantedMissing = 0;
		return;
	}

	// Finished tiles.
	int32 Uploads = 0;
	for (int32 Index = 0; Index < Jobs.Num() && Uploads < MaxUploadsPerFrame;)
	{
		if (!Jobs[Index]->bDone.load(std::memory_order_acquire))
		{
			++Index;
			continue;
		}
		const terrain::ForestTile& Tile = Jobs[Index]->Tile;
		Pending.Remove(Tile.key.Packed());
		if (Tiles.find(Tile.key.Packed()) == Tiles.end())
		{
			Upload(Tile);
		}
		Jobs.RemoveAtSwap(Index);
		++Uploads;
	}

	// What the camera wants: tiles within the drawing distance of it (none from high up), nearest first.
	const double Radius = Terrain->Radius();
	const double Distance = DrawDistance();
	const double FernDistance = Distance * KindReach(terrain::TreeKind::Fern);
	if (astro::Distance(Camera, WantedFrom) > 40.0)
	{
		WantedFrom = Camera;
		const double Ground = Radius + Terrain->SurfaceHeight(Camera.Normalized(), 50.0);
		const double Above = FMath::Max(0.0, Camera.Length() - Ground);
		const double Reach = Above < Distance ? std::sqrt(Distance * Distance - Above * Above) : -1.0;
		WantedKeys.clear();
		if (Reach > 0.0)
		{
			WantedKeys = terrain::TilesNear(Camera.Normalized() * Ground, Radius, Reach, Settings);
		}
		if (Above < FernDistance)
		{
			const std::vector<terrain::ChunkKey> Ferns =
				terrain::TilesNear(Camera.Normalized() * Ground, Radius, std::sqrt(FernDistance * FernDistance - Above * Above), FernSettings);
			WantedKeys.insert(WantedKeys.end(), Ferns.begin(), Ferns.end());
		}
		std::vector<std::pair<double, terrain::ChunkKey>> Near;
		for (const terrain::ChunkKey& Key : WantedKeys)
		{
			Near.emplace_back(astro::Distance(terrain::ComputeChunkBounds(Key, Radius, 0.0, 0.0).centre, Camera), Key);
		}
		std::sort(Near.begin(), Near.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
		for (size_t Index = 0; Index < Near.size(); ++Index)
		{
			WantedKeys[Index] = Near[Index].second;
		}
	}
	TSet<uint64> Wanted;
	WantedMissing = 0;
	for (const terrain::ChunkKey& Key : WantedKeys)
	{
		const uint64 Packed = Key.Packed();
		Wanted.Add(Packed);
		if (Tiles.find(Packed) != Tiles.end())
		{
			continue;
		}
		++WantedMissing;
		if (Pending.Contains(Packed) || Jobs.Num() >= MaxJobs)
		{
			continue;
		}
		TSharedPtr<FJob, ESPMode::ThreadSafe> Job = MakeShared<FJob, ESPMode::ThreadSafe>();
		Pending.Add(Packed);
		Jobs.Add(Job);
		std::shared_ptr<const terrain::TerrainModel> Model = Terrain;
		const terrain::ForestSettings Copy = Key.level == FernSettings.tileLevel ? FernSettings : Settings;
		UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job, Model, Key, Copy]() {
			terrain::ScatterTrees(*Model, Key, Copy, Job->Tile);
			Job->bDone.store(true, std::memory_order_release);
		});
	}

	// Gone behind: tiles well out of reach. Those with a part within the shadow reach cast shadows
	// (the reach is to the tile's nearest part: from its middle, shadows came from a kilometre away).
	const double ShadowReach = CVarForestShadows.GetValueOnGameThread() >= 0.0f ? CVarForestShadows.GetValueOnGameThread() : Shadows[Quality];
	TArray<uint64> Leaving;
	for (auto& Entry : Tiles)
	{
		if (!Wanted.Contains(Entry.first))
		{
			const double Away = astro::Distance(Entry.second.Origin, Camera);
			// (From its middle: a tile reaches about 700 m from it.)
			if (Entry.second.bFerns ? Away > 1.3 * FernDistance + 300.0 : Away > Distance + 1000.0)
			{
				Leaving.Add(Entry.first);
			}
			continue;
		}
		const bool bShadows = !Entry.second.bFerns && Entry.second.DistanceTo(Camera) < ShadowReach;
		if (bShadows != Entry.second.bShadows)
		{
			Entry.second.bShadows = bShadows;
			for (int32 Index = 0; Index < Entry.second.Kinds.Num(); ++Index)
			{
				Entry.second.Kinds[Index]->SetCastShadow(bShadows && Entry.second.Shade[Index]);  // ferns never: too small to see it
			}
		}
	}
	for (const uint64 Key : Leaving)
	{
		Drop(Key);
	}
}

void UForestComponent::OnUnregister()
{
	// Running jobs only touch their own job and the shared terrain model.
	Jobs.Reset();
	Pending.Reset();
	Super::OnUnregister();
}
