#include "Planets/SkyActor.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

#include "FX/FxMath.h"
#include "PlanetSim.h"
#include "Universe/AstroConversions.h"

namespace SkyPrivate
{
	constexpr double ObliquityJ2000 = 23.4392911;  // deg
	constexpr double AstronomicalUnit = 1.495978707e11;  // m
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
		Material->SetScalarParameterValue(TEXT("Intensity"), 6.0f);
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
	// in front hide it, so it rises from behind a limb at orbital sunrise.
	const double SunDistance = Observer.Length();
	if (SunDistance > 1.0)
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
}
