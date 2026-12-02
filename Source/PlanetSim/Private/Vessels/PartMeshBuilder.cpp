#include "Vessels/PartMeshBuilder.h"

#include "Materials/MaterialInterface.h"

#include "Universe/AstroConversions.h"

#include <cmath>

PlanetSim::FPartMesh PlanetSim::BuildPartMesh(const vessel::PartDefinition& Definition, const astro::Vec3d& Position,
	const astro::Quatd& Rotation, int32 Segments)
{
	FPartMesh Mesh;
	const std::vector<vessel::ProfilePoint>& Profile = Definition.profile;
	if (Profile.size() < 2)
	{
		return Mesh;
	}
	auto ToComponent = [&](const astro::Vec3d& Local) { return PlanetSim::ToUnreal(Position + Rotation.Rotate(Local)); };
	auto NormalToComponent = [&](const astro::Vec3d& Local) { return PlanetSim::DirectionToUnreal(Rotation.Rotate(Local)); };

	// Texture wrap: an even number of metres around the widest circumference.
	const double Circumference = 2.0 * UE_DOUBLE_PI * Definition.MaxRadius();
	const double Wrap = FMath::Max(2.0, 2.0 * FMath::RoundToDouble(Circumference / 2.0));

	// Side: each profile segment is its own band of quads with flat (per-band) slope
	// normals, so hard edges between bands stay crisp.
	double ArcLength = 0.0;
	for (size_t Band = 1; Band < Profile.size(); ++Band)
	{
		const vessel::ProfilePoint& A = Profile[Band - 1];
		const vessel::ProfilePoint& B = Profile[Band];
		const double Dz = B.z - A.z;
		const double Dr = B.radius - A.radius;
		const double Length = std::sqrt(Dz * Dz + Dr * Dr);
		const double V0 = ArcLength;
		ArcLength += Length;
		if (Length <= 0.0 || (A.radius <= 0.0 && B.radius <= 0.0))
		{
			continue;
		}
		// Outward normal of the slanted band in the (radial, z) plane.
		const double NormalRadial = Dz / Length;
		const double NormalZ = -Dr / Length;
		const int32 Base = Mesh.Vertices.Num();
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
			const double C = std::cos(Angle), S = std::sin(Angle);
			const double U = Wrap * Segment / Segments;
			Mesh.Vertices.Add(ToComponent({A.radius * C, A.radius * S, A.z}));
			Mesh.Vertices.Add(ToComponent({B.radius * C, B.radius * S, B.z}));
			Mesh.UVs.Add(FVector2D(U, V0));
			Mesh.UVs.Add(FVector2D(U, V0 + Length));
			const FVector Normal = NormalToComponent({NormalRadial * C, NormalRadial * S, NormalZ});
			const FProcMeshTangent Tangent(NormalToComponent({-S, C, 0.0}), false);
			Mesh.Normals.Add(Normal);
			Mesh.Normals.Add(Normal);
			Mesh.Tangents.Add(Tangent);
			Mesh.Tangents.Add(Tangent);
		}
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const int32 I0 = Base + Segment * 2;
			Mesh.Triangles.Append({I0, I0 + 1, I0 + 3, I0, I0 + 3, I0 + 2});
		}
	}

	// End caps.
	auto AddCap = [&](const vessel::ProfilePoint& End, double Facing) {
		if (End.radius <= 0.0)
		{
			return;
		}
		const int32 Centre = Mesh.Vertices.Num();
		const FVector Normal = NormalToComponent({0.0, 0.0, Facing});
		const FProcMeshTangent Tangent(NormalToComponent({1.0, 0.0, 0.0}), false);
		Mesh.Vertices.Add(ToComponent({0.0, 0.0, End.z}));
		Mesh.Normals.Add(Normal);
		Mesh.UVs.Add(FVector2D(0.0, 0.0));
		Mesh.Tangents.Add(Tangent);
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
			const double X = End.radius * std::cos(Angle), Y = End.radius * std::sin(Angle);
			Mesh.Vertices.Add(ToComponent({X, Y, End.z}));
			Mesh.Normals.Add(Normal);
			Mesh.UVs.Add(FVector2D(X, Y * Facing));
			Mesh.Tangents.Add(Tangent);
		}
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			Mesh.Triangles.Append({Centre, Centre + 1 + Segment, Centre + 2 + Segment});
		}
	};
	AddCap(Profile.back(), 1.0);
	AddCap(Profile.front(), -1.0);

	// Make every triangle face outwards under the engine's convention: front-facing
	// when (P1 - P2) x (P0 - P2) points along the vertex normal.
	for (int32 Index = 0; Index + 2 < Mesh.Triangles.Num(); Index += 3)
	{
		const FVector& P0 = Mesh.Vertices[Mesh.Triangles[Index]];
		const FVector& P1 = Mesh.Vertices[Mesh.Triangles[Index + 1]];
		const FVector& P2 = Mesh.Vertices[Mesh.Triangles[Index + 2]];
		const FVector FaceNormal = (P1 - P2) ^ (P0 - P2);
		const FVector VertexNormal = Mesh.Normals[Mesh.Triangles[Index]] + Mesh.Normals[Mesh.Triangles[Index + 1]] + Mesh.Normals[Mesh.Triangles[Index + 2]];
		if (FVector::DotProduct(FaceNormal, VertexNormal) < 0.0)
		{
			Swap(Mesh.Triangles[Index + 1], Mesh.Triangles[Index + 2]);
		}
	}

	// Collision hull: a coarser ring at every profile point.
	constexpr int32 HullSegments = 12;
	for (const vessel::ProfilePoint& Point : Profile)
	{
		if (Point.radius <= 0.0)
		{
			Mesh.HullPoints.Add(ToComponent({0.0, 0.0, Point.z}));
			continue;
		}
		for (int32 Segment = 0; Segment < HullSegments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / HullSegments;
			Mesh.HullPoints.Add(ToComponent({Point.radius * std::cos(Angle), Point.radius * std::sin(Angle), Point.z}));
		}
	}
	return Mesh;
}

FString PlanetSim::PartFinish(const vessel::PartDefinition& Definition)
{
	if (!Definition.finish.empty())
	{
		return UTF8_TO_TCHAR(Definition.finish.c_str());
	}
	if (Definition.heatShield)
	{
		return TEXT("ablator");
	}
	if (Definition.engine && Definition.engine->throttleable)
	{
		return TEXT("metal");
	}
	if (Definition.decoupler || Definition.leg)
	{
		return TEXT("metal");
	}
	return TEXT("paint");
}

UMaterialInterface* PlanetSim::PartMaterial(const vessel::PartDefinition& Definition)
{
	const FString Finish = PartFinish(Definition);
	const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Materials/Parts/MI_Part_%s.MI_Part_%s"), *Finish.Left(1).ToUpper().Append(Finish.Mid(1)),
		*Finish.Left(1).ToUpper().Append(Finish.Mid(1)));
	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return Material;
	}
	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Part.M_Part"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return Material;
	}
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
}
