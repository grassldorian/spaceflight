#include "Planets/LaunchPadActor.h"

#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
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
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Mesh->SetSimulatePhysics(false);
	RootComponent = Mesh;
}

void ALaunchPadActor::Setup(astro::BodyId InBody, double LatitudeRad, double LongitudeRad)
{
	Body = InBody;
	const double Radius = astro::GetBody(Body).meanRadius;
	// The pad's bottom sits on the mean-radius sphere; its centre is half its height up.
	BodyFixedPosition = astro::LatLonAltToBodyFixed(LatitudeRad, LongitudeRad, 0.5 * TopHeight, Radius);
	BodyFixedAxes = astro::EastNorthUp(LatitudeRad, LongitudeRad);

	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* Concrete = UMaterialInstanceDynamic::Create(Base, this);
		Concrete->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 0.35f, 0.33f));
		Mesh->SetMaterial(0, Concrete);
	}
}
