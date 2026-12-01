#include "Planets/CelestialBodyActor.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#include "Universe/AstroConversions.h"

#include <cmath>

namespace
{
	// Maps a point on the [-1, 1] cube onto the unit sphere with near-uniform cells.
	astro::Vec3d Spherify(const astro::Vec3d& c)
	{
		const double x2 = c.x * c.x, y2 = c.y * c.y, z2 = c.z * c.z;
		return {c.x * std::sqrt(1.0 - y2 / 2.0 - z2 / 2.0 + y2 * z2 / 3.0),
			c.y * std::sqrt(1.0 - x2 / 2.0 - z2 / 2.0 + x2 * z2 / 3.0),
			c.z * std::sqrt(1.0 - x2 / 2.0 - y2 / 2.0 + x2 * y2 / 3.0)};
	}
}

ACelestialBodyActor::ACelestialBodyActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->bUseAsyncCooking = true;
	Mesh->SetMobility(EComponentMobility::Movable);
	RootComponent = Mesh;
}

void ACelestialBodyActor::Setup(astro::BodyId InBody, int32 Resolution, const astro::Vec3d& FaceCentre, const FLinearColor& Color)
{
	Body = InBody;
	const double Radius = astro::GetBody(Body).meanRadius;
	const int32 N = FMath::Max(2, Resolution & ~1);

	// Local basis whose +z is FaceCentre, so that direction is a face-centre vertex.
	const astro::Vec3d Up = FaceCentre.Normalized();
	astro::Vec3d East = astro::Cross(astro::Vec3d(0.0, 0.0, 1.0), Up);
	if (East.LengthSquared() < 1e-12)
	{
		East = astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), Up);
	}
	East = East.Normalized();
	const astro::Vec3d North = astro::Cross(Up, East);
	auto ToBodyFixed = [&](const astro::Vec3d& Local) { return East * Local.x + North * Local.y + Up * Local.z; };

	struct FFace
	{
		astro::Vec3d Normal, AxisA, AxisB;
	};
	const FFace Faces[6] = {
		{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
		{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
		{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
		{{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
		{{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},
		{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
	};

	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInstanceDynamic* Material = BaseMaterial ? UMaterialInstanceDynamic::Create(BaseMaterial, this) : nullptr;
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}

	const int32 Row = N + 1;
	for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
	{
		const FFace& Face = Faces[FaceIndex];
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<int32> Triangles;
		Vertices.Reserve(Row * Row);
		Normals.Reserve(Row * Row);
		Triangles.Reserve(N * N * 6);

		for (int32 J = 0; J <= N; ++J)
		{
			for (int32 I = 0; I <= N; ++I)
			{
				const double A = 2.0 * I / N - 1.0;
				const double B = 2.0 * J / N - 1.0;
				const astro::Vec3d Direction = ToBodyFixed(Spherify(Face.Normal + Face.AxisA * A + Face.AxisB * B));
				Vertices.Add(PlanetSim::ToUnreal(Direction * Radius));
				Normals.Add(PlanetSim::DirectionToUnreal(Direction));
			}
		}

		// The engine treats a triangle as front-facing when (P1 - P2) x (P0 - P2)
		// points at the viewer. The Y mirror can flip that, so test it once per face.
		const int32 V00 = 0, V10 = 1, V11 = Row + 1;
		const FVector FaceNormal = (Vertices[V10] - Vertices[V11]) ^ (Vertices[V00] - Vertices[V11]);
		const bool bFlip = FVector::DotProduct(FaceNormal, Vertices[V00]) < 0.0;

		for (int32 J = 0; J < N; ++J)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const int32 P00 = J * Row + I;
				const int32 P10 = P00 + 1;
				const int32 P01 = P00 + Row;
				const int32 P11 = P01 + 1;
				if (bFlip)
				{
					Triangles.Append({P00, P11, P10, P00, P01, P11});
				}
				else
				{
					Triangles.Append({P00, P10, P11, P00, P11, P01});
				}
			}
		}

		Mesh->CreateMeshSection(FaceIndex, Vertices, Triangles, Normals, TArray<FVector2D>(), TArray<FColor>(),
			TArray<FProcMeshTangent>(), false);
		if (Material)
		{
			Mesh->SetMaterial(FaceIndex, Material);
		}
	}
}
