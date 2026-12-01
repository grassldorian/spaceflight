#include "Flight/AscentAutopilot.h"

#include "Astro/SolarSystem.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

#include <cmath>

namespace AscentAutopilotPrivate
{
	constexpr double VerticalClimb = 1500.0;       // m before pitching over
	constexpr double TurnEndAltitude = 100000.0;   // m where the gravity turn reaches its flattest
	constexpr double MinPitchDeg = 5.0;
	constexpr double ClimbRateGain = 0.05;         // (m/s^2) per (m/s) of climb-rate error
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
		// Altitude-hold insertion: keep the climb rate that would just coast up to
		// the target altitude, pitching so thrust covers whatever gravity the
		// horizontal speed doesn't yet cancel, while building orbital speed.
		const double Gravity = Info.mu / (Radius * Radius);
		const double EffectiveGravity = Gravity - HorizontalSpeed * HorizontalSpeed / Radius;
		const double HeightError = TargetAltitude - Altitude;
		const double CoastGravity = FMath::Max(EffectiveGravity, 0.5);
		const double DesiredClimb = FMath::Clamp(FMath::Sign(HeightError) * std::sqrt(2.0 * CoastGravity * FMath::Abs(HeightError)), -1500.0, 1500.0);
		const double Mass = Vessel.GetMassProperties().mass;
		const double ThrustAcceleration = FMath::Max(Vessel.GetModel().AvailableThrust(0.0), 1.0) / FMath::Max(Mass, 1.0);
		const double SinPitch = FMath::Clamp((EffectiveGravity + ClimbRateGain * (DesiredClimb - VerticalSpeed)) / ThrustAcceleration, -0.6, 0.95);
		Direction = Horizontal * std::sqrt(1.0 - SinPitch * SinPitch) + Up * SinPitch;

		const double Periapsis = Orbit.PeriapsisRadius() - Info.meanRadius;
		Status = FString::Printf(TEXT("Orbit insertion, pitch %.0f deg, periapsis %.0f km"), FMath::RadiansToDegrees(std::asin(SinPitch)),
			Periapsis / 1000.0);
		if (Orbit.IsElliptic() && Periapsis >= TargetAltitude - 15000.0)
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
