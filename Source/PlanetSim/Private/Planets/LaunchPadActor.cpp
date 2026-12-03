#include "Planets/LaunchPadActor.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "UObject/ConstructorHelpers.h"

#include "Astro/ReferenceFrame.h"

ALaunchPadActor::ALaunchPadActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Mesh->SetStaticMesh(CubeMesh.Object);
	}
	// The engine cube is 100 cm on a side and centred on its pivot.
	Mesh->SetRelativeScale3D(FVector(Size, Size, TopHeight));
	Mesh->SetVisibility(false);
	Mesh->SetCastShadow(false);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Mesh->SetSimulatePhysics(false);
	RootComponent = Mesh;

	// The mound's two halves, either side of the trench.
	for (const double Side : {-1.0, 1.0})
	{
		UBoxComponent* Half = CreateDefaultSubobject<UBoxComponent>(Side < 0.0 ? TEXT("MoundWest") : TEXT("MoundEast"));
		Half->SetupAttachment(Mesh);
		Half->SetUsingAbsoluteScale(true);
		Half->SetBoxExtent(FVector(0.5 * (MoundEast - TrenchHalf), MoundNorth, 0.5 * MoundHeight) * 100.0);
		// Relative to the scaled cube: metres over its size.
		Half->SetRelativeLocation(FVector(Side * 0.5 * (MoundEast + TrenchHalf) / Size, 0.0, 0.5 * (MoundHeight - TopHeight) / TopHeight) * 100.0);
		Half->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	}
}

void ALaunchPadActor::Setup(astro::BodyId InBody, double LatitudeRad, double LongitudeRad)
{
	Body = InBody;
	const double Radius = astro::GetBody(Body).meanRadius;
	// The pad's bottom sits on the mean-radius sphere; its centre is half its height up.
	BodyFixedPosition = astro::LatLonAltToBodyFixed(LatitudeRad, LongitudeRad, 0.5 * TopHeight, Radius);
	BodyFixedAxes = astro::EastNorthUp(LatitudeRad, LongitudeRad);
}
