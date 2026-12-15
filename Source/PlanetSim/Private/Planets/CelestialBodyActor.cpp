#include "Planets/CelestialBodyActor.h"

#include "Engine/Texture.h"
#include "HAL/PlatformProcess.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Tasks/Task.h"

#include "Flight/QualitySettings.h"
#include "Planets/ForestComponent.h"
#include "Planets/SiteActor.h"
#include "Terrain/Terrain.h"
#include "Astro/Constants.h"
#include "Universe/AstroConversions.h"

#include <algorithm>

namespace CelestialBodyPrivate
{
	TAutoConsoleVariable<float> CVarCloudShell(TEXT("ps.CloudShellKm"), 1500.0f,
		TEXT("Camera altitude (km) from which the far cloud layer (M_CloudLayer) takes over from Earth's own clouds (PlanetClouds), fully at twice that."), ECVF_Default);

	constexpr int32 MaxJobs = 16;
	constexpr int32 MaxUploadsPerFrame = 16;
	constexpr int32 ChunkBudget = 2500;   // built chunks kept for reuse
	constexpr int32 KeepLevels = 4;       // levels this coarse are never evicted (fallbacks)
	constexpr int32 ShadowLevels = 6;     // the deepest levels cast shadows
	constexpr int32 CloudQuads = 96;
	constexpr double CloudAltitude = 6000.0;      // m, the old flat shell (M_Clouds)
	constexpr double CloudLayerTop = 16000.0;     // m, above the highest cloud tops (CloudLayer.ush)

	// The cloud layer's relief and shadow steps by the Clouds option (Low to Epic).
	constexpr float CloudLayerSteps[4] = {4.0f, 6.0f, 12.0f, 24.0f};
	constexpr float CloudLayerShadowSteps[4] = {1.0f, 2.0f, 3.0f, 6.0f};

	terrain::ChunkKey Unpack(uint64 Packed)
	{
		return {static_cast<int>(Packed >> 61), static_cast<int>((Packed >> 52) & 0x1FF), static_cast<int>((Packed >> 26) & 0x3FFFFFF),
			static_cast<int>(Packed & 0x3FFFFFF)};
	}

	// Indices in the engine's winding: front faces have (P1 - P2) x (P0 - P2) towards the viewer.
	void AppendTriangles(const TArray<FVector>& Vertices, const std::vector<uint32_t>& Indices, const FVector& Outward, TArray<int32>& Out)
	{
		Out.Reset(static_cast<int32>(Indices.size()));
		bool bFlip = false;
		if (Indices.size() >= 3)
		{
			const FVector& P0 = Vertices[Indices[0]];
			const FVector& P1 = Vertices[Indices[1]];
			const FVector& P2 = Vertices[Indices[2]];
			bFlip = FVector::DotProduct((P1 - P2) ^ (P0 - P2), Outward) < 0.0;
		}
		for (size_t Index = 0; Index + 2 < Indices.size(); Index += 3)
		{
			Out.Add(static_cast<int32>(Indices[Index]));
			Out.Add(static_cast<int32>(Indices[Index + (bFlip ? 2 : 1)]));
			Out.Add(static_cast<int32>(Indices[Index + (bFlip ? 1 : 2)]));
		}
	}

	UTexture* LoadBodyTexture(astro::BodyId Body, const TCHAR* Kind, int32 Face)
	{
		const FString Name = FString::Printf(TEXT("T_%s_%s_F%d"), *PlanetSim::BodyName(Body), Kind, Face);
		const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Bodies/%s/%s.%s"), *PlanetSim::BodyName(Body), *Name, *Name);
		UTexture* Texture = LoadObject<UTexture>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		// Full detail always: left to texture streaming, these maps stayed at low mips on the
		// terrain (city lights from orbit were a blur in some runs and sharp in others).
		if (Texture)
		{
			Texture->SetForceMipLevelsToBeResident(1.0e9f);
		}
		return Texture;
	}
}

double ACelestialBodyActor::CloudShellShare(double AltitudeKm)
{
	const double From = FMath::Max(CelestialBodyPrivate::CVarCloudShell.GetValueOnGameThread(), 5.0f);
	return FMath::SmoothStep(From, 2.0 * From, AltitudeKm);
}

ACelestialBodyActor::ACelestialBodyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
}

void ACelestialBodyActor::Setup(astro::BodyId InBody, std::shared_ptr<const terrain::TerrainModel> InTerrain, const FLinearColor& FallbackColor)
{
	Body = InBody;
	Terrain = InTerrain;
	if (!Terrain)
	{
		terrain::TerrainSettings Smooth;
		Smooth.radius = astro::GetBody(Body).meanRadius;
		Smooth.finestFeature = 50.0;
		Terrain = std::make_shared<terrain::TerrainModel>(Smooth, nullptr);
	}
	Lod.maxLevel = terrain::MaxUsefulLevel(Terrain->Radius(), Terrain->Settings().finestFeature);
	Lod.splitFactor = 1.6;
	if (astro::GetBody(Body).atmosphereHeight > 0.0)
	{
		// Sunk below the sky's sphere, the middles of coarse quads lay in its shadow: dots all over the sea.
		Lod.minLevel = 2;
		Lod.minLevelReach = 100.0 * Terrain->Radius();
	}
	BuildMaterials(FallbackColor);
	if (Body == astro::BodyId::Earth)
	{
		BuildClouds();
	}
	if (Body == astro::BodyId::Earth && Terrain->Surfaces() && !Forest)
	{
		Forest = NewObject<UForestComponent>(this);
		Forest->SetupAttachment(Root);
		Forest->RegisterComponent();
		Forest->Setup(Terrain);
	}
	if (Body == astro::BodyId::Saturn)
	{
		BuildRings();
	}
}

void ACelestialBodyActor::BuildRings()
{
	// Saturn's main rings in its equatorial plane (body-fixed xy), with the real
	// structure: faint C ring, dense B ring, the Cassini division, the A ring.
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Rings.M_Rings"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Base)
	{
		return;
	}
	struct FBand
	{
		double Inner, Outer;  // km at the real planet
		float Opacity;
		FLinearColor Color;
	};
	const FBand Bands[] = {{74500.0, 92000.0, 0.12f, FLinearColor(0.55f, 0.52f, 0.48f)}, {92000.0, 117580.0, 0.85f, FLinearColor(0.86f, 0.79f, 0.66f)},
		{117580.0, 122170.0, 0.06f, FLinearColor(0.5f, 0.48f, 0.45f)}, {122170.0, 136780.0, 0.55f, FLinearColor(0.8f, 0.75f, 0.66f)}};
	constexpr int32 Radial = 200;
	constexpr int32 Around = 256;
	constexpr double Km = 1000.0 * astro::kUniverseScale;
	const double Inner = Bands[0].Inner * Km;
	const double Outer = Bands[3].Outer * Km;
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FLinearColor> Colors;
	TArray<FVector2D> Uvs;
	std::vector<uint32_t> Indices;
	for (int32 I = 0; I <= Radial; ++I)
	{
		const double R = Inner + (Outer - Inner) * I / Radial;
		FLinearColor Color(0.0f, 0.0f, 0.0f, 0.0f);
		for (const FBand& Band : Bands)
		{
			if (R >= Band.Inner * Km && R <= Band.Outer * Km)
			{
				// Fine ringlets within each band.
				const float Ringlets = 0.8f + 0.2f * static_cast<float>(FMath::Sin(R / (1300.0 * Km)) * FMath::Sin(R / (370.0 * Km)));
				Color = Band.Color;
				Color.A = Band.Opacity * Ringlets;
			}
		}
		for (int32 J = 0; J <= Around; ++J)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * J / Around;
			Vertices.Add(PlanetSim::ToUnreal(astro::Vec3d(R * FMath::Cos(Angle), R * FMath::Sin(Angle), 0.0)));
			Normals.Add(FVector::UpVector);
			Colors.Add(Color);
			Uvs.Add(FVector2D(static_cast<double>(I) / Radial, static_cast<double>(J) / Around));
		}
	}
	for (int32 I = 0; I < Radial; ++I)
	{
		for (int32 J = 0; J < Around; ++J)
		{
			const uint32_t A = static_cast<uint32_t>(I * (Around + 1) + J);
			const uint32_t B = A + static_cast<uint32_t>(Around + 1);
			Indices.insert(Indices.end(), {A, B, A + 1, A + 1, B, B + 1});
		}
	}
	TArray<int32> Triangles;
	for (const uint32_t Index : Indices)
	{
		Triangles.Add(static_cast<int32>(Index));
	}
	Rings = NewObject<UProceduralMeshComponent>(this, TEXT("Rings"));
	Rings->SetupAttachment(Root);
	Rings->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rings->SetCastShadow(false);
	Rings->RegisterComponent();
	Rings->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, Uvs, Colors, TArray<FProcMeshTangent>(), false);
	Rings->SetMaterial(0, UMaterialInstanceDynamic::Create(Base, this));
}

void ACelestialBodyActor::BuildMaterials(const FLinearColor& FallbackColor)
{
	using namespace CelestialBodyPrivate;
	// The body's own look (ground and rock textures, snow, waves), else a generic rocky one.
	const FString BodyName = PlanetSim::BodyName(Body);
	UMaterialInterface* Base = nullptr;
	for (const FString& Look : {BodyName, FString(TEXT("Rocky"))})
	{
		const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Materials/Terrain/MI_Terrain_%s.MI_Terrain_%s"), *Look, *Look);
		if ((Base = LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet)) != nullptr)
		{
			break;
		}
	}
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	const bool bTerrainMaterial = Base != nullptr;
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	FaceMaterials.Reset();
	for (int32 Face = 0; Face < terrain::kFaceCount; ++Face)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
		UTexture* Color = bTerrainMaterial ? LoadBodyTexture(Body, TEXT("Color"), Face) : nullptr;
		if (bTerrainMaterial)
		{
			Material->SetScalarParameterValue(TEXT("Face"), static_cast<float>(Face));
			Material->SetTextureParameterValue(TEXT("ColorMap"), Color ? Color : White);
			Material->SetVectorParameterValue(TEXT("Tint"), Color ? FLinearColor::White : FallbackColor);
			Material->SetScalarParameterValue(TEXT("WaterAmount"), Terrain->HasOcean() && Color ? 1.0f : 0.0f);
			// The LROC colour map is warmer than the Moon looks to the eye.
			Material->SetScalarParameterValue(TEXT("Saturation"), Body == astro::BodyId::Moon ? 0.35f : 1.0f);
			Material->SetScalarParameterValue(TEXT("ShadeAmount"), Body == astro::BodyId::Moon ? 0.2f : 0.35f);
			Material->SetScalarParameterValue(TEXT("BodyRadius"), static_cast<float>(Terrain->Radius()));
			// Relief from the full height data, for terrain seen from far away.
			if (UTexture* Relief = LoadBodyTexture(Body, TEXT("Relief"), Face))
			{
				Material->SetTextureParameterValue(TEXT("ReliefMap"), Relief);
				Material->SetScalarParameterValue(TEXT("ReliefStrength"), 1.0f);
			}
			// Gullies (terrain::ErosionNoise, gridded): the shader draws the octaves too fine for a chunk.
			const terrain::ErosionSettings& Gullies = Terrain->Settings().erosion;
			Material->SetScalarParameterValue(TEXT("GullyOctaves"), 0.0f);  // UpdateTerrain, by the preset
			Material->SetScalarParameterValue(TEXT("GullyWavelength"), static_cast<float>(Gullies.wavelength));
			Material->SetScalarParameterValue(TEXT("GullyAmplitude"), static_cast<float>(Gullies.amplitude));
			Material->SetScalarParameterValue(TEXT("GullyPersistence"), static_cast<float>(Gullies.persistence));
			Material->SetScalarParameterValue(TEXT("GullySharpness"), static_cast<float>(Gullies.sharpness));
			Material->SetScalarParameterValue(TEXT("GullySteer"), static_cast<float>(Gullies.steer));
			Material->SetScalarParameterValue(TEXT("GullySalt"), static_cast<float>(Gullies.seed * 977u));
			// Where the home planet's forests, dry steppe and dune seas are, for its ground textures.
			if (UTexture* Surface = Body == astro::BodyId::Earth ? LoadBodyTexture(Body, TEXT("Surface"), Face) : nullptr)
			{
				Material->SetTextureParameterValue(TEXT("SurfaceMap"), Surface);
			}
			Material->SetScalarParameterValue(TEXT("Ember"), EclipseEmber);
			Material->SetScalarParameterValue(TEXT("NightLight"), Body == astro::BodyId::Earth ? 1.0f : Body == astro::BodyId::Moon ? 2.0f : 0.0f);
			// City lights on the night side.
			if (UTexture* Lights = Body == astro::BodyId::Earth ? LoadBodyTexture(Body, TEXT("Lights"), Face) : nullptr)
			{
				Material->SetTextureParameterValue(TEXT("LightsMap"), Lights);
				Material->SetScalarParameterValue(TEXT("LightsAmount"), 1.0f);
			}
		}
		else
		{
			Material->SetVectorParameterValue(TEXT("Color"), FallbackColor);
		}
		FaceMaterials.Add(Material);
	}
}

void ACelestialBodyActor::BuildClouds()
{
	using namespace CelestialBodyPrivate;
	// The cloud layer: drawn per pixel from the weather maps (M_CloudLayer, CloudLayer.ush); the mesh,
	// outside the highest cloud tops, only says which pixels to shade. The old flat shell until it is made.
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_CloudLayer.M_CloudLayer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const bool bLayer = Base != nullptr;
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Clouds.M_Clouds"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (!Base || Body != astro::BodyId::Earth)
	{
		return;
	}
	Clouds = NewObject<UProceduralMeshComponent>(this, TEXT("Clouds"));
	Clouds->SetupAttachment(Root);
	Clouds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Clouds->SetCastShadow(false);
	Clouds->SetTranslucentSortPriority(-10);  // behind the plumes and the rest
	Clouds->RegisterComponent();
	const double Radius = Terrain->Radius() + (bLayer ? CloudLayerTop : CloudAltitude);
	constexpr int32 N = CloudQuads;
	for (int32 Face = 0; Face < terrain::kFaceCount; ++Face)
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> Uvs;
		std::vector<uint32_t> Indices;
		for (int32 J = 0; J <= N; ++J)
		{
			for (int32 I = 0; I <= N; ++I)
			{
				const double U = -1.0 + 2.0 * I / N;
				const double V = -1.0 + 2.0 * J / N;
				const astro::Vec3d Direction = terrain::FaceToDirection(Face, U, V);
				Vertices.Add(PlanetSim::ToUnreal(Direction * Radius));
				Normals.Add(PlanetSim::DirectionToUnreal(Direction));
				Uvs.Add(FVector2D(terrain::FaceTextureU(U), terrain::FaceTextureV(V)));
			}
		}
		for (int32 J = 0; J < N; ++J)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const uint32_t P00 = static_cast<uint32_t>(J * (N + 1) + I);
				const uint32_t P01 = P00 + static_cast<uint32_t>(N + 1);
				Indices.insert(Indices.end(), {P00, P00 + 1, P01 + 1, P00, P01 + 1, P01});
			}
		}
		TArray<int32> Triangles;
		AppendTriangles(Vertices, Indices, Vertices[0], Triangles);
		Clouds->CreateMeshSection(Face, Vertices, Triangles, Normals, Uvs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
		Clouds->SetMaterial(Face, Material);
		CloudMaterials.Add(Material);
	}
}

void ACelestialBodyActor::SetSite(const ASiteActor& Site)
{
	UTexture* Ground = LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Site/T_SiteGround.T_SiteGround"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const FSiteLayout& Layout = Site.GetLayout();
	if (!Ground || Layout.GroundSize <= 0.0)
	{
		return;
	}
	Ground->SetForceMipLevelsToBeResident(1.0e9f);  // (as in LoadBodyTexture)
	// The shader's detail position repeats every 4096 m (see terrain::DetailOrigin); so does this.
	const astro::Vec3d Place = Site.GetBodyFixedPosition();
	const astro::Vec3d Origin = Place - terrain::DetailOrigin(Place);
	const astro::Mat3d Axes = Site.GetBodyFixedAxes();
	for (UMaterialInstanceDynamic* Material : FaceMaterials)
	{
		Material->SetTextureParameterValue(TEXT("SiteGround"), Ground);
		Material->SetVectorParameterValue(TEXT("SitePlace"), FLinearColor(PlanetSim::DirectionToUnreal(Place)));
		Material->SetVectorParameterValue(TEXT("SiteOrigin"), FLinearColor(PlanetSim::DirectionToUnreal(Origin)));
		Material->SetVectorParameterValue(TEXT("SiteEast"), FLinearColor(PlanetSim::DirectionToUnreal(Axes * astro::Vec3d(1.0, 0.0, 0.0))));
		Material->SetVectorParameterValue(TEXT("SiteNorth"), FLinearColor(PlanetSim::DirectionToUnreal(Axes * astro::Vec3d(0.0, 1.0, 0.0))));
		Material->SetVectorParameterValue(TEXT("SiteCentre"), FLinearColor(Layout.GroundCentre.X, Layout.GroundCentre.Y, 0.0f));
		Material->SetScalarParameterValue(TEXT("SiteSize"), static_cast<float>(Layout.GroundSize));
	}
}

void ACelestialBodyActor::SetWeatherMap(UTexture2D* Map, UTexture2D* WindMap)
{
	// The sea's waves follow the wind.
	for (UMaterialInterface* Face : FaceMaterials)
	{
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Face))
		{
			Material->SetTextureParameterValue(TEXT("SeaWind"), WindMap);
		}
	}
	for (UMaterialInstanceDynamic* Material : CloudMaterials)
	{
		Material->SetTextureParameterValue(TEXT("WeatherMap"), Map);
		Material->SetTextureParameterValue(TEXT("WeatherWind"), WindMap);
	}
}

astro::Vec3d ACelestialBodyActor::CameraBodyFixed(const FVector& CameraWorld) const
{
	return PlanetSim::ToAstro(GetActorTransform().InverseTransformPosition(CameraWorld));
}

void ACelestialBodyActor::UpdateTerrain(const FVector& CameraWorld)
{
	using namespace CelestialBodyPrivate;
	++FrameCounter;
	CompleteBuilds(MaxUploadsPerFrame);
	const astro::Vec3d Camera = CameraBodyFixed(CameraWorld);
	if (Forest)
	{
		Forest->UpdateForest(Camera);
		// The ground takes on the look of the canopy where the trees fade out.
		const float CanopyFrom = static_cast<float>(0.8 * UForestComponent::DrawDistance());
		if (CanopyFrom != ForestCanopyFrom)
		{
			ForestCanopyFrom = CanopyFrom;
			for (UMaterialInstanceDynamic* Material : FaceMaterials)
			{
				Material->SetScalarParameterValue(TEXT("ForestFrom"), CanopyFrom);
			}
		}
	}

	// Gullies finer than the vertices, as many octaves as the preset allows.
	const terrain::ErosionSettings& Gullies = Terrain->Settings().erosion;
	const float GullyOctaves = Gullies.gridded && Gullies.amplitude > 0.0
		? static_cast<float>(std::min(Gullies.octaves, PlanetSimQuality::GullyOctaves())) : 0.0f;
	const float GullyDistance = PlanetSimQuality::GullyDistance();
	if (GullyOctaves != GullyOctavesShown || GullyDistance != GullyDistanceShown)
	{
		GullyOctavesShown = GullyOctaves;
		GullyDistanceShown = GullyDistance;
		for (UMaterialInstanceDynamic* Material : FaceMaterials)
		{
			Material->SetScalarParameterValue(TEXT("GullyOctaves"), GullyOctaves);
			Material->SetScalarParameterValue(TEXT("GullyDistance"), GullyDistance);
		}
	}

	std::vector<terrain::ChunkKey> Wanted;
	terrain::SelectChunks(*Terrain, Camera, Lod, Wanted, [this](const terrain::ChunkKey& Key, double& Lo, double& Hi) {
		const auto Found = Chunks.find(Key.Packed());
		if (Found == Chunks.end())
		{
			return false;
		}
		Lo = Found->second.MinHeight;
		Hi = Found->second.MaxHeight;
		return true;
	});

	// Each wanted chunk, or what stands there until it is ready: the finer ones shown now, else its nearest built ancestor.
	// (That one covers everything round it, too: as one flew past, whole mountains went coarse for a moment.)
	TSet<uint64> Split;  // all that the chunks shown now are parts of
	TSet<uint64> Display;
	TArray<terrain::ChunkKey> Missing;
	for (const terrain::ChunkKey& Key : Wanted)
	{
		const uint64 Packed = Key.Packed();
		if (Chunks.count(Packed))
		{
			Display.Add(Packed);
			continue;
		}
		Missing.Add(Key);
		if (Missing.Num() == 1)
		{
			for (const uint64 Shown : Displayed)
			{
				bool bKnown = false;
				for (terrain::ChunkKey Ancestor = Unpack(Shown); Ancestor.level > 0 && !bKnown;)
				{
					Ancestor = Ancestor.Parent();
					Split.Add(Ancestor.Packed(), &bKnown);
				}
			}
		}
		if (Split.Contains(Packed))
		{
			TArray<uint64> Parts;
			double Share = 0.0;  // how much of it they cover
			for (const uint64 Shown : Displayed)
			{
				terrain::ChunkKey Part = Unpack(Shown);
				double PartShare = 1.0;
				while (Part.level > Key.level)
				{
					Part = Part.Parent();
					PartShare *= 0.25;
				}
				if (Part.Packed() == Packed)
				{
					Parts.Add(Shown);
					Share += PartShare;
				}
			}
			if (Share > 0.9999)
			{
				Display.Append(Parts);
				continue;
			}
		}
		for (terrain::ChunkKey Ancestor = Key; Ancestor.level > 0;)
		{
			Ancestor = Ancestor.Parent();
			if (Chunks.count(Ancestor.Packed()))
			{
				Display.Add(Ancestor.Packed());
				break;
			}
		}
	}
	// A chunk under a displayed ancestor is covered by it.
	TSet<uint64> Final;
	DeepestVisible = 0;
	for (const uint64 Packed : Display)
	{
		bool bCovered = false;
		for (terrain::ChunkKey Ancestor = Unpack(Packed); Ancestor.level > 0 && !bCovered;)
		{
			Ancestor = Ancestor.Parent();
			bCovered = Display.Contains(Ancestor.Packed());
		}
		if (!bCovered)
		{
			Final.Add(Packed);
			DeepestVisible = FMath::Max(DeepestVisible, Unpack(Packed).level);
		}
	}
	for (const uint64 Packed : Displayed)
	{
		if (!Final.Contains(Packed))
		{
			const auto Found = Chunks.find(Packed);
			if (Found != Chunks.end())
			{
				ChunkComponents[Found->second.Component]->SetVisibility(false);
			}
		}
	}
	bool bChanged = Final.Num() != Displayed.Num();
	for (const uint64 Packed : Final)
	{
		FChunk& Chunk = Chunks[Packed];
		Chunk.LastUsed = FrameCounter;
		if (!Displayed.Contains(Packed))
		{
			ChunkComponents[Chunk.Component]->SetVisibility(true);
			bChanged = true;
		}
	}
	if (bChanged)
	{
		// Beside a coarser chunk a chunk's shading fades to the coarser one's (M_Terrain, TILE_EDGE_HLSL).
		const std::function<bool(const terrain::ChunkKey&)> IsShown = [&Final](const terrain::ChunkKey& Key) { return Final.Contains(Key.Packed()); };
		for (const uint64 Packed : Final)
		{
			FChunk& Chunk = Chunks[Packed];
			if (const uint32 Sides = terrain::CoarserNeighbours(Unpack(Packed), IsShown); Sides != Chunk.CoarserSides)
			{
				Chunk.CoarserSides = Sides;
				ChunkComponents[Chunk.Component]->SetCustomPrimitiveDataFloat(11, static_cast<float>(Sides));
			}
		}
	}
	Displayed = MoveTemp(Final);
	VisibleCount = Displayed.Num();
	WantedMissing = Missing.Num();

	LaunchBuilds(Missing, Camera);
	if (static_cast<int32>(Chunks.size()) > ChunkBudget)
	{
		EvictChunks(Displayed);
	}

	if (Clouds)
	{
		const double Altitude = Camera.Length() - Terrain->Radius();
		const float Fade = static_cast<float>(CloudShellShare(Altitude / 1000.0));
		if (FMath::Abs(Fade - CloudFade) > 0.01f || (Fade == 0.0f) != (CloudFade == 0.0f))
		{
			CloudFade = Fade;
			for (UMaterialInstanceDynamic* Material : CloudMaterials)
			{
				Material->SetScalarParameterValue(TEXT("Fade"), Fade);
			}
			Clouds->SetVisibility(Fade > 0.0f);
		}
		if (const int32 Quality = FMath::Clamp(PlanetSimQuality::GetLevel(EQualityOption::Clouds), 0, 3); Quality != CloudQuality)
		{
			CloudQuality = Quality;
			for (UMaterialInstanceDynamic* Material : CloudMaterials)
			{
				Material->SetScalarParameterValue(TEXT("Steps"), CloudLayerSteps[Quality]);
				Material->SetScalarParameterValue(TEXT("ShadowSteps"), CloudLayerShadowSteps[Quality]);
			}
		}
	}
}

void ACelestialBodyActor::FlushTerrain(const FVector& CameraWorld, double TimeoutSeconds)
{
	const double Start = FPlatformTime::Seconds();
	while (FPlatformTime::Seconds() - Start < TimeoutSeconds)
	{
		CompleteBuilds(1000);
		UpdateTerrain(CameraWorld);
		if (WantedMissing == 0 && Jobs.Num() == 0 && (!Forest || Forest->IsSettled()))
		{
			return;
		}
		FPlatformProcess::Sleep(0.002f);
	}
}

void ACelestialBodyActor::LaunchBuilds(const TArray<terrain::ChunkKey>& Missing, const astro::Vec3d& Camera)
{
	using namespace CelestialBodyPrivate;
	if (Jobs.Num() >= MaxJobs || Missing.Num() == 0)
	{
		return;
	}
	// Coarse chunks first (they fill holes fastest), then nearest first.
	TArray<TPair<double, terrain::ChunkKey>> Order;
	Order.Reserve(Missing.Num());
	for (const terrain::ChunkKey& Key : Missing)
	{
		if (PendingKeys.Contains(Key.Packed()))
		{
			continue;
		}
		const terrain::ChunkBounds Bounds = terrain::ComputeChunkBounds(Key, Terrain->Radius(), 0.0, 0.0);
		Order.Add({Key.level * 1e12 + astro::Distance(Camera, Bounds.centre), Key});
	}
	Order.Sort([](const TPair<double, terrain::ChunkKey>& A, const TPair<double, terrain::ChunkKey>& B) { return A.Key < B.Key; });
	for (const TPair<double, terrain::ChunkKey>& Item : Order)
	{
		if (Jobs.Num() >= MaxJobs)
		{
			break;
		}
		TSharedPtr<FBuildJob, ESPMode::ThreadSafe> Job = MakeShared<FBuildJob, ESPMode::ThreadSafe>();
		Job->Key = Item.Value;
		PendingKeys.Add(Item.Value.Packed());
		Jobs.Add(Job);
		std::shared_ptr<const terrain::TerrainModel> Model = Terrain;
		UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job, Model]() {
			terrain::BuildChunkMesh(*Model, Job->Key, Job->Mesh);
			Job->bDone.store(true, std::memory_order_release);
		});
	}
}

int32 ACelestialBodyActor::CompleteBuilds(int32 MaxUploads)
{
	int32 Uploaded = 0;
	for (int32 Index = 0; Index < Jobs.Num() && Uploaded < MaxUploads;)
	{
		FBuildJob& Job = *Jobs[Index];
		if (!Job.bDone.load(std::memory_order_acquire))
		{
			++Index;
			continue;
		}
		UploadChunk(Job);
		PendingKeys.Remove(Job.Key.Packed());
		Jobs.RemoveAtSwap(Index);
		++Uploaded;
	}
	return Uploaded;
}

void ACelestialBodyActor::UploadChunk(FBuildJob& Job)
{
	using namespace CelestialBodyPrivate;
	const terrain::ChunkMesh& Mesh = Job.Mesh;
	const int32 Count = static_cast<int32>(Mesh.positions.size() / 3);
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> Uvs;
	TArray<FVector2D> GullyAlong, GullyRest;  // the gullies' slope (x, y; z) and strength, body-fixed axes
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;  // not a tangent: the part of the parent chunk's normal that is across this one's
	Vertices.SetNumUninitialized(Count);
	Normals.SetNumUninitialized(Count);
	Uvs.SetNumUninitialized(Count);
	GullyAlong.SetNumUninitialized(Count);
	GullyRest.SetNumUninitialized(Count);
	Colors.SetNumUninitialized(Count);
	Tangents.SetNumUninitialized(Count);
	const bool bGullies = Mesh.gullies.size() == static_cast<size_t>(Count) * 4;
	for (int32 V = 0; V < Count; ++V)
	{
		Vertices[V] = PlanetSim::ToUnreal(astro::Vec3d(Mesh.positions[V * 3], Mesh.positions[V * 3 + 1], Mesh.positions[V * 3 + 2]));
		Normals[V] = PlanetSim::DirectionToUnreal(astro::Vec3d(Mesh.normals[V * 3], Mesh.normals[V * 3 + 1], Mesh.normals[V * 3 + 2]));
		const FVector Coarser = PlanetSim::DirectionToUnreal(astro::Vec3d(Mesh.parentNormals[V * 3], Mesh.parentNormals[V * 3 + 1], Mesh.parentNormals[V * 3 + 2]));
		Tangents[V] = FProcMeshTangent(Coarser - Normals[V] * FVector::DotProduct(Coarser, Normals[V]), false);
		Uvs[V] = FVector2D(Mesh.uvs[V * 2], Mesh.uvs[V * 2 + 1]);
		Colors[V] = FColor(Mesh.colors[V * 4], Mesh.colors[V * 4 + 1], Mesh.colors[V * 4 + 2], Mesh.colors[V * 4 + 3]);
		GullyAlong[V] = bGullies ? FVector2D(Mesh.gullies[V * 4], Mesh.gullies[V * 4 + 1]) : FVector2D::ZeroVector;
		GullyRest[V] = bGullies ? FVector2D(Mesh.gullies[V * 4 + 2], Mesh.gullies[V * 4 + 3]) : FVector2D::ZeroVector;
	}
	TArray<int32> Triangles;
	AppendTriangles(Vertices, Mesh.indices, PlanetSim::DirectionToUnreal(Mesh.origin.Normalized()), Triangles);

	int32 ComponentIndex = INDEX_NONE;
	if (FreeComponents.Num() > 0)
	{
		ComponentIndex = FreeComponents.Pop(EAllowShrinking::No);
	}
	else
	{
		UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this);
		Component->SetupAttachment(Root);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->bUseAsyncCooking = false;
		Component->RegisterComponent();
		ComponentIndex = ChunkComponents.Add(Component);
	}
	UProceduralMeshComponent* Component = ChunkComponents[ComponentIndex];
	Component->SetRelativeLocation(PlanetSim::ToUnreal(Mesh.origin));
	Component->CreateMeshSection(0, Vertices, Triangles, Normals, Uvs, GullyAlong, GullyRest, TArray<FVector2D>(), Colors, Tangents, false);
	// Ground detail (M_Terrain): the chunk's offset from its snapped detail origin, m,
	// Unreal axes. The shader adds each pixel's position in the chunk.
	Component->SetCustomPrimitiveDataVector3(0, PlanetSim::DirectionToUnreal(Mesh.origin - terrain::DetailOrigin(Mesh.origin)));
	Component->SetCustomPrimitiveDataFloat(3, static_cast<float>(Mesh.shoreWidth));
	// For the gullies' cells: the detail origin in whole periods (body-fixed axes, exact in floats)
	// and the vertex spacing the heights were taken at (which octaves the vertices already have).
	const astro::Vec3d Periods = terrain::DetailOrigin(Mesh.origin) / terrain::kDetailPeriod;
	Component->SetCustomPrimitiveDataVector4(4, FVector4(std::round(Periods.x), std::round(Periods.y), std::round(Periods.z), Mesh.vertexSpacing));
	// Where the chunk is on its face's texture (its corner of low u and v, and how many of it make a
	// face), which neighbours are coarser (UpdateTerrain), and how much its vertices decide the shading, and its parent's.
	const double TilesPerFace = static_cast<double>(1 << Job.Key.level);
	Component->SetCustomPrimitiveDataVector4(8, FVector4(Job.Key.x / TilesPerFace, 1.0 - Job.Key.y / TilesPerFace, TilesPerFace, 0.0));
	Component->SetCustomPrimitiveDataVector4(12, FVector4(Mesh.nearWeight, Mesh.parentNearWeight, 0.0, 0.0));
	Component->SetMaterial(0, FaceMaterials.IsValidIndex(Job.Key.face) ? FaceMaterials[Job.Key.face] : nullptr);
	Component->SetCastShadow(Job.Key.level >= Lod.maxLevel - ShadowLevels);
	Component->SetVisibility(false);

	FChunk Chunk;
	Chunk.Component = ComponentIndex;
	Chunk.MinHeight = Mesh.minHeight;
	Chunk.MaxHeight = Mesh.maxHeight;
	Chunk.LastUsed = FrameCounter;
	Chunks[Job.Key.Packed()] = Chunk;
}

void ACelestialBodyActor::EvictChunks(const TSet<uint64>& Keep)
{
	using namespace CelestialBodyPrivate;
	TArray<TPair<uint64, uint64>> Candidates;  // last used, key
	for (const auto& Entry : Chunks)
	{
		if (!Keep.Contains(Entry.first) && Unpack(Entry.first).level > KeepLevels)
		{
			Candidates.Add({Entry.second.LastUsed, Entry.first});
		}
	}
	Candidates.Sort([](const TPair<uint64, uint64>& A, const TPair<uint64, uint64>& B) { return A.Key < B.Key; });
	const int32 Excess = static_cast<int32>(Chunks.size()) - ChunkBudget * 9 / 10;
	for (int32 Index = 0; Index < Excess && Index < Candidates.Num(); ++Index)
	{
		const auto Found = Chunks.find(Candidates[Index].Value);
		UProceduralMeshComponent* Component = ChunkComponents[Found->second.Component];
		Component->ClearAllMeshSections();
		Component->SetVisibility(false);
		FreeComponents.Add(Found->second.Component);
		Chunks.erase(Found);
	}
}

void ACelestialBodyActor::EndPlay(const EEndPlayReason::Type Reason)
{
	// Running builds only touch their own job and the shared terrain model.
	Jobs.Reset();
	PendingKeys.Reset();
	Super::EndPlay(Reason);
}
