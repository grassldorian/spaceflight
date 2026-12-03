#include "Flight/OrbitCameraComponent.h"

#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

UOrbitCameraComponent::UOrbitCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetUsingAbsoluteLocation(true);
	SetUsingAbsoluteRotation(true);
	PlanetSim::ApplyCameraLook(PostProcessSettings);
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
	if (Director.IsValid())
	{
		PostProcessSettings.AutoExposureMinBrightness = PlanetSim::DarkestExposure(Director->GetSpaceSunlight());
		PostProcessSettings.WhiteTemp = PlanetSim::WhiteBalance(Director->GetAirSunlight());
	}
	// Centre on the vessel's centre of mass: a tall rocket's origin is its capsule at the top.
	const AVessel* Vessel = Cast<AVessel>(GetOwner());
	FVector TargetLocation = Vessel ? Vessel->GetCenterOfMassWorld() : Target->GetComponentLocation();
	if (Vessel && FocusOffsetMeters != 0.0f)
	{
		TargetLocation += Vessel->GetNoseDirection() * (FocusOffsetMeters * PlanetSim::UnrealUnitsPerMeter);
	}
	const FVector Up = Director.IsValid() ? Director->GetLocalUp(TargetLocation) : FVector::UpVector;

	// Horizontal reference: world X projected onto the local horizon (or world Y near the poles of that axis).
	FVector Reference = FMath::Abs(FVector::DotProduct(FVector::ForwardVector, Up)) < 0.95 ? FVector::ForwardVector : FVector::RightVector;
	const FVector Forward = (Reference - Up * FVector::DotProduct(Reference, Up)).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(Up, Forward);

	const double Yaw = FMath::DegreesToRadians(YawDeg);
	const double Pitch = FMath::DegreesToRadians(PitchDeg);
	const FVector Horizontal = Forward * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw);
	const FVector Offset = (Horizontal * FMath::Cos(Pitch) + Up * FMath::Sin(Pitch)) * (DistanceMeters * PlanetSim::UnrealUnitsPerMeter);
	FVector CameraLocation = TargetLocation + Offset;
	// Keep out of the ground: on a slope a low camera would sit inside the hillside and see
	// the terrain from below.
	if (Director.IsValid())
	{
		constexpr double Clearance = 2.0;  // m
		const double Height = Director->GetHeightAboveGround(CameraLocation);
		if (Height < Clearance)
		{
			CameraLocation += Up * ((Clearance - Height) * PlanetSim::UnrealUnitsPerMeter);
		}
	}
	FRotator Rotation = FRotationMatrix::MakeFromXZ(TargetLocation - CameraLocation, Up).Rotator();
	if (ShakeAmount > 0.001f)
	{
		// Layered sines at unrelated frequencies read as random buffeting.
		const double T = GetWorld()->GetRealTimeSeconds();
		const double Degrees = 0.6 * ShakeAmount;
		Rotation.Pitch += Degrees * (FMath::Sin(T * 23.1) + 0.6 * FMath::Sin(T * 47.3 + 1.7) + 0.3 * FMath::Sin(T * 91.7 + 0.4));
		Rotation.Yaw += Degrees * (FMath::Sin(T * 19.7 + 2.9) + 0.6 * FMath::Sin(T * 53.9 + 0.8) + 0.3 * FMath::Sin(T * 83.3 + 2.2));
	}
	SetWorldLocationAndRotation(CameraLocation, Rotation);
}
