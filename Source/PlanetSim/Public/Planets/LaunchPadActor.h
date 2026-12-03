#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "LaunchPadActor.generated.h"

class UStaticMeshComponent;

// What stands in the vessel's way at the launch site: the launch table's top and the mound round its
// trench, as plain boxes nobody sees (ASiteActor is what is drawn). AUniverseDirector places it every
// frame from its body-fixed pose.
UCLASS()
class PLANETSIM_API ALaunchPadActor : public AActor
{
	GENERATED_BODY()

public:
	ALaunchPadActor();

	void Setup(astro::BodyId InBody, double LatitudeRad, double LongitudeRad);

	astro::BodyId GetBody() const { return Body; }
	// Body-fixed position of the pad centre, m.
	const astro::Vec3d& GetBodyFixedPosition() const { return BodyFixedPosition; }
	// Pad axes (columns: east, north, up) in body-fixed coordinates.
	const astro::Mat3d& GetBodyFixedAxes() const { return BodyFixedAxes; }
	// Height of the pad's top surface above the body's mean radius, m.
	static constexpr double TopHeight = 14.0;
	static constexpr double Size = 24.0;
	// The mound's top, and how far it reaches east and north (the same numbers as in launch_site.py).
	static constexpr double MoundHeight = 12.0;
	static constexpr double MoundEast = 52.0;
	static constexpr double MoundNorth = 45.0;
	static constexpr double TrenchHalf = 8.0;

private:
	UPROPERTY(VisibleAnywhere, Category = "Pad")
	TObjectPtr<UStaticMeshComponent> Mesh;

	astro::BodyId Body = astro::BodyId::Earth;
	astro::Vec3d BodyFixedPosition;
	astro::Mat3d BodyFixedAxes;
};
