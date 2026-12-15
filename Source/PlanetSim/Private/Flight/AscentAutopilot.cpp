#include "Flight/AscentAutopilot.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

#include <cmath>

namespace AscentAutopilotPrivate
{
	constexpr double VerticalClimb = 800.0;        // m before pitching over
	constexpr double TurnEndAltitude = 55000.0;    // m where the gravity turn reaches its flattest
	constexpr double MinPitchDeg = 5.0;
	// (m/s^2) per (m/s) of error: climb rate, and the speed still missing for a circular orbit.
	constexpr double ClimbRateGain = 0.05 / astro::kTimeScale;
	constexpr double SpeedGain = 0.2 / astro::kTimeScale;
	// m/s, up or down, while inserting. Heights and gravity at the surface didn't scale with the
	// universe, so neither does the climb that coasts up to the target.
	constexpr double MaxClimbRate = 700.0;
	// Thrust only along the wanted direction: full within this, none beyond the cutoff.
	constexpr double FullThrottleAngle = 5.0 * UE_DOUBLE_PI / 180.0;
	constexpr double CutoffAngle = 20.0 * UE_DOUBLE_PI / 180.0;
	constexpr float StageDelay = 1.0f;             // s between running dry and staging
}

bool FAscentAutopilot::Tick(AVessel& Vessel, AUniverseDirector& Director, float DeltaSeconds)
{
	using namespace AscentAutopilotPrivate;
	if (Phase == EPhase::Done)
	{
		Vessel.SetThrottle(0.0f);
		return false;
	}

	const astro::BodyId Body = Director.GetVesselBody(&Vessel);
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::StateVector State = Director.GetVesselState(&Vessel);
	const astro::Orbit Orbit = astro::Orbit::FromStateVector(State, Info.mu, Director.GetUniversalTime());
	const double Radius = State.position.Length();
	const double Altitude = Radius - Info.meanRadius;
	const astro::Vec3d Up = State.position / Radius;
	astro::Vec3d East = astro::Cross(astro::BodySpinAxis(Body), Up);
	East = East.LengthSquared() > 1e-12 ? East.Normalized() : astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), Up).Normalized();
	const double VerticalSpeed = astro::Dot(State.velocity, Up);
	const astro::Vec3d HorizontalVelocity = State.velocity - Up * VerticalSpeed;
	const double HorizontalSpeed = HorizontalVelocity.Length();
	const astro::Vec3d Horizontal = HorizontalSpeed > 1.0 ? HorizontalVelocity / HorizontalSpeed : East;

	// Stage when the lit engines are dry (or nothing has been lit yet).
	StageCooldown -= DeltaSeconds;
	if (Vessel.AreEnginesStarved() && StageCooldown <= 0.0f)
	{
		if (Vessel.GetNextStage() >= 0)
		{
			Vessel.ActivateNextStage();
			StageCooldown = StageDelay;
		}
		else if (Phase != EPhase::Liftoff)
		{
			Phase = EPhase::Done;
			Status = FString::Printf(TEXT("Out of propellant: %.0f x %.0f km"), (Orbit.PeriapsisRadius() - Info.meanRadius) / 1000.0,
				(Orbit.ApoapsisRadius() - Info.meanRadius) / 1000.0);
			Vessel.SetThrottle(0.0f);
			return false;
		}
	}

	astro::Vec3d Direction = Up;
	float Throttle = 1.0f;
	switch (Phase)
	{
	case EPhase::Liftoff:
		Status = TEXT("Vertical climb");
		if (Altitude > VerticalClimb)
		{
			Phase = EPhase::GravityTurn;
		}
		break;

	case EPhase::GravityTurn:
	{
		const double Fraction = FMath::Clamp((Altitude - VerticalClimb) / (TurnEndAltitude - VerticalClimb), 0.0, 1.0);
		const double PitchDeg = FMath::Max(MinPitchDeg, 90.0 - (90.0 - MinPitchDeg) * std::sqrt(Fraction));
		const double Pitch = FMath::DegreesToRadians(PitchDeg);
		Direction = Up * std::sin(Pitch) + East * std::cos(Pitch);
		Status = FString::Printf(TEXT("Gravity turn, pitch %.0f deg, apoapsis %.0f km"), PitchDeg,
			(Orbit.ApoapsisRadius() - Info.meanRadius) / 1000.0);
		if (!Orbit.IsElliptic() || Orbit.ApoapsisRadius() - Info.meanRadius >= TargetAltitude)
		{
			Phase = EPhase::Insertion;
		}
		break;
	}

	case EPhase::Insertion:
	{
		// Steer the velocity towards a circular orbit: the horizontal speed of one here, and
		// the climb rate that would just coast up to the target altitude, with thrust also
		// covering whatever gravity the horizontal speed doesn't yet cancel. Speed past circular
		// is taken off again, the engine throttles down as the errors close, and it is quiet
		// while the craft turns to a new direction.
		const double Gravity = Info.mu / (Radius * Radius);
		const double EffectiveGravity = Gravity - HorizontalSpeed * HorizontalSpeed / Radius;
		const double HeightError = TargetAltitude - Altitude;
		const double CoastGravity = FMath::Max(EffectiveGravity, 0.5);
		const double DesiredClimb = FMath::Clamp(FMath::Sign(HeightError) * std::sqrt(2.0 * CoastGravity * FMath::Abs(HeightError)), -MaxClimbRate, MaxClimbRate);
		const double Circular = std::sqrt(Info.mu / Radius);
		const double Mass = Vessel.GetMassProperties().mass;
		const double ThrustAcceleration = FMath::Max(Vessel.GetModel().AvailableThrust(0.0), 1.0) / FMath::Max(Mass, 1.0);
		const astro::Vec3d Wanted = Horizontal * (SpeedGain * (Circular - HorizontalSpeed)) +
			Up * (EffectiveGravity + ClimbRateGain * (DesiredClimb - VerticalSpeed));
		const double Need = Wanted.Length();
		Direction = Need > 1e-6 ? Wanted / Need : Horizontal;
		const FVector WorldDirection = Director.BciDirectionToWorld(Direction);
		const double Error = FMath::Acos(FMath::Clamp(FVector::DotProduct(Vessel.GetNoseDirection(), WorldDirection), -1.0, 1.0));
		const double Aligned = FMath::Clamp(1.0 - (Error - FullThrottleAngle) / (CutoffAngle - FullThrottleAngle), 0.0, 1.0);
		Throttle = static_cast<float>(FMath::Clamp(Need / ThrustAcceleration, 0.0, 1.0) * Aligned);

		const double Periapsis = Orbit.PeriapsisRadius() - Info.meanRadius;
		Status = FString::Printf(TEXT("Orbit insertion, pitch %.0f deg, periapsis %.0f km"),
			FMath::RadiansToDegrees(std::asin(FMath::Clamp(astro::Dot(Direction, Up), -1.0, 1.0))), Periapsis / 1000.0);
		if (Orbit.IsElliptic() && Periapsis >= TargetAltitude - 5000.0)
		{
			Phase = EPhase::Done;
			Status = FString::Printf(TEXT("Orbit reached: %.0f x %.0f km"), Periapsis / 1000.0,
				(Orbit.ApoapsisRadius() - Info.meanRadius) / 1000.0);
			Throttle = 0.0f;
		}
		break;
	}

	case EPhase::Done:
		break;
	}

	Vessel.SetThrottle(Throttle);
	Vessel.SetPointingTarget(Director.BciDirectionToWorld(Direction));
	return Phase != EPhase::Done;
}
