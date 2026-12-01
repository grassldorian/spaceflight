#include "Flight/OrbitCameraComponent.h"

#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"

UOrbitCameraComponent::UOrbitCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetUsingAbsoluteLocation(true);
	SetUsingAbsoluteRotation(true);
}

void UOrbitCameraComponent::SetDirector(AUniverseDirector* InDirector)
{
	Director = InDirector;
	if (InDirector && InDirector->GetPostPhysicsComponent())
	{
		AddTickPrerequisiteComponent(InDirector->GetPostPhysicsComponent());
	}
}

void UOrbitCameraComponent::AddYawPitch(float DeltaYawDeg, float DeltaPitchDeg)
{
	YawDeg = FMath::Fmod(YawDeg + DeltaYawDeg, 360.0f);
	PitchDeg = FMath::Clamp(PitchDeg + DeltaPitchDeg, -85.0f, 85.0f);
}

void UOrbitCameraComponent::Zoom(float Factor)
{
	DistanceMeters = FMath::Clamp(DistanceMeters * Factor, 5.0f, 2.0e7f);
}

void UOrbitCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const USceneComponent* Target = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
	if (!Target)
	{
		return;
	}
	const FVector TargetLocation = Target->GetComponentLocation();
	const FVector Up = Director.IsValid() ? Director->GetLocalUp(TargetLocation) : FVector::UpVector;

	// Horizontal reference: world X projected onto the local horizon (or world Y near the poles of that axis).
	FVector Reference = FMath::Abs(FVector::DotProduct(FVector::ForwardVector, Up)) < 0.95 ? FVector::ForwardVector : FVector::RightVector;
	const FVector Forward = (Reference - Up * FVector::DotProduct(Reference, Up)).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(Up, Forward);

	const double Yaw = FMath::DegreesToRadians(YawDeg);
	const double Pitch = FMath::DegreesToRadians(PitchDeg);
	const FVector Horizontal = Forward * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw);
	const FVector Offset = (Horizontal * FMath::Cos(Pitch) + Up * FMath::Sin(Pitch)) * (DistanceMeters * PlanetSim::UnrealUnitsPerMeter);
	const FVector CameraLocation = TargetLocation + Offset;
	SetWorldLocationAndRotation(CameraLocation, FRotationMatrix::MakeFromXZ(TargetLocation - CameraLocation, Up).Rotator());
}
