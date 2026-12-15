#include "Planets/SkyActor.h"

#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

#include "Astro/Constants.h"
#include "FX/FxMath.h"
#include "PlanetSim.h"
#include "Universe/AstroConversions.h"

namespace SkyPrivate
{
	TAutoConsoleVariable<int32> CVarSunSprite(TEXT("ps.SunSprite"), 1, TEXT("Draw our own disc for the Sun (0: only the sky atmosphere's)."), ECVF_Default);

	TAutoConsoleVariable<float> CVarSunGlare(TEXT("ps.SunGlare"), 1.0f, TEXT("Strength of the Sun's glare and starburst (0: off)."), ECVF_Default);

	constexpr int32 MilkyWaySection = 3;           // after the stars, the planets and the glare
	constexpr int32 CoronaSection = 4;
	constexpr double CoronaSize = 12.0;            // solar radii from the middle to the edge of its square
	constexpr double GlareAngularSize = 0.85;      // rad across (the pattern fades out well inside)
	constexpr float StarIntensity = 6.0f;
	TAutoConsoleVariable<float> CVarMilkyWay(TEXT("ps.MilkyWay"), 0.2f, TEXT("Brightness of the Milky Way (0: off)."), ECVF_Default);
	constexpr double ObliquityJ2000 = 23.4392911;  // deg
	// Magnitudes count in AU of this universe: everything is 1/5 as far and 1/5 as big, so the
	// planets look as bright as in the real sky.
	constexpr double AstronomicalUnit = astro::kAU;  // m
	constexpr double BaseAngularSize = 0.0022;  // rad: about two pixels across at 1080p

	FLinearColor StarColor(double BMinusV)
	{
		// Ballesteros (2012): colour index to temperature, then a soft black-body tint.
		const double T = 4600.0 * (1.0 / (0.92 * BMinusV + 1.7) + 1.0 / (0.92 * BMinusV + 0.62));
		return FMath::Lerp(PlanetSimFx::BlackBodyColor(T), FLinearColor::White, 0.35f);
	}

	FLinearColor PlanetColor(astro::BodyId Body)
	{
		switch (Body)
		{
		case astro::BodyId::Mercury: return FLinearColor(0.95f, 0.88f, 0.8f);
		case astro::BodyId::Venus: return FLinearColor(1.0f, 0.97f, 0.88f);
		case astro::BodyId::Mars: return FLinearColor(1.0f, 0.5f, 0.3f);
		case astro::BodyId::Jupiter: return FLinearColor(1.0f, 0.93f, 0.8f);
		case astro::BodyId::Saturn: return FLinearColor(1.0f, 0.9f, 0.68f);
		case astro::BodyId::Uranus: return FLinearColor(0.72f, 0.92f, 1.0f);
		case astro::BodyId::Neptune: return FLinearColor(0.6f, 0.72f, 1.0f);
		default: return FLinearColor::White;
		}
	}
}

ASkyActor::ASkyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetMobility(EComponentMobility::Movable);
	RootComponent = Mesh;
}

astro::Vec3d ASkyActor::EquatorialToEcliptic(double RightAscensionDeg, double DeclinationDeg)
{
	const double Ra = FMath::DegreesToRadians(RightAscensionDeg);
	const double Dec = FMath::DegreesToRadians(DeclinationDeg);
	const astro::Vec3d Equatorial(FMath::Cos(Dec) * FMath::Cos(Ra), FMath::Cos(Dec) * FMath::Sin(Ra), FMath::Sin(Dec));
	// The ecliptic is the equator tilted by the obliquity about the vernal equinox (x).
	return astro::Mat3d::RotationX(-FMath::DegreesToRadians(SkyPrivate::ObliquityJ2000)) * Equatorial;
}

double ASkyActor::PointBrightness(double Magnitude)
{
	// 10^(-0.4 m) is the physical flux; the eye (and a camera with bloom) compresses it.
	return FMath::Pow(10.0, -0.4 * 0.6 * Magnitude);
}

double ASkyActor::PlanetMagnitude(astro::BodyId Body, double R, double Delta, double A)
{
	// Mallama & Hilton (2018), main terms.
	const double Distance = 5.0 * FMath::LogX(10.0, FMath::Max(R * Delta, 1e-9));
	switch (Body)
	{
	case astro::BodyId::Mercury: return -0.613 + Distance + 6.328e-2 * A - 1.6336e-3 * A * A + 3.3644e-5 * A * A * A - 3.4265e-7 * A * A * A * A;
	case astro::BodyId::Venus: return -4.384 + Distance - 1.044e-3 * A + 3.687e-4 * A * A - 2.814e-6 * A * A * A + 8.938e-9 * A * A * A * A;
	case astro::BodyId::Mars: return -1.601 + Distance + 2.267e-2 * A - 1.302e-4 * A * A;
	case astro::BodyId::Jupiter: return -9.395 + Distance - 3.7e-4 * A + 6.16e-4 * A * A;
	case astro::BodyId::Saturn: return -8.914 + Distance + 2.446e-4 * A + 2.672e-4 * A * A;
	case astro::BodyId::Uranus: return -7.110 + Distance + 6.587e-3 * A + 1.045e-4 * A * A;
	case astro::BodyId::Neptune: return -7.00 + Distance + 7.944e-3 * A;
	case astro::BodyId::Earth: return -3.99 + Distance + 1.0e-2 * A;
	case astro::BodyId::Moon: return 0.28 + Distance + 2.6e-2 * A + 4.0e-9 * A * A * A * A;
	default: return 30.0;
	}
}

void ASkyActor::AddPoint(TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector2D>& Uv0, TArray<FVector2D>& Uv1,
	TArray<FLinearColor>& Colors, const astro::Vec3d& Direction, double AngularSize, double Brightness, const FLinearColor& Color) const
{
	const astro::Vec3d Helper = FMath::Abs(Direction.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0);
	const astro::Vec3d A = astro::Cross(Direction, Helper).Normalized();
	const astro::Vec3d B = astro::Cross(Direction, A);
	const astro::Vec3d Centre = Direction * SkyDistance;
	const double Half = 0.5 * AngularSize * SkyDistance;
	const int32 First = Vertices.Num();
	const astro::Vec3d Corners[4] = {Centre - A * Half - B * Half, Centre + A * Half - B * Half, Centre + A * Half + B * Half, Centre - A * Half + B * Half};
	const FVector2D Uvs[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		Vertices.Add(PlanetSim::ToUnreal(Corners[Corner]));
		Uv0.Add(Uvs[Corner]);
		Uv1.Add(FVector2D(Brightness, 0.0));
		Colors.Add(Color);
	}
	Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3});
}

void ASkyActor::Setup()
{
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Sky.M_Sky"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetScalarParameterValue(TEXT("Intensity"), SkyPrivate::StarIntensity);
	}
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_SunGlare.M_SunGlare"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		GlareMaterial = UMaterialInstanceDynamic::Create(Base, this);
	}
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_Corona.M_Corona"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		CoronaMaterial = UMaterialInstanceDynamic::Create(Base, this);
		CoronaMaterial->SetScalarParameterValue(TEXT("Size"), static_cast<float>(SkyPrivate::CoronaSize));
	}
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_MilkyWay.M_MilkyWay"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		MilkyWayMaterial = UMaterialInstanceDynamic::Create(Base, this);
		// A sphere round the stars. (Its material looks by direction: a coarse one will do.)
		constexpr int32 Rings = 16, Segments = 32;
		const double Radius = 1.05 * SkyDistance * PlanetSim::UnrealUnitsPerMeter;
		TArray<FVector> Corners;
		TArray<int32> Faces;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const double Polar = UE_DOUBLE_PI * Ring / Rings;
			for (int32 Segment = 0; Segment <= Segments; ++Segment)
			{
				const double Angle = UE_DOUBLE_TWO_PI * Segment / Segments;
				Corners.Add(Radius * FVector(FMath::Sin(Polar) * FMath::Cos(Angle), FMath::Sin(Polar) * FMath::Sin(Angle), FMath::Cos(Polar)));
				if (Ring < Rings && Segment < Segments)
				{
					const int32 P = Ring * (Segments + 1) + Segment;
					Faces.Append({P, P + 1, P + Segments + 2, P, P + Segments + 2, P + Segments + 1});
				}
			}
		}
		Mesh->CreateMeshSection_LinearColor(SkyPrivate::MilkyWaySection, Corners, Faces, TArray<FVector>(), TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(SkyPrivate::MilkyWaySection, MilkyWayMaterial);
	}
	TArray<FString> Lines;
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Stars"), TEXT("bsc5.csv")));
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("No star catalogue at %s"), *Path);
	}
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> Uv0, Uv1;
	TArray<FLinearColor> Colors;
	StarCount = 0;
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("#")) || Line.IsEmpty())
		{
			continue;
		}
		TArray<FString> Fields;
		Line.ParseIntoArray(Fields, TEXT(","));
		if (Fields.Num() < 5)
		{
			continue;
		}
		const double Ra = FCString::Atod(*Fields[1]);
		const double Dec = FCString::Atod(*Fields[2]);
		const double Magnitude = FCString::Atod(*Fields[3]);
		const double BMinusV = FCString::Atod(*Fields[4]);
		const double Size = SkyPrivate::BaseAngularSize * (1.0 + 0.2 * FMath::Max(0.0, 2.5 - Magnitude));
		AddPoint(Vertices, Triangles, Uv0, Uv1, Colors, EquatorialToEcliptic(Ra, Dec), Size, PointBrightness(Magnitude), SkyPrivate::StarColor(BMinusV));
		++StarCount;
	}
	if (StarCount > 0)
	{
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, TArray<FVector>(), Uv0, Uv1, TArray<FVector2D>(), TArray<FVector2D>(), Colors,
			TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(0, Material);
	}
	UE_LOG(LogPlanetSim, Log, TEXT("Sky: %d stars"), StarCount);
}

const ASkyActor::FPlanetPoint* ASkyActor::FindPlanet(astro::BodyId Body) const
{
	return Planets.FindByPredicate([Body](const FPlanetPoint& Point) { return Point.Body == Body; });
}

void ASkyActor::UpdateSky(const FVector& CameraWorld, const FQuat& UniverseToWorld, double Ut, const astro::Vec3d& Observer,
	const TArray<astro::BodyId>& DrawnBodies)
{
	using namespace SkyPrivate;
	SetActorLocationAndRotation(CameraWorld, UniverseToWorld);

	Planets.Reset();
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> Uv0, Uv1;
	TArray<FLinearColor> Colors;
	for (int32 Index = 1; Index < astro::kBodyCount; ++Index)
	{
		const astro::BodyId Body = static_cast<astro::BodyId>(Index);
		const astro::Vec3d Position = astro::BodyStateRelativeTo(Body, astro::BodyId::Sun, Ut).position;
		const astro::Vec3d ToBody = Position - Observer;
		const double Delta = ToBody.Length();
		if (Delta < 1.0)
		{
			continue;
		}
		FPlanetPoint Point;
		Point.Body = Body;
		Point.Direction = ToBody / Delta;
		const double Phase = FMath::RadiansToDegrees(astro::AngleBetween(-Position, Observer - Position));
		Point.Magnitude = PlanetMagnitude(Body, Position.Length() / AstronomicalUnit, Delta / AstronomicalUnit, Phase);
		// A point while the body is smaller than the point itself (its 3D sphere, if
		// it has one, is then below a pixel); a disc once it is bigger.
		const double AngularRadius = astro::GetBody(Body).meanRadius / Delta;
		Point.bShown = AngularRadius < (DrawnBodies.Contains(Body) ? 0.5 : 1.0) * BaseAngularSize;
		if (Point.bShown)
		{
			// Planets read as steady, slightly larger points than stars of the same magnitude.
			const double Size = BaseAngularSize * (1.8 + 0.4 * FMath::Clamp(2.5 - Point.Magnitude, 0.0, 6.0));
			AddPoint(Vertices, Triangles, Uv0, Uv1, Colors, Point.Direction, Size, 2.5 * PointBrightness(Point.Magnitude), PlanetColor(Body));
		}
		Planets.Add(Point);
	}
	// The Sun's disc at its true size (at least a few pixels), far brighter than
	// anything else so the camera's bloom and lens flares make its glare. Planets
	// in front hide it, so it rises from behind a limb at orbital sunrise. Where there is an
	// atmosphere the engine draws the disc instead: darker at the limb, reddened by the air
	// and behind the clouds, through which this additive sprite would shine.
	const double SunDistance = Observer.Length();
	if (SunDistance > 1.0 && !bAtmosphereDrawsSun && CVarSunSprite.GetValueOnGameThread() != 0)
	{
		const double SunRadius = astro::GetBody(astro::BodyId::Sun).meanRadius / SunDistance;
		const double Size = FMath::Max(2.6 * SunRadius, 2.5 * BaseAngularSize);
		// Keep the disc's total light steady when it is drawn larger than its true size.
		const double Brightness = 900.0 * FMath::Min(1.0, FMath::Square(2.6 * SunRadius / Size));
		AddPoint(Vertices, Triangles, Uv0, Uv1, Colors, -Observer / SunDistance, Size, Brightness, FLinearColor(1.0f, 0.96f, 0.9f));
	}
	if (Vertices.Num() > 0)
	{
		Mesh->CreateMeshSection_LinearColor(1, Vertices, Triangles, TArray<FVector>(), Uv0, Uv1, TArray<FVector2D>(), TArray<FVector2D>(), Colors,
			TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(1, Material);
	}
	else if (Mesh->GetNumSections() > 1)
	{
		Mesh->ClearMeshSection(1);
	}
	if (Material)
	{
		Material->SetScalarParameterValue(TEXT("Intensity"), StarIntensity * StarVisibility);
	}
	if (MilkyWayMaterial)
	{
		const float Bright = CVarMilkyWay.GetValueOnGameThread() * StarVisibility * (1.0f - HorizonGlow);
		MilkyWayMaterial->SetScalarParameterValue(TEXT("Intensity"), Bright);
		const FVector Up = UniverseToWorld.UnrotateVector(HorizonUp);
		MilkyWayMaterial->SetVectorParameterValue(TEXT("Glow"), FLinearColor(static_cast<float>(Up.X), static_cast<float>(Up.Y), static_cast<float>(Up.Z), 0.0f));
		MilkyWayMaterial->SetScalarParameterValue(TEXT("GlowAmount"), HorizonGlow);
		Mesh->SetMeshSectionVisible(MilkyWaySection, Bright > 1e-4f || HorizonGlow > 1e-3f);
	}

	if (CoronaMaterial && Corona > 0.002f && SunDistance > 1.0)
	{
		TArray<FVector> CoronaVertices;
		TArray<int32> CoronaTriangles;
		TArray<FVector2D> CoronaUv0, CoronaUv1;
		TArray<FLinearColor> CoronaColors;
		const double SunRadius = astro::GetBody(astro::BodyId::Sun).meanRadius / SunDistance;
		AddPoint(CoronaVertices, CoronaTriangles, CoronaUv0, CoronaUv1, CoronaColors, -Observer / SunDistance, 2.0 * CoronaSize * SunRadius, Corona, FLinearColor::White);
		Mesh->CreateMeshSection_LinearColor(CoronaSection, CoronaVertices, CoronaTriangles, TArray<FVector>(), CoronaUv0, CoronaUv1, TArray<FVector2D>(),
			TArray<FVector2D>(), CoronaColors, TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(CoronaSection, CoronaMaterial);
	}
	else if (Mesh->GetNumSections() > CoronaSection)
	{
		Mesh->ClearMeshSection(CoronaSection);
	}

	// The glare: the lens's diffraction starburst (Tools/Content/make_glare.py) around the Sun.
	const double Glare = SunGlare * CVarSunGlare.GetValueOnGameThread();
	if (GlareMaterial && SunDistance > 1.0 && Glare > 0.002)
	{
		TArray<FVector> GlareVertices;
		TArray<int32> GlareTriangles;
		TArray<FVector2D> GlareUv0, GlareUv1;
		TArray<FLinearColor> GlareColors;
		AddPoint(GlareVertices, GlareTriangles, GlareUv0, GlareUv1, GlareColors, -Observer / SunDistance, GlareAngularSize, Glare, SunGlareColor);
		Mesh->CreateMeshSection_LinearColor(2, GlareVertices, GlareTriangles, TArray<FVector>(), GlareUv0, GlareUv1, TArray<FVector2D>(),
			TArray<FVector2D>(), GlareColors, TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(2, GlareMaterial);
	}
	else if (Mesh->GetNumSections() > 2)
	{
		Mesh->ClearMeshSection(2);
	}
}
