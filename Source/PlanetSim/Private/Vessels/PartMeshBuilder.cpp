#include "Vessels/PartMeshBuilder.h"

#include "Materials/MaterialInterface.h"

#include "Universe/AstroConversions.h"

#include <cmath>

namespace PartMeshPrivate
{
	// Vertex colours, as in the part models: R how open a place is (0 a crease, 255 open),
	// G bare metal, B where soot and heat collect (158: evenly).
	constexpr uint8 EvenSoot = 158;

	// A ring of a lathe: what it looks like there too.
	struct FRing
	{
		double Radius = 0.0;
		double Z = 0.0;
		uint8 Open = 255;
		uint8 Bare = 0;
	};

	class FBuilder
	{
	public:
		FBuilder(PlanetSim::FPartMesh& InMesh, const astro::Vec3d& InPosition, const astro::Quatd& InRotation)
			: Mesh(InMesh), Position(InPosition), Rotation(InRotation)
		{
		}

		FVector Point(const astro::Vec3d& Local) const { return PlanetSim::ToUnreal(Position + Rotation.Rotate(Local)); }
		FVector Direction(const astro::Vec3d& Local) const { return PlanetSim::DirectionToUnreal(Rotation.Rotate(Local)); }

		// A surface of revolution. Bands that meet at less than about 25 degrees are smooth, others
		// keep a hard edge. Inside: seen from its axis. At: where its axis is.
		void Lathe(const TArray<FRing>& Rings, int32 Segments, double Wrap, bool bInside = false, const FVector2D& At = FVector2D::ZeroVector)
		{
			struct FBand
			{
				double NormalR = 0.0, NormalZ = 0.0, Length = 0.0;
			};
			TArray<FBand> Bands;
			for (int32 Index = 1; Index < Rings.Num(); ++Index)
			{
				FBand Band;
				const double Dz = Rings[Index].Z - Rings[Index - 1].Z, Dr = Rings[Index].Radius - Rings[Index - 1].Radius;
				Band.Length = std::sqrt(Dz * Dz + Dr * Dr);
				if (Band.Length > 0.0)
				{
					const double Side = bInside ? -1.0 : 1.0;
					Band.NormalR = Side * Dz / Band.Length;
					Band.NormalZ = -Side * Dr / Band.Length;
				}
				Bands.Add(Band);
			}
			auto NormalAt = [&Bands](int32 Band, int32 Other) {
				const FBand& A = Bands[Band];
				if (Bands.IsValidIndex(Other) && Bands[Other].Length > 0.0 && A.NormalR * Bands[Other].NormalR + A.NormalZ * Bands[Other].NormalZ > 0.9)
				{
					const FVector2D Sum(A.NormalR + Bands[Other].NormalR, A.NormalZ + Bands[Other].NormalZ);
					return Sum.GetSafeNormal();
				}
				return FVector2D(A.NormalR, A.NormalZ);
			};
			double Along = 0.0;
			for (int32 Index = 0; Index < Bands.Num(); ++Index)
			{
				const FRing& A = Rings[Index];
				const FRing& B = Rings[Index + 1];
				const double V0 = Along;
				Along += Bands[Index].Length;
				if (Bands[Index].Length <= 0.0 || (A.Radius <= 0.0 && B.Radius <= 0.0))
				{
					continue;
				}
				const FVector2D NormalA = NormalAt(Index, Index - 1), NormalB = NormalAt(Index, Index + 1);
				const int32 Base = Mesh.Vertices.Num();
				for (int32 Segment = 0; Segment <= Segments; ++Segment)
				{
					const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
					const double C = std::cos(Angle), S = std::sin(Angle);
					const double U = Wrap * Segment / Segments;
					const FProcMeshTangent Tangent(Direction({-S, C, 0.0}), false);
					Add(Point({At.X + A.Radius * C, At.Y + A.Radius * S, A.Z}), Direction({NormalA.X * C, NormalA.X * S, NormalA.Y}), FVector2D(U, V0), Tangent, A);
					Add(Point({At.X + B.Radius * C, At.Y + B.Radius * S, B.Z}), Direction({NormalB.X * C, NormalB.X * S, NormalB.Y}), FVector2D(U, V0 + Bands[Index].Length),
						Tangent, B);
				}
				for (int32 Segment = 0; Segment < Segments; ++Segment)
				{
					const int32 I0 = Base + Segment * 2;
					Mesh.Triangles.Append({I0, I0 + 1, I0 + 3, I0, I0 + 3, I0 + 2});
				}
			}
		}

		// A flat end.
		void Cap(double Radius, double Z, double Facing, int32 Segments, uint8 Open = 255, uint8 Bare = 0)
		{
			if (Radius <= 0.0)
			{
				return;
			}
			const FRing Look{Radius, Z, Open, Bare};
			const int32 Centre = Mesh.Vertices.Num();
			const FVector Normal = Direction({0.0, 0.0, Facing});
			const FProcMeshTangent Tangent(Direction({1.0, 0.0, 0.0}), false);
			Add(Point({0.0, 0.0, Z}), Normal, FVector2D(0.0, 0.0), Tangent, Look);
			for (int32 Segment = 0; Segment <= Segments; ++Segment)
			{
				const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
				const double X = Radius * std::cos(Angle), Y = Radius * std::sin(Angle);
				Add(Point({X, Y, Z}), Normal, FVector2D(X, Y * Facing), Tangent, Look);
			}
			for (int32 Segment = 0; Segment < Segments; ++Segment)
			{
				Mesh.Triangles.Append({Centre, Centre + 1 + Segment, Centre + 2 + Segment});
			}
		}

		// A bar lying on the surface from one (radius, z) to another: five sides, its outer edges cut.
		// Slope: how much narrower it is at the top, on each side. Steep ribs a few cm high cast
		// shadows thinner than the shadow map's texels, which came out as broken lines.
		void Bar(double Angle, double R0, double Z0, double R1, double Z1, double Width, double Height, uint8 Bare, double Slope = 0.0)
		{
			const double C = std::cos(Angle), S = std::sin(Angle);
			const double Length = std::sqrt((R1 - R0) * (R1 - R0) + (Z1 - Z0) * (Z1 - Z0));
			if (Length <= 0.0)
			{
				return;
			}
			const double OutR = (Z1 - Z0) / Length, OutZ = -(R1 - R0) / Length;
			const double Cut = FMath::Min(0.3 * Height, 0.25 * Width);
			// Across: the side's foot, the cut's two corners, and the same again on the other side.
			const double Half = 0.5 * Width, Top = Half - Slope;
			const double Across[6] = {-Half, -Top, -Top + Cut, Top - Cut, Top, Half};
			const double Lift[6] = {-0.01, Height - Cut, Height, Height, Height - Cut, -0.01};
			auto Corner = [&](int32 Index, bool bEnd) {
				const double R = (bEnd ? R1 : R0) + OutR * Lift[Index], Z = (bEnd ? Z1 : Z0) + OutZ * Lift[Index];
				return astro::Vec3d{R * C - Across[Index] * S, R * S + Across[Index] * C, Z};
			};
			for (int32 Side = 0; Side < 5; ++Side)
			{
				const double Da = Across[Side + 1] - Across[Side], Dl = Lift[Side + 1] - Lift[Side];
				const double Size = std::sqrt(Da * Da + Dl * Dl);
				const double Na = -Dl / Size, Nl = Da / Size;  // across, outwards
				Quad(Corner(Side, false), Corner(Side + 1, false), Corner(Side + 1, true), Corner(Side, true),
					{Nl * OutR * C - Na * S, Nl * OutR * S + Na * C, Nl * OutZ}, Length, Size, Side == 0 || Side == 4 ? 150 : 255, 255, Bare);
			}
			for (const bool bEnd : {false, true})
			{
				const double Sign = bEnd ? 1.0 : -1.0;
				const double AlongR = Sign * (R1 - R0) / Length, AlongZ = Sign * (Z1 - Z0) / Length;
				Quad(Corner(0, bEnd), Corner(1, bEnd), Corner(4, bEnd), Corner(5, bEnd), {AlongR * C, AlongR * S, AlongZ}, Width, Height, 150, 255, Bare);
				Quad(Corner(1, bEnd), Corner(2, bEnd), Corner(3, bEnd), Corner(4, bEnd), {AlongR * C, AlongR * S, AlongZ}, Width, Cut, 255, 255, Bare);
			}
		}

		// Every triangle faces outwards under the engine's convention: front-facing when
		// (P1 - P2) x (P0 - P2) points along the vertex normals.
		void Finish()
		{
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
		}

	private:
		void Add(const FVector& Vertex, const FVector& Normal, const FVector2D& UV, const FProcMeshTangent& Tangent, const FRing& Look)
		{
			Mesh.Vertices.Add(Vertex);
			Mesh.Normals.Add(Normal);
			Mesh.UVs.Add(UV);
			Mesh.Tangents.Add(Tangent);
			Mesh.Colors.Add(FColor(Look.Open, Look.Bare, EvenSoot, 255));
		}

		// Corners in order; the first two at the foot of it when Open and OpenFar differ.
		void Quad(const astro::Vec3d& P0, const astro::Vec3d& P1, const astro::Vec3d& P2, const astro::Vec3d& P3, const astro::Vec3d& Normal, double Long, double Wide,
			uint8 Open, uint8 OpenFar, uint8 Bare)
		{
			const int32 Base = Mesh.Vertices.Num();
			const FVector N = Direction(Normal);
			const FProcMeshTangent Tangent((Point(P3) - Point(P0)).GetSafeNormal(), false);
			Add(Point(P0), N, FVector2D(0.0, 0.0), Tangent, {0.0, 0.0, Open, Bare});
			Add(Point(P1), N, FVector2D(0.0, Wide), Tangent, {0.0, 0.0, OpenFar, Bare});
			Add(Point(P2), N, FVector2D(Long, Wide), Tangent, {0.0, 0.0, OpenFar, Bare});
			Add(Point(P3), N, FVector2D(Long, 0.0), Tangent, {0.0, 0.0, Open, Bare});
			Mesh.Triangles.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 3});
		}

		PlanetSim::FPartMesh& Mesh;
		const astro::Vec3d Position;
		const astro::Quatd Rotation;
	};

	// Texture wrap: an even number of metres around, so textures tiling every 2, 1 or 0.5 m meet.
	double WrapMetres(double Radius)
	{
		return FMath::Max(2.0, 2.0 * FMath::RoundToDouble(UE_DOUBLE_PI * Radius));
	}

	int32 SmoothSegments(double Radius)
	{
		return FMath::Clamp(FMath::RoundToInt32(2.0 * UE_DOUBLE_PI * Radius / 0.12), 40, 112);
	}

	// The end of a tank: a short skirt with the dome bulging back out of it, bare metal in its
	// shade. Way is +1 for the top, -1 for the bottom.
	void AddDome(FBuilder& Builder, double Radius, double Z, double Way, double Room, int32 Segments, double Wrap)
	{
		const double Depth = FMath::Min(0.5 * Radius, 0.35 * Room);
		const double Wall = FMath::Min(0.03, 0.05 * Radius);
		const double Inner = Radius - Wall;
		Builder.Lathe({{Radius, Z, 255, 255}, {Inner, Z, 255, 255}}, Segments, Wrap, Way > 0.0);
		Builder.Lathe({{Inner, Z, 200, 0}, {Inner, Z - Way * Depth, 60, 0}}, Segments, Wrap, Way > 0.0);
		TArray<FRing> Dome;
		constexpr int32 Steps = 12;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const double A = 0.5 * UE_DOUBLE_PI * Step / Steps;
			const double Out = std::sin(A);
			Dome.Add({Inner * std::cos(A), Z - Way * (Depth - (Depth - 0.015) * Out), static_cast<uint8>(60.0 + 195.0 * Out), 160});
		}
		Builder.Lathe(Dome, Segments, Wrap, Way < 0.0);
		// The manhole cover.
		if (Radius > 0.5)
		{
			const double R = FMath::Min(0.3, 0.2 * Radius);
			Builder.Lathe({{R, Z - Way * 0.05, 120, 255}, {R, Z - Way * 0.002, 255, 255}, {0.0, Z - Way * 0.002, 255, 255}}, 32, 2.0, Way < 0.0);
		}
	}

	// The frames at the ends of a section of skin: bare metal rings standing a little proud.
	void AddFlange(FBuilder& Builder, double Radius, double Z, double Way, double Height, int32 Segments, double Wrap)
	{
		const double Proud = FMath::Clamp(0.008 * Radius, 0.005, 0.02);
		const double Far = Z - Way * Height;
		TArray<FRing> Rings = {{Radius - 0.005, Far, 150, 255}, {Radius + Proud, Far + Way * Proud, 255, 255}, {Radius + Proud, Z - Way * Proud, 255, 255}, {Radius, Z, 255, 255}};
		Builder.Lathe(Rings, Segments, Wrap, Way < 0.0);
	}

	void BuildTank(FBuilder& Builder, const vessel::PartDefinition& Definition)
	{
		const double Z0 = Definition.profile.front().z, Z1 = Definition.profile.back().z;
		const double Radius = Definition.profile.front().radius;
		const double Length = Z1 - Z0;
		const int32 Segments = SmoothSegments(Radius);
		const double Wrap = WrapMetres(Radius);
		const double Flange = FMath::Min(FMath::Clamp(0.05 * Radius, 0.03, 0.14), 0.1 * Length);
		Builder.Lathe({{Radius, Z0, 255, 0}, {Radius, Z1, 255, 0}}, Segments, Wrap);
		AddFlange(Builder, Radius, Z1, 1.0, Flange, Segments, Wrap);
		AddFlange(Builder, Radius, Z0, -1.0, Flange, Segments, Wrap);
		AddDome(Builder, Radius, Z1, 1.0, Length, Segments, Wrap);
		AddDome(Builder, Radius, Z0, -1.0, Length, Segments, Wrap);

		// Between the two propellants: an intertank, stiffened with hat sections. Its place is
		// where the lower one's volume ends.
		const bool bLong = Length > 2.4 * Radius && Length > 2.0;
		const double Middle = Z0 + 0.4 * Length;
		const double Half = 0.5 * FMath::Min(0.8 * Radius, 0.12 * Length);
		if (bLong)
		{
			const int32 Stringers = FMath::Clamp(FMath::RoundToInt32(2.0 * UE_DOUBLE_PI * Radius / 0.17), 12, 120);
			const double Width = 0.4 * 2.0 * UE_DOUBLE_PI * Radius / Stringers;
			for (int32 Index = 0; Index < Stringers; ++Index)
			{
				Builder.Bar(2.0 * UE_DOUBLE_PI * (Index + 0.5) / Stringers, Radius, Middle - Half, Radius, Middle + Half, Width, 0.25 * Width, 0, 0.22 * Width);
			}
			for (const double Z : {Middle - Half, Middle + Half})
			{
				Builder.Lathe({{Radius - 0.005, Z - 0.04, 150, 255}, {Radius + 0.014, Z - 0.03, 255, 255}, {Radius + 0.014, Z + 0.03, 255, 255}, {Radius - 0.005, Z + 0.04, 150, 255}},
					Segments, Wrap);
			}
		}

		// The cable tunnel, and the upper propellant's line down past the lower tank: at 45 degrees
		// to where boosters and legs usually go.
		if (Length > 1.2 && Radius > 0.4)
		{
			const double Width = FMath::Clamp(0.1 * Radius, 0.07, 0.3);
			Builder.Bar(0.25 * UE_DOUBLE_PI, Radius, Z0 + Flange + 0.02, Radius, Z1 - Flange - 0.02, Width, 0.4 * Width, 0);
			const int32 Straps = FMath::Max(FMath::RoundToInt32(Length / 1.5), 2);
			for (int32 Strap = 0; Strap < Straps; ++Strap)
			{
				const double Z = Z0 + Flange + 0.1 + (Length - 2.0 * Flange - 0.2) * (Strap + 0.5) / Straps;
				Builder.Bar(0.25 * UE_DOUBLE_PI, Radius, Z - 0.03, Radius, Z + 0.03, 1.25 * Width, 0.43 * Width, 255);
			}
		}
		if (bLong && Radius > 0.7)
		{
			const double Pipe = FMath::Clamp(0.055 * Radius, 0.04, 0.2);
			const double Away = Radius + 1.35 * Pipe;
			const double Angle = 1.25 * UE_DOUBLE_PI;
			const FVector2D At(Away * std::cos(Angle), Away * std::sin(Angle));
			const double Low = Z0 + Flange + 1.5 * Pipe, High = Middle + 0.6 * Half;
			Builder.Lathe({{0.0, Low - 1.4 * Pipe, 120, 0}, {0.6 * Pipe, Low - 1.2 * Pipe, 160, 0}, {Pipe, Low - 0.3 * Pipe, 220, 0}, {Pipe, Low, 220, 0}, {Pipe, High, 220, 0},
							  {0.8 * Pipe, High + 0.8 * Pipe, 220, 0}, {0.0, High + 1.4 * Pipe, 160, 0}},
				24, 2.0, false, At);
			const int32 Brackets = FMath::Max(FMath::RoundToInt32((High - Low) / 1.8), 2);
			for (int32 Bracket = 0; Bracket < Brackets; ++Bracket)
			{
				const double Z = FMath::Lerp(Low, High, (Bracket + 0.5) / Brackets);
				Builder.Bar(Angle, Radius, Z - 0.025, Radius, Z + 0.025, 2.4 * Pipe, 1.35 * Pipe, 255);
				Builder.Lathe({{Pipe + 0.001, Z - 0.035, 200, 255}, {Pipe + 0.012, Z - 0.03, 255, 255}, {Pipe + 0.012, Z + 0.03, 255, 255}, {Pipe + 0.001, Z + 0.035, 200, 255}}, 24, 2.0,
					false, At);
			}
		}
	}

	// A skin of stringers between two rings.
	void BuildSkin(FBuilder& Builder, double R0, double Z0, double R1, double Z1, bool bHollow)
	{
		const double Radius = FMath::Max(R0, R1);
		const int32 Segments = SmoothSegments(Radius);
		const double Wrap = WrapMetres(Radius);
		const double Length = std::sqrt((R1 - R0) * (R1 - R0) + (Z1 - Z0) * (Z1 - Z0));
		const double Flange = FMath::Min(FMath::Clamp(0.05 * Radius, 0.03, 0.12), 0.15 * Length);
		Builder.Lathe({{R0, Z0, 255, 0}, {R1, Z1, 255, 0}}, Segments, Wrap);
		AddFlange(Builder, R1, Z1, 1.0, Flange, Segments, Wrap);
		AddFlange(Builder, R0, Z0, -1.0, Flange, Segments, Wrap);
		const double Small = FMath::Max(FMath::Min(R0, R1), 0.3);
		const int32 Stringers = FMath::Clamp(FMath::RoundToInt32(2.0 * UE_DOUBLE_PI * Small / 0.22), 8, 96);
		const double Width = 0.28 * 2.0 * UE_DOUBLE_PI * Small / Stringers;
		const double T0 = Flange / Length + 0.02, T1 = 1.0 - T0;
		for (int32 Index = 0; Index < Stringers; ++Index)
		{
			Builder.Bar(2.0 * UE_DOUBLE_PI * (Index + 0.5) / Stringers, FMath::Lerp(R0, R1, T0), FMath::Lerp(Z0, Z1, T0), FMath::Lerp(R0, R1, T1), FMath::Lerp(Z0, Z1, T1), Width,
				0.25 * Width, 0, 0.28 * Width);
		}
		// Seen from the ends: the inside of the skin, with frames.
		const double Wall = 0.03;
		auto Inner = [&](double T, double In) { return FMath::Lerp(R0, R1, T) - Wall - In; };
		if (bHollow)
		{
			TArray<FRing> Rings;
			const int32 Frames = FMath::Max(FMath::RoundToInt32(Length / 0.7), 2);
			Rings.Add({Inner(0.0, 0.0), Z0, 200, 200});
			for (int32 Frame = 1; Frame < Frames; ++Frame)
			{
				const double T = static_cast<double>(Frame) / Frames, D = 0.02 / Length;
				for (const FVector2D& P : {FVector2D(T - D, 0.0), FVector2D(T - D, 0.05), FVector2D(T + D, 0.05), FVector2D(T + D, 0.0)})
				{
					Rings.Add({Inner(P.X, P.Y), FMath::Lerp(Z0, Z1, P.X), static_cast<uint8>(P.Y > 0.0 ? 200 : 120), 200});
				}
			}
			Rings.Add({Inner(1.0, 0.0), Z1, 200, 200});
			Builder.Lathe(Rings, Segments, Wrap, true);
			Builder.Lathe({{R0, Z0, 255, 255}, {Inner(0.0, 0.0), Z0, 255, 255}}, Segments, Wrap, true);
			Builder.Lathe({{R1, Z1, 255, 255}, {Inner(1.0, 0.0), Z1, 255, 255}}, Segments, Wrap, false);
		}
		else
		{
			Builder.Cap(R1, Z1, 1.0, Segments, 220, 200);
			Builder.Cap(R0, Z0, -1.0, Segments, 220, 200);
		}
	}

	void BuildPlain(FBuilder& Builder, const vessel::PartDefinition& Definition, int32 Segments)
	{
		TArray<FRing> Rings;
		for (const vessel::ProfilePoint& Point : Definition.profile)
		{
			Rings.Add({Point.radius, Point.z, 255, 0});
		}
		Builder.Lathe(Rings, Segments, WrapMetres(Definition.MaxRadius()));
		Builder.Cap(Definition.profile.back().radius, Definition.profile.back().z, 1.0, Segments);
		Builder.Cap(Definition.profile.front().radius, Definition.profile.front().z, -1.0, Segments);
	}
}

PlanetSim::FPartMesh PlanetSim::BuildPartMesh(const vessel::PartDefinition& Definition, const astro::Vec3d& Position,
	const astro::Quatd& Rotation, int32 Segments)
{
	using namespace PartMeshPrivate;
	FPartMesh Mesh;
	const std::vector<vessel::ProfilePoint>& Profile = Definition.profile;
	if (Profile.size() < 2)
	{
		return Mesh;
	}
	FBuilder Builder(Mesh, Position, Rotation);
	const bool bCylinder = Profile.size() == 2 && Profile.front().radius == Profile.back().radius;
	if (Definition.procedural && Definition.procedural->kind == vessel::ProceduralKind::Adapter && Profile.size() == 2)
	{
		BuildSkin(Builder, Profile.front().radius, Profile.front().z, Profile.back().radius, Profile.back().z, false);
	}
	else if (bCylinder && Definition.tank && !Definition.engine && !Definition.heatShield)
	{
		BuildTank(Builder, Definition);
	}
	else
	{
		BuildPlain(Builder, Definition, Segments > 0 ? Segments : SmoothSegments(Definition.MaxRadius()));
		if (Definition.procedural && Definition.procedural->kind == vessel::ProceduralKind::NoseCone)
		{
			const double Radius = Profile.front().radius;
			AddFlange(Builder, Radius, Profile.front().z, -1.0, FMath::Clamp(0.05 * Radius, 0.02, 0.12), SmoothSegments(Radius), WrapMetres(Radius));
		}
	}
	Builder.Finish();

	// Collision hull: a coarser ring at every profile point.
	constexpr int32 HullSegments = 12;
	for (const vessel::ProfilePoint& Point : Profile)
	{
		if (Point.radius <= 0.0)
		{
			Mesh.HullPoints.Add(Builder.Point({0.0, 0.0, Point.z}));
			continue;
		}
		for (int32 Segment = 0; Segment < HullSegments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / HullSegments;
			Mesh.HullPoints.Add(Builder.Point({Point.radius * std::cos(Angle), Point.radius * std::sin(Angle), Point.z}));
		}
	}
	return Mesh;
}

PlanetSim::FPartMesh PlanetSim::BuildShroudMesh(const vessel::PartDefinition& Definition, const vessel::CraftPart& Part, const astro::Vec3d& Position,
	const astro::Quatd& Rotation)
{
	using namespace PartMeshPrivate;
	FPartMesh Mesh;
	const vessel::AttachNode* Node = Definition.FindNode(Part.shroudNode);
	if (!Node || Part.shroudLength <= 0.0)
	{
		return Mesh;
	}
	FBuilder Builder(Mesh, Position, Rotation);
	const double Near = Node->position.z, Far = Near + (Node->direction.z < 0.0 ? -1.0 : 1.0) * Part.shroudLength;
	if (Far > Near)
	{
		BuildSkin(Builder, Part.shroudRadius, Near, Part.shroudTopRadius, Far, true);
	}
	else
	{
		BuildSkin(Builder, Part.shroudTopRadius, Far, Part.shroudRadius, Near, true);
	}
	Builder.Finish();
	return Mesh;
}

const vessel::PartDefinition& PlanetSim::ShroudLook()
{
	static const vessel::PartDefinition Look = [] {
		vessel::PartDefinition Definition;
		Definition.finish = "paint";
		Definition.color[0] = Definition.color[1] = 0.8f;
		Definition.color[2] = 0.79f;
		return Definition;
	}();
	return Look;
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
