#include "Flight/OrbitCameraComponent.h"

#include "ProceduralMeshComponent.h"

#include "Flight/GameSettings.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselAirplane.h"

namespace
{
	// For pictures and measurements in motion.
	TAutoConsoleVariable<float> CVarCameraSpin(TEXT("ps.CameraSpin"), 0.0f, TEXT("Swings the flight camera round the vessel (deg/s)."), ECVF_Cheat);
}

void FHeadMotion::Step(const FVector& Push, double Dt)
{
	// At rest the seat carries 1 g; what it pushes beyond that moves the head the other way: about 1 cm
	// down for each g more (5.5 cm at most), 2 cm aside or back for each g.
	const FVector Extra = Push - FVector(-9.80665, 0.0, 0.0);
	const FVector Wanted(FMath::Clamp(-0.00095 * Extra.X, -0.03, 0.055), FMath::Clamp(-0.0021 * Extra.Y, -0.04, 0.04), FMath::Clamp(-0.0017 * Extra.Z, -0.035, 0.035));
	// A neck: 2.6 times a second, and soft.
	constexpr double Omega = 2.0 * UE_DOUBLE_PI * 2.6, Damping = 0.38;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Dt * 240.0), 1, 64);
	const double H = Dt / Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		Speed += ((Wanted - Offset) * (Omega * Omega) - Speed * (2.0 * Damping * Omega)) * H;
		Offset += Speed * H;
	}
	// However hard it is shaken, the helmet stays in the cockpit.
	Offset = Offset.BoundToBox(FVector(-0.05, -0.06, -0.05), FVector(0.08, 0.06, 0.05));
}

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

void UOrbitCameraComponent::SetView(EFlightView To)
{
	View = To;
	Head.Reset();
	ChaseWay = FVector::ZeroVector;
	MouseLook = Look = FVector2D::ZeroVector;
}

void UOrbitCameraComponent::AddYawPitch(float DeltaYawDeg, float DeltaPitchDeg)
{
	if (View != EFlightView::Free)
	{
		MouseLook.X = FMath::Clamp(MouseLook.X + DeltaYawDeg, -170.0, 170.0);
		MouseLook.Y = FMath::Clamp(MouseLook.Y - DeltaPitchDeg, -70.0, 80.0);
		LookedAgo = 0.0f;
		return;
	}
	YawDeg = FMath::Fmod(YawDeg + DeltaYawDeg, 360.0f);
	PitchDeg = FMath::Clamp(PitchDeg + DeltaPitchDeg, -85.0f, 85.0f);
}

void UOrbitCameraComponent::Zoom(float Factor)
{
	if (View == EFlightView::Behind)
	{
		ChaseDistance = FMath::Clamp(ChaseDistance * Factor, 10.0f, 300.0f);
		return;
	}
	if (View == EFlightView::Cockpit)
	{
		CockpitZoom = FMath::Clamp(CockpitZoom * Factor, 0.4f, 1.15f);
		return;
	}
	DistanceMeters = FMath::Clamp(DistanceMeters * Factor, 5.0f, 2.0e7f);
}

void UOrbitCameraComponent::FollowPlane(const AVessel& Vessel, float DeltaTime)
{
	const FTransform& Hull = Vessel.GetHull()->GetComponentTransform();
	const FVector Nose = Vessel.GetNoseDirection(), Top = -Hull.GetUnitAxis(EAxis::X);
	// The mouse's look goes back ahead when it is let go; the hat's at once.
	LookedAgo += DeltaTime;
	if (LookedAgo > 1.5f)
	{
		MouseLook *= FMath::Exp(-3.0f * DeltaTime);
	}
	Look = FMath::Lerp(MouseLook + HatLook, Look, FMath::Exp(-10.0f * DeltaTime));
	auto Turned = [this](const FVector& Way, const FVector& Up) {
		const FQuat Yaw(Up, FMath::DegreesToRadians(Look.X));
		const FVector Side = Yaw.RotateVector(FVector::CrossProduct(Up, Way).GetSafeNormal());
		return FQuat(Side, -FMath::DegreesToRadians(Look.Y)) * Yaw;
	};
	const double Time = GetWorld()->GetRealTimeSeconds();
	const double Shaken = 0.5 * ShakeAmount * (View == EFlightView::Cockpit ? 0.35 : 1.0);
	const FRotator Buffet(Shaken * (FMath::Sin(Time * 23.1) + 0.6 * FMath::Sin(Time * 47.3 + 1.7)), Shaken * (FMath::Sin(Time * 19.7 + 2.9) + 0.6 * FMath::Sin(Time * 53.9 + 0.8)), 0.0);
	astro::Vec3d Eye;
	const FVesselAirplane& Plane = *Vessel.GetAirplane();
	if (View == EFlightView::Cockpit && Plane.GetEye(Vessel.GetModel(), Eye))
	{
		const FQuat Turn = Turned(Nose, Top);
		const FVector Ahead = Turn.RotateVector((Nose - Top * 0.07).GetSafeNormal());
		SetFieldOfView(FMath::Clamp(PlanetSimSettings::Get().FieldOfView * CockpitZoom, 30.0f, 110.0f));
		const double Motion = PlanetSimSettings::Get().CockpitMotion;
		FVector Moved = FVector::ZeroVector;  // m, craft space
		FRotator Jolt = FRotator::ZeroRotator;
		if (Motion > 0.0 && DeltaTime > 0.0f)
		{
			const vessel::AirplaneReadings& Now = Plane.GetReadings();
			const vessel::AirplaneState& State = Plane.GetState();
			const astro::Vec3d Push = Plane.GetLastStep().acceleration;
			// Over the runway's joints, a bump every slab.
			if (Now.wheelsDown > 0 && Now.speed > 1.0)
			{
				const double Before = Rolled;
				Rolled += Now.speed * DeltaTime;
				if (FMath::FloorToDouble(Rolled / 7.5) != FMath::FloorToDouble(Before / 7.5))
				{
					Head.Kick(FVector(FMath::Min(0.02 + 0.0012 * Now.speed, 0.11) * (0.7 + 0.3 * FMath::Sin(Rolled)), 0.0, 0.0));
				}
			}
			Head.Step(FVector(Push.x, Push.y, Push.z), DeltaTime);
			// Shaking, by what does it: the jet (much more with the afterburner), the wheels, the air.
			const double T = GetWorld()->GetTimeSeconds();
			const double Fast = FMath::Clamp(Now.equivalentSpeed / 250.0, 0.0, 1.5);
			const double Transonic = FMath::SmoothStep(0.86, 0.95, Now.mach) * (1.0 - FMath::SmoothStep(1.0, 1.08, Now.mach));
			double Gear = 0.0;
			for (const vessel::CraftPart& Part : Vessel.GetModel().GetCraft().parts)
			{
				Gear = FMath::Max(Gear, Part.legDeploy);
			}
			const double Rough = (Now.wheelsDown > 0 ? FMath::Clamp(Now.speed / 70.0, 0.0, 1.3) : 0.0);
			const double Air = 0.03 * Fast * Fast + 0.30 * Transonic + 1.0 * FMath::Clamp(1.6 * Now.stalled, 0.0, 1.0) * FMath::Clamp(Now.equivalentSpeed / 80.0, 0.0, 1.0) +
				0.16 * State.airBrake * FMath::Clamp(Now.equivalentSpeed / 160.0, 0.0, 1.0) + 0.10 * Gear * FMath::Clamp((Now.equivalentSpeed - 90.0) / 80.0, 0.0, 1.0);
			const double Engine = Now.thrust > 1.0 ? 0.010 + 0.012 * State.spool + 0.07 * State.reheat : 0.0;  // deg
			auto Noise = [T](double Rate, double Seed) { return FMath::PerlinNoise1D(static_cast<float>(FMath::Fmod(T * Rate + Seed, 4096.0))); };
			const double Degrees = (Air + Engine + 0.06 * Rough) * Motion;
			const double Meters = (0.0012 * Rough + 0.0009 * State.reheat + 0.004 * FMath::Min(Air, 1.0)) * Motion;
			Moved = Head.Offset * Motion + FVector(Noise(17.3, 3.3), Noise(19.1, 7.7), 0.5 * Noise(14.7, 5.5)) * Meters;
			// The head nods as it sinks, and leans as it is pushed aside.
			Jolt = FRotator(FMath::Clamp(Degrees * (Noise(11.3, 1.7) + 0.5 * Noise(29.1, 8.3)) - 25.0 * Head.Offset.X * Motion, -4.0, 4.0),
				FMath::Clamp(Degrees * (Noise(9.7, 4.1) + 0.5 * Noise(31.7, 2.9)), -3.0, 3.0),
				FMath::Clamp(0.4 * Degrees * Noise(13.9, 6.6) - 28.0 * Head.Offset.Y * Motion, -4.0, 4.0));
		}
		const astro::Vec3d At = Eye + astro::Vec3d(Moved.X, Moved.Y, Moved.Z);
		SetWorldLocationAndRotation(Hull.TransformPosition(PlanetSim::ToUnreal(At)), FRotationMatrix::MakeFromXZ(Ahead, Turn.RotateVector(Top)).ToQuat() * Jolt.Quaternion());
		return;
	}
	const FVector Middle = Vessel.GetCenterOfMassWorld();
	const FVector LocalUp = Director.IsValid() ? Director->GetLocalUp(Middle) : FVector::UpVector;
	// Between where the nose points and where it flies, a little late.
	FVector Wanted = Nose;
	if (Director.IsValid())
	{
		const FVector Air = Director->GetAtmosphereState(&Vessel).AirVelocityWorld;  // m/s
		Wanted = (Nose * 1.5 + Air.GetSafeNormal() * FMath::Clamp((Air.Size() - 20.0) / 40.0, 0.0, 1.0)).GetSafeNormal(UE_SMALL_NUMBER, Nose);
	}
	const bool bStart = ChaseWay.IsNearlyZero();
	ChaseWay = bStart ? Wanted : FMath::Lerp(Wanted, ChaseWay, FMath::Exp(-5.0 * DeltaTime)).GetSafeNormal(UE_SMALL_NUMBER, Wanted);
	// Upright, but over the top of a loop it stays with the plane until there is a horizon again.
	const FVector Level = LocalUp - ChaseWay * FVector::DotProduct(LocalUp, ChaseWay);
	const double Steep = Level.Size();
	ChaseUp = bStart ? (Steep > 0.05 ? Level : Top) : ChaseUp - ChaseWay * FVector::DotProduct(ChaseUp, ChaseWay);
	ChaseUp = ChaseUp.GetSafeNormal(UE_SMALL_NUMBER, Top);
	ChaseUp = FMath::Lerp(ChaseUp, Level.GetSafeNormal(UE_SMALL_NUMBER, ChaseUp), (1.0 - FMath::Exp(-5.0 * DeltaTime)) * FMath::Clamp((Steep - 0.12) / 0.3, 0.0, 1.0)).GetSafeNormal(UE_SMALL_NUMBER, Top);
	const FQuat Turn = Turned(ChaseWay, ChaseUp);
	const FVector Way = Turn.RotateVector(ChaseWay), Up = Turn.RotateVector(ChaseUp);
	const double Distance = ChaseDistance * PlanetSim::UnrealUnitsPerMeter;
	FVector Location = Middle - Way * Distance + Up * (0.20 * Distance);
	if (Director.IsValid())
	{
		const double Height = Director->GetHeightAboveGround(Location);
		if (Height < 1.2)
		{
			Location += LocalUp * ((1.2 - Height) * PlanetSim::UnrealUnitsPerMeter);
		}
	}
	SetWorldLocationAndRotation(Location, FRotationMatrix::MakeFromXZ(Middle + Up * (0.09 * Distance) - Location, Up).ToQuat() * Buffet.Quaternion());
}

void UOrbitCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (const float Spin = CVarCameraSpin.GetValueOnGameThread(); Spin != 0.0f)
	{
		AddYawPitch(Spin * DeltaTime, 0.0f);
	}

	const USceneComponent* Target = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
	if (!Target)
	{
		return;
	}
	SetFieldOfView(PlanetSimSettings::Get().FieldOfView);
	if (Director.IsValid())
	{
		PostProcessSettings.AutoExposureMinBrightness = PlanetSim::DarkestExposure(Director->GetSpaceSunlight());
		PostProcessSettings.WhiteTemp = PlanetSim::WhiteBalance(Director->GetAirSunlight());
	}
	// Centre on the vessel's centre of mass: a tall rocket's origin is its capsule at the top.
	const AVessel* Vessel = Cast<AVessel>(GetOwner());
	if (View != EFlightView::Free && Vessel && Vessel->GetAirplane())
	{
		FollowPlane(*Vessel, DeltaTime);
		return;
	}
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
