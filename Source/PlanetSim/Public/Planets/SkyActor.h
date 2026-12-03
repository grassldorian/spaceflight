#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "SkyActor.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;

// The night sky: the Yale Bright Star Catalog (Data/Stars/bsc5.csv) and the
// planets as points of light at their ephemeris directions, with brightness from
// their apparent magnitudes and colour from B-V. Drawn as small additive quads on
// a sphere far beyond every body that is drawn in 3D, centred on the camera each
// frame, so planets and moons hide the stars behind them. Behind those the Milky Way. Daylight and a sunlit
// planet in view hide them through auto exposure.
UCLASS()
class PLANETSIM_API ASkyActor : public AActor
{
	GENERATED_BODY()

public:
	ASkyActor();

	void Setup();

	// UniverseToWorld rotates universe (ecliptic J2000) axes into world axes.
	// Observer is the camera's heliocentric position, m. Bodies drawn in 3D get a point
	// only while they are well below a pixel.
	void UpdateSky(const FVector& CameraWorld, const FQuat& UniverseToWorld, double Ut, const astro::Vec3d& ObserverHeliocentric,
		const TArray<astro::BodyId>& DrawnBodies);

	// What the director knows about the view towards the Sun, set before UpdateSky.
	bool bAtmosphereDrawsSun = false;                // the sky atmosphere draws the disc itself
	float StarVisibility = 1.0f;                     // 0 in a daylight sky, 1 at night and in space
	float SunGlare = 1.0f;                           // how much of the disc is in view, dimmed by air and cloud
	FLinearColor SunGlareColor = FLinearColor::White;
	float HorizonGlow = 0.0f;                        // 1 in a total eclipse: a sunset all round
	FVector HorizonUp = FVector::UpVector;           // world
	float Corona = 0.0f;                             // 1 while a planet or moon hides the whole disc

	struct FPlanetPoint
	{
		astro::BodyId Body = astro::BodyId::Mars;
		astro::Vec3d Direction;  // unit, universe axes
		double Magnitude = 0.0;  // apparent visual magnitude
		bool bShown = false;
	};

	int32 GetStarCount() const { return StarCount; }
	const TArray<FPlanetPoint>& GetPlanetPoints() const { return Planets; }
	const FPlanetPoint* FindPlanet(astro::BodyId Body) const;

	// Apparent magnitude of a planet: Sun distance and observer distance in AU, phase angle in degrees.
	static double PlanetMagnitude(astro::BodyId Body, double SunDistanceAu, double ObserverDistanceAu, double PhaseDeg);
	// Relative brightness drawn for a magnitude (compressed, like the eye).
	static double PointBrightness(double Magnitude);
	// Equatorial J2000 (right ascension, declination in degrees) to ecliptic J2000 unit vector.
	static astro::Vec3d EquatorialToEcliptic(double RightAscensionDeg, double DeclinationDeg);

	static constexpr double SkyDistance = 4.0e9;  // m

private:
	void AddPoint(TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector2D>& Uv0, TArray<FVector2D>& Uv1, TArray<FLinearColor>& Colors,
		const astro::Vec3d& Direction, double AngularSize, double Brightness, const FLinearColor& Color) const;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GlareMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> MilkyWayMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CoronaMaterial;

	int32 StarCount = 0;
	TArray<FPlanetPoint> Planets;
};
