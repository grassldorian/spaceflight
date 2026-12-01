#include "Vessels/PartMeshBuilder.h"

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

	// Side: each profile segment is its own band of quads with flat (per-band) slope
	// normals, so hard edges between bands stay crisp.
	for (size_t Band = 1; Band < Profile.size(); ++Band)
	{
		const vessel::ProfilePoint& A = Profile[Band - 1];
		const vessel::ProfilePoint& B = Profile[Band];
		const double Dz = B.z - A.z;
		const double Dr = B.radius - A.radius;
		const double Length = std::sqrt(Dz * Dz + Dr * Dr);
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
			Mesh.Vertices.Add(ToComponent({A.radius * C, A.radius * S, A.z}));
			Mesh.Vertices.Add(ToComponent({B.radius * C, B.radius * S, B.z}));
			const FVector Normal = NormalToComponent({NormalRadial * C, NormalRadial * S, NormalZ});
			Mesh.Normals.Add(Normal);
			Mesh.Normals.Add(Normal);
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
		Mesh.Vertices.Add(ToComponent({0.0, 0.0, End.z}));
		Mesh.Normals.Add(Normal);
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
			Mesh.Vertices.Add(ToComponent({End.radius * std::cos(Angle), End.radius * std::sin(Angle), End.z}));
			Mesh.Normals.Add(Normal);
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
