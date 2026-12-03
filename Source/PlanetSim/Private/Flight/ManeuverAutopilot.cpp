#include "Flight/ManeuverAutopilot.h"

#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace ManeuverAutopilotPrivate
{
	constexpr double AlignAngle = 3.0 * UE_DOUBLE_PI / 180.0;      // start the burn once pointing this close
	constexpr double FullThrottleAngle = 2.0 * UE_DOUBLE_PI / 180.0;
	constexpr double CutoffAngle = 10.0 * UE_DOUBLE_PI / 180.0;    // no thrust when pointing farther off
	constexpr double FinishDeltaV = 0.05;                            // m/s
	constexpr double EaseSeconds = 1.5;                              // throttle down over the last ~1.5 s of burn
	constexpr float StageDelay = 1.0f;

	FString FormatCountdown(double Seconds)
	{
		const int64 Total = static_cast<int64>(FMath::Max(0.0, Seconds));
		const int64 Days = Total / 86400;
		return Days > 0 ? FString::Printf(TEXT("%lldd %02lld:%02lld:%02lld"), Days, (Total / 3600) % 24, (Total / 60) % 60, Total % 60)
						: FString::Printf(TEXT("%02lld:%02lld:%02lld"), Total / 3600, (Total / 60) % 60, Total % 60);
	}
}

void FManeuverAutopilot::Finish(AVessel& Vessel, const FString& Message, bool bRemoveNode)
{
	Vessel.SetThrottle(0.0f);
	if (bRemoveNode && Vessel.GetManeuverNodes().Num() > 0)
	{
		Vessel.RemoveManeuverNode(0);
	}
	Status = Message;
	Phase = EPhase::Done;
}

bool FManeuverAutopilot::Tick(AVessel& Vessel, AUniverseDirector& Director, float DeltaSeconds)
{
	using namespace ManeuverAutopilotPrivate;
	if (Phase == EPhase::Done)
	{
		return false;
	}
	const double Now = Director.GetUniversalTime();

	if (Phase == EPhase::Start)
	{
		if (Vessel.GetManeuverNodes().Num() == 0)
		{
			Finish(Vessel, TEXT("No maneuver node to fly."), false);
			return false;
		}
		if (!Director.GetNodeBurnVector(&Vessel, 0, BurnVector) || BurnVector.Length() < FinishDeltaV)
		{
			Finish(Vessel, TEXT("The maneuver node has no burn."), true);
			return false;
		}
		NodeUt = Vessel.GetManeuverNodes()[0].ut;
		Remaining = BurnVector;
		BurnDuration = Vessel.EstimateBurnTime(BurnVector.Length());
		if (!FMath::IsFinite(BurnDuration))
		{
			Finish(Vessel, TEXT("Not enough delta-v for this maneuver."), false);
			return false;
		}
		Phase = EPhase::Orient;
	}

	// Count what the engines delivered during the last physics step.
	if (Phase == EPhase::Burn)
	{
		const FVector Applied = Vessel.GetLastBurnDeltaV();
		if (!Applied.IsNearlyZero())
		{
			Remaining -= Director.WorldDirectionToBci(Applied.GetSafeNormal()) * Applied.Size();
		}
		if (astro::Dot(Remaining, BurnVector) <= 0.0 || Remaining.Length() < FinishDeltaV)
		{
			Finish(Vessel, FString::Printf(TEXT("Maneuver complete (%.2f m/s left)."), FMath::Max(0.0, astro::Dot(Remaining, BurnVector.Normalized()))), true);
			return false;
		}
	}

	const double Mass = FMath::Max(Vessel.GetMassProperties().mass, 1.0);
	const double Acceleration = Vessel.GetModel().AvailableThrust(Director.GetAmbientPressure(&Vessel)) / Mass;
	const double RemainingDeltaV = Remaining.Length();

	// Stage when the lit engines are dry, or nothing is lit when it's time to burn.
	StageCooldown -= DeltaSeconds;
	if (Phase == EPhase::Burn && Vessel.AreEnginesStarved() && StageCooldown <= 0.0f)
	{
		if (Vessel.GetNextStage() < 0)
		{
			Finish(Vessel, FString::Printf(TEXT("Out of propellant with %.0f m/s to go."), RemainingDeltaV), false);
			return false;
		}
		Vessel.ActivateNextStage();
		StageCooldown = StageDelay;
	}

	// Point along what's left, but stop chasing the vector in the last moments.
	if (!bDirectionLocked && Phase == EPhase::Burn && Acceleration > 0.0 && RemainingDeltaV < Acceleration * EaseSeconds)
	{
		LockedDirection = Remaining.Normalized();
		bDirectionLocked = true;
	}
	const astro::Vec3d Direction = bDirectionLocked ? LockedDirection : Remaining.Normalized();
	const FVector WorldDirection = Director.BciDirectionToWorld(Direction);
	Vessel.SetPointingTarget(WorldDirection);
	const double Error = FMath::Acos(FMath::Clamp(FVector::DotProduct(Vessel.GetNoseDirection(), WorldDirection), -1.0, 1.0));

	if (Phase == EPhase::Orient)
	{
		Vessel.SetThrottle(0.0f);
		const double StartIn = GetBurnStartTime() - Now;
		if (StartIn > 0.0)
		{
			Status = FString::Printf(TEXT("Burn %.1f m/s in %s (%.0f s burn)"), RemainingDeltaV, *FormatCountdown(StartIn), BurnDuration);
			return true;
		}
		if (Error > AlignAngle)
		{
			Status = FString::Printf(TEXT("Turning to the burn direction (%.0f deg off)"), FMath::RadiansToDegrees(Error));
			return true;
		}
		Phase = EPhase::Burn;
	}

	double Throttle = Acceleration > 0.0 ? FMath::Clamp(RemainingDeltaV / (Acceleration * EaseSeconds), 0.02, 1.0) : 1.0;
	if (Error > FullThrottleAngle)
	{
		Throttle *= FMath::Clamp(1.0 - (Error - FullThrottleAngle) / (CutoffAngle - FullThrottleAngle), 0.0, 1.0);
	}
	Vessel.SetThrottle(static_cast<float>(Throttle));
	Vessel.LimitNextBurn(RemainingDeltaV);
	Status = FString::Printf(TEXT("Burning: %.1f m/s to go"), RemainingDeltaV);
	return true;
}
