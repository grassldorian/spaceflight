#include "Vessels/CanopyMesh.h"

#include "ProceduralMeshComponent.h"

namespace CanopyPrivate
{
	constexpr int32 Gores = 32;       // even, as every other one is white
	constexpr int32 GoreSteps = 4;    // across a gore
	constexpr int32 Rings = 14;       // from the vent to the skirt
	constexpr double LineThickness = 0.03;  // m, half across: thicker than real ones, or they would flicker

	struct FSection
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FColor> Colors;
		TArray<int32> Triangles;
	};

	// The cloth's shape along a seam, v = 0 at the vent .. 1 at the skirt: (radius, height) in metres.
	FVector2D Seam(double V, double Radius, double Inflation)
	{
		// Open: a flattened dome with a vent in its crown, whose skirt curls in a little.
		const double Angle = FMath::Lerp(FMath::DegreesToRadians(4.0), FMath::DegreesToRadians(101.0), V);
		const FVector2D Open(Radius * FMath::Sin(Angle), 0.72 * Radius * FMath::Cos(Angle));
		// Filling: the crown holds the first bubble of air, below it the cloth hangs as a tube.
		const double ClothLength = 1.45 * Radius;
		const double Tube = Radius * FMath::Lerp(0.05, 0.3, Inflation);
		const double Bubble = FMath::Max(0.0, FMath::Sin(UE_DOUBLE_PI * FMath::Min(V * 1.5, 1.0))) * Radius * 0.55 * Inflation;
		const FVector2D Closed(FMath::Min(V * 5.0, 1.0) * Tube + Bubble, 0.5 * ClothLength - V * ClothLength);
		return FMath::Lerp(Closed, Open, FMath::SmoothStep(0.15, 1.0, Inflation));
	}
}

void PlanetSim::BuildCanopy(UProceduralMeshComponent& Mesh, double RadiusMeters, double LineMeters, double Inflation)
{
	using namespace CanopyPrivate;
	const double Open = FMath::Clamp(Inflation, 0.0, 1.0);
	const double Radius = RadiusMeters;
	const FVector2D SkirtSeam = Seam(1.0, Radius, Open);
	// The lines are as long as they are: the wider the skirt, the closer it is to where they meet.
	const double SkirtHeight = FMath::Sqrt(FMath::Max(FMath::Square(LineMeters) - FMath::Square(SkirtSeam.X), 1.0));

	auto Point = [&](double V, double Gore, bool bSkirt) {
		const double Across = Gore - FMath::FloorToDouble(Gore);
		const double Between = FMath::Sin(UE_DOUBLE_PI * Across);  // 0 on a seam .. 1 in a gore's middle
		const FVector2D At = Seam(V, Radius, Open);
		const FVector2D Near = Seam(FMath::Min(V + 0.02, 1.0), Radius, Open), Far = Seam(FMath::Max(V - 0.02, 0.0), Radius, Open);
		const FVector2D Along = (Near - Far).GetSafeNormal();
		const FVector2D Out(-Along.Y, Along.X);  // away from the air inside
		// Each gore billows between its seams, most halfway down; a half-empty one hangs in folds.
		const double Width = UE_DOUBLE_TWO_PI * At.X / Gores;
		const double Fold = FMath::Min(0.06 * Radius * V, 0.5 * At.X);  // never through the axis
		const double Billow = Between * (Width * FMath::Lerp(0.2, 0.34, V) * Open) + (1.0 - Open) * Fold * FMath::Sin(UE_DOUBLE_TWO_PI * Gore / 4.0);
		double R = At.X + Out.X * Billow;
		double Z = At.Y + Out.Y * Billow;
		if (bSkirt)
		{
			Z += 0.35 * Width * Between * Open;  // the hem's arch from line to line
		}
		const double Angle = UE_DOUBLE_TWO_PI * Gore / Gores;
		return FVector(R * FMath::Cos(Angle), R * FMath::Sin(Angle), Z - SkirtSeam.Y + SkirtHeight) * 100.0;
	};

	FSection Sections[3];
	for (int32 Gore = 0; Gore < Gores; ++Gore)
	{
		FSection& Cloth = Sections[Gore % 2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 First = Cloth.Vertices.Num();
			for (int32 Ring = 0; Ring <= Rings; ++Ring)
			{
				const double V = static_cast<double>(Ring) / Rings;
				for (int32 Step = 0; Step <= GoreSteps; ++Step)
				{
					// Just inside the gore, so that the last column doesn't belong to the next one.
					const double G = Gore + FMath::Clamp(static_cast<double>(Step) / GoreSteps, 1e-4, 1.0 - 1e-4);
					const FVector P = Point(V, G, Ring == Rings);
					const FVector Du = Point(V, FMath::Min(G + 0.02, Gore + 1.0 - 1e-5), false) - Point(V, FMath::Max(G - 0.02, Gore + 1e-5), false);
					const FVector Dv = Point(FMath::Min(V + 0.02, 1.0), G, false) - Point(FMath::Max(V - 0.02, 0.0), G, false);
					const FVector Normal = (Dv ^ Du).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
					Cloth.Vertices.Add(P);
					Cloth.Normals.Add(Side == 0 ? Normal : -Normal);
					Cloth.UVs.Add(FVector2D(UE_DOUBLE_TWO_PI * Radius * G / Gores, 1.6 * Radius * V));
					// Vertex colours as on parts: how open the place is, bare metal, where soot collects.
					const double Seamed = Step == 0 || Step == GoreSteps ? 0.72 : 1.0;
					Cloth.Colors.Add(FColor(static_cast<uint8>(255.0 * Seamed * (Side == 0 ? 1.0 : 0.8)), 0, 100));
				}
			}
			for (int32 Ring = 0; Ring < Rings; ++Ring)
			{
				for (int32 Step = 0; Step < GoreSteps; ++Step)
				{
					const int32 A = First + Ring * (GoreSteps + 1) + Step;
					const int32 B = A + GoreSteps + 1;
					// The same way round whatever the shape: they stay as they are while the canopy fills.
					if (Side == 0)
					{
						Cloth.Triangles.Append({A, A + 1, B, A + 1, B + 1, B});
					}
					else
					{
						Cloth.Triangles.Append({A, B, A + 1, A + 1, B, B + 1});
					}
				}
			}
		}
	}

	// The lines: three-sided, from the skirt's seams down to the confluence, and over the vent.
	FSection& Lines = Sections[2];
	auto AddLine = [&Lines](const FVector& From, const FVector& To) {
		const FVector Along = (To - From).GetSafeNormal();
		FVector X, Y;
		Along.FindBestAxisVectors(X, Y);
		const int32 First = Lines.Vertices.Num();
		for (int32 End = 0; End < 2; ++End)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const double Angle = UE_DOUBLE_TWO_PI * Corner / 3.0;
				const FVector Out = FMath::Cos(Angle) * X + FMath::Sin(Angle) * Y;
				Lines.Vertices.Add((End == 0 ? From : To) + Out * (LineThickness * 100.0));
				Lines.Normals.Add(Out);
				Lines.UVs.Add(FVector2D(Corner, End));
				Lines.Colors.Add(FColor(255, 0, 100));
			}
		}
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const int32 A = First + Corner, B = First + (Corner + 1) % 3;
			// Both ways round: too thin for it to matter which is the outside.
			Lines.Triangles.Append({A, B, A + 3, A + 3, B, B + 3, A, A + 3, B, A + 3, B + 3, B});
		}
	};
	for (int32 Line = 0; Line < Gores; ++Line)
	{
		AddLine(Point(1.0, Line, false), FVector::ZeroVector);
		if (Line < Gores / 2)
		{
			AddLine(Point(0.0, Line, false), Point(0.0, Line + Gores / 2, false));
		}
	}

	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FSection& Section = Sections[Index];
		const FProcMeshSection* Old = Mesh.GetProcMeshSection(Index);
		if (Old && Old->ProcVertexBuffer.Num() == Section.Vertices.Num())
		{
			Mesh.UpdateMeshSection(Index, Section.Vertices, Section.Normals, Section.UVs, Section.Colors, TArray<FProcMeshTangent>());
		}
		else
		{
			Mesh.CreateMeshSection(Index, Section.Vertices, Section.Triangles, Section.Normals, Section.UVs, Section.Colors, TArray<FProcMeshTangent>(), false);
		}
	}
}
