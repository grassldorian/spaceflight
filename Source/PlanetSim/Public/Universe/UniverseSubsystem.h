#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "Astro/PreciseTime.h"

#include "UniverseSubsystem.generated.h"

// Game-wide universal time and time-warp state. Lives on the game instance so it
// survives level changes (hangar <-> flight). The per-world reference frame is
// owned by AUniverseDirector.
UCLASS()
class PLANETSIM_API UUniverseSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// Seconds since J2000 (2000-01-01 12:00 TT).
	double GetUniversalTime() const { return Time.Seconds(); }
	void SetUniversalTime(double Seconds) { Time.Set(Seconds); }
	// Drift-free accumulation (see astro::PreciseTime).
	void AdvanceTime(double Seconds) { Time.Add(Seconds); }

	FString GetDateTimeString() const;

	// Warp levels: 1-4x are physics warp (time dilation); above that, on rails.
	static constexpr int32 MaxPhysicsWarpIndex = 3;
	static TConstArrayView<double> GetWarpRates();

	int32 GetWarpIndex() const { return WarpIndex; }
	double GetWarpRate() const { return GetWarpRates()[WarpIndex]; }
	bool IsRailsWarp() const { return WarpIndex > MaxPhysicsWarpIndex; }
	// Only stores the index; AUniverseDirector decides whether a level is allowed.
	void SetWarpIndex(int32 Index);

	// Default campaign start: 2026-12-01 15:00 UTC (mid-morning at the Florida pad).
	static double DefaultStartTime();

private:
	astro::PreciseTime Time;
	int32 WarpIndex = 0;
};
