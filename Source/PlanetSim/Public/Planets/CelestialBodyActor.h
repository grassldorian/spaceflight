#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "CelestialBodyActor.generated.h"

class UProceduralMeshComponent;

// Phase 1 planet: a smooth cube-sphere at the body's mean radius with a flat
// colour. Replaced by quadtree terrain in Phase 7. AUniverseDirector moves and
// rotates it every frame from the ephemeris.
UCLASS()
class PLANETSIM_API ACelestialBodyActor : public AActor
{
	GENERATED_BODY()

public:
	ACelestialBodyActor();

	// Builds the mesh. Resolution = quads per cube-face edge (even). The body-fixed
	// direction FaceCentre gets an exact vertex, so the surface is exact there
	// (used for the launch site); elsewhere flat facets sag up to
	// R * (pi/2 / Resolution)^2 / 8 below the true sphere.
	void Setup(astro::BodyId InBody, int32 Resolution, const astro::Vec3d& FaceCentre, const FLinearColor& Color);

	astro::BodyId GetBody() const { return Body; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Planet")
	TObjectPtr<UProceduralMeshComponent> Mesh;

	astro::BodyId Body = astro::BodyId::Earth;
};
