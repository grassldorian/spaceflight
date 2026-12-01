#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "LaunchPadActor.generated.h"

class UStaticMeshComponent;

// A flat concrete pad fixed to a body's surface at a latitude/longitude.
// AUniverseDirector places it every frame from its body-fixed pose.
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
	static constexpr double TopHeight = 2.0;
	static constexpr double Size = 30.0;

private:
	UPROPERTY(VisibleAnywhere, Category = "Pad")
	TObjectPtr<UStaticMeshComponent> Mesh;

	astro::BodyId Body = astro::BodyId::Earth;
	astro::Vec3d BodyFixedPosition;
	astro::Mat3d BodyFixedAxes;
};
