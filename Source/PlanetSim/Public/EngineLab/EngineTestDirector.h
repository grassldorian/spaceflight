#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Rocket/EngineRun.h"
#include "Vessels/CustomEngines.h"

#include "EngineTestDirector.generated.h"

class AUniverseDirector;
class AVessel;
class SEngineTestPanel;
class UStaticMeshComponent;

// The test stand (?mode=teststand): the engine worked on in the Engine Lab, held by the real stand
// out at the cape and run by EngineCore's EngineRun. It is a vessel of one part that is held still,
// so it burns, sounds and glows as it will in flight.
UCLASS()
class PLANETSIM_API AEngineTestDirector : public AActor
{
	GENERATED_BODY()

public:
	AEngineTestDirector();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// EngineId: a saved engine or a preset; empty: the one worked on last.
	void InitializeTest(AUniverseDirector* InUniverse, const FString& EngineId);

	AVessel* GetVessel() const { return Vessel.Get(); }
	const PlanetSim::FCustomEngine& GetEngine() const { return Engine; }
	const rocket::EngineRun& GetRun() const { return Run; }

	void Start();
	void Stop();
	// The next engine of the series, after one has been used up.
	void FitNewEngine();
	// 0..1 of the range from the lowest to full.
	void SetThrottle(double Share) { Throttle = FMath::Clamp(Share, 0.0, 1.0); }
	double GetThrottle() const { return Throttle; }
	// Degrees, about both axes, within the engine's travel.
	void SetGimbal(const FVector2D& Degrees);
	const FVector2D& GetGimbal() const { return Gimbal; }
	// The altitude cell closes round the engine and is pumped down to the air that high up (km); 0: open.
	void SetAltitude(double Kilometres) { Altitude = FitsCell() ? FMath::Clamp(Kilometres, 0.0, 80.0) : 0.0; }
	bool FitsCell() const;
	double GetAltitude() const { return Altitude; }
	double GetAmbientPressure() const;
	void SetAutoAbort(bool bOn) { bAutoAbort = bOn; }
	bool GetAutoAbort() const { return bAutoAbort; }
	// How fast the run's clock goes, for long burns.
	void SetSpeed(int32 Times) { Speed = FMath::Clamp(Times, 1, 10); }
	int32 GetSpeed() const { return Speed; }
	void SetNight(bool bNight);
	bool IsNight() const { return bNight; }
	// Runs it one step; also what Tick does.
	void StepRun(double Seconds);

	// One point per tenth of a second of the run (later thinned out): time, value.
	struct FHistory
	{
		TArray<FVector2D> Thrust;       // kN
		TArray<FVector2D> Pressure;     // bar
		TArray<FVector2D> Vibration;    // g
	};
	const FHistory& GetHistory() const { return History; }
	int32 GetHistoryRevision() const { return HistoryRevision; }
	const FString& GetMessage() const { return Message; }

	void BackToLab();
	void ToMenu();

	static constexpr double MountHeight = 25.2;  // m over the stand's foot: the thrust block's underside

private:
	void SpawnEngine();
	void PlaceVessel();
	void BuildCell();
	void UpdateCell();
	void UpdateTest();
	void Record();
	void Finish();
	double EngineTop() const;  // m over the stand's foot

	PlanetSim::FCustomEngine Engine;
	rocket::EngineRun Run;
	uint32 Series = 1;
	double Throttle = 1.0;
	FVector2D Gimbal = FVector2D::ZeroVector;
	double Altitude = 0.0;
	bool bAutoAbort = true;
	int32 Speed = 1;
	bool bNight = false;
	bool bExploded = false;
	bool bPassed = false;
	FString Message;
	FHistory History;
	int32 HistoryRevision = 0;
	double HistoryStep = 0.1;
	double LastRecorded = -1.0;

	vessel::PartCatalog Catalog;  // of the one part; the vessel points into it
	TWeakObjectPtr<AUniverseDirector> Universe;
	TWeakObjectPtr<AVessel> Vessel;
	FTransform Stand = FTransform::Identity;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Adapter;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Shells;  // the altitude cell's eighths

	TSharedPtr<SEngineTestPanel> Panel;
};
