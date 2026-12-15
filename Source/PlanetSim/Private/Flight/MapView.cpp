#include "Flight/MapView.h"

#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#include "Flight/GameSettings.h"
#include "Flight/KeyBindings.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace MapViewPrivate
{
	constexpr double MaxDistance = 1.2e11;  // m: out past Mars's orbit
	constexpr double ZoomStep = 1.25;
}

AMapView::AMapView()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	RootComponent = Camera;
	Camera->SetFieldOfView(60.0f);
	PlanetSim::ApplyCameraLook(Camera->PostProcessSettings);
	Camera->PostProcessSettings.MotionBlurAmount = 0.0f;  // orbits sweep past too fast
}

void AMapView::SetDirector(AUniverseDirector* InDirector)
{
	Director = InDirector;
	if (InDirector && InDirector->GetPostPhysicsComponent())
	{
		AddTickPrerequisiteComponent(InDirector->GetPostPhysicsComponent());
	}
}

void AMapView::OnMapOpened()
{
	FocusVessel();
	PlaceCamera();
}

void AMapView::FocusVessel()
{
	bFocusVessel = true;
	if (AUniverseDirector* D = Director.Get())
	{
		const double Radius = D->GetActiveVesselState().position.Length();
		DistanceMeters = FMath::Clamp(Radius * 3.5, MinDistance(), MapViewPrivate::MaxDistance);
	}
}

void AMapView::FocusBody(astro::BodyId Body)
{
	bFocusVessel = false;
	FocusedBody = Body;
	DistanceMeters = FMath::Clamp(astro::GetBody(Body).meanRadius * 5.0, MinDistance(), MapViewPrivate::MaxDistance);
}

void AMapView::CycleFocus()
{
	if (bFocusVessel)
	{
		FocusBody(astro::BodyId::Earth);
	}
	else if (FocusedBody == astro::BodyId::Earth)
	{
		FocusBody(astro::BodyId::Moon);
	}
	else if (FocusedBody == astro::BodyId::Moon)
	{
		FocusBody(astro::BodyId::Mars);
	}
	else
	{
		FocusVessel();
	}
}

FString AMapView::GetFocusName() const
{
	if (!bFocusVessel)
	{
		return PlanetSim::BodyName(FocusedBody);
	}
	const AUniverseDirector* D = Director.Get();
	const AVessel* Vessel = D ? D->GetActiveVesselActor() : nullptr;
	return Vessel ? Vessel->GetVesselName() : FString();
}

astro::Vec3d AMapView::GetFocusBci() const
{
	const AUniverseDirector* D = Director.Get();
	if (!D)
	{
		return astro::Vec3d();
	}
	if (bFocusVessel)
	{
		return D->GetActiveVesselState().position;
	}
	return astro::BodyStateRelativeTo(FocusedBody, D->GetReferenceBody(), D->GetUniversalTime()).position;
}

double AMapView::MinDistance() const
{
	return bFocusVessel ? 20.0e3 : astro::GetBody(FocusedBody).meanRadius * 1.3;
}

void AMapView::Zoom(double Factor)
{
	DistanceMeters = FMath::Clamp(DistanceMeters * Factor, MinDistance(), MapViewPrivate::MaxDistance);
}

void AMapView::Rotate(double DeltaYawDeg, double DeltaPitchDeg)
{
	YawDeg = FMath::Fmod(YawDeg + DeltaYawDeg, 360.0);
	PitchDeg = FMath::Clamp(PitchDeg + DeltaPitchDeg, -89.0, 89.0);
}

void AMapView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AUniverseDirector* D = Director.Get();
	if (!D || !D->IsMapActive())
	{
		return;
	}
	HandleInput();
	PlaceCamera();
}

void AMapView::HandleInput()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC)
	{
		return;
	}
	if (PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		float MouseX = 0.0f, MouseY = 0.0f;
		PC->GetInputMouseDelta(MouseX, MouseY);
		const FPlanetSimSettings& Settings = PlanetSimSettings::Get();
		Rotate(MouseX * 3.0 * Settings.MouseSpeed, MouseY * (Settings.bInvertMouse ? 3.0 : -3.0) * Settings.MouseSpeed);
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		Zoom(1.0 / MapViewPrivate::ZoomStep);
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		Zoom(MapViewPrivate::ZoomStep);
	}
	if (PlanetSimKeys::Pressed(PC, EPlanetSimKey::MapFocus))
	{
		CycleFocus();
	}
}

void AMapView::PlaceCamera()
{
	const AUniverseDirector* D = Director.Get();
	if (!D)
	{
		return;
	}
	// Orbit the focus in BCI axes with the reference body's pole as "up".
	const astro::Vec3d Up = astro::BodySpinAxis(bFocusVessel ? D->GetReferenceBody() : FocusedBody);
	astro::Vec3d Forward = astro::Vec3d(1.0, 0.0, 0.0) - Up * astro::Dot(astro::Vec3d(1.0, 0.0, 0.0), Up);
	Forward = Forward.Normalized();
	const astro::Vec3d Right = astro::Cross(Up, Forward);
	const double Yaw = FMath::DegreesToRadians(YawDeg);
	const double Pitch = FMath::DegreesToRadians(PitchDeg);
	const astro::Vec3d Offset = (Forward * (FMath::Cos(Yaw) * FMath::Cos(Pitch)) + Right * (FMath::Sin(Yaw) * FMath::Cos(Pitch)) + Up * FMath::Sin(Pitch)) * DistanceMeters;

	const astro::Vec3d Focus = GetFocusBci();
	const FVector FocusWorld = D->BciToWorld(Focus);
	const FVector CameraWorld = D->BciToWorld(Focus + Offset);
	const FVector UpWorld = D->BciDirectionToWorld(Up);
	SetActorLocationAndRotation(CameraWorld, FRotationMatrix::MakeFromXZ(FocusWorld - CameraWorld, UpWorld).Rotator());
}
