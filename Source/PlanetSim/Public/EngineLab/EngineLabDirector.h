#pragma once

#include "Async/Future.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Vessels/CustomEngines.h"

#include "EngineLabDirector.generated.h"

class SEngineLabPanel;
class UMaterialInstanceDynamic;
class USkyLightComponent;
class UStaticMeshComponent;

// The Engine Lab (?mode=enginelab): a hall with the engine that is being designed hanging from its
// crane. A changed number is worked out at once (EngineCore); the model follows a moment later,
// built on a worker thread.
UCLASS()
class PLANETSIM_API AEngineLabDirector : public AActor
{
	GENERATED_BODY()

public:
	AEngineLabDirector();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// EngineId: a saved engine or a preset; empty: the one worked on last.
	void InitializeLab(const FString& EngineId);

	const rocket::EngineDesign& GetDesign() const { return Engine.Design; }
	const rocket::EnginePerformance& GetPerformance() const { return Engine.Performance; }
	// Puts the numbers within their ranges. A changed engine is untested again.
	void SetDesign(const rocket::EngineDesign& Design);
	// Opens another engine as it is.
	void OpenDesign(const rocket::EngineDesign& Design);
	bool OpenById(const FString& Id);
	void SetEngineName(const FString& Name);
	// As a part for the hangar: Data/Parts/custom/<id>.json.
	bool Save(FString& OutError);
	bool IsSaved() const;
	bool DeleteSaved(const FString& Id);
	// To the test stand, or back.
	void Test();
	void Leave(bool bToHangar);

	// Swings the bell round its full travel once.
	void CheckGimbal() { GimbalTime = 0.0; }

	// Counts up whenever what the panel shows has changed.
	int32 GetRevision() const { return Revision; }
	const FString& GetMessage() const { return Message; }

	double GetEngineSize() const { return FMath::Max(Engine.Performance.Length() + 0.5, 2.0 * Engine.Performance.exitRadius); }
	double GetEngineMiddle() const { return EngineFoot + 0.5 * Engine.Performance.Length(); }
	int32 GetModelTriangles() const { return ModelTriangles; }
	bool IsModelCurrent() const { return bModelCurrent && ShownRevision == ModelRevision; }

private:
	void BuildHall();
	void UpdateWalls();
	void PlaceEngine();
	void StartModel(double Detail);
	void FinishModel();

	PlanetSim::FCustomEngine Engine;
	double EngineFoot = 1.0;       // m, the exit's height over the floor
	int32 Revision = 0;
	FString Message;

	// The model being made, and what is to be made next.
	TFuture<PlanetSim::FEngineGeometry> Making;
	bool bMaking = false;
	int32 MakingRevision = 0, ModelRevision = 0, ShownRevision = -1;
	double MakingDetail = 1.0, ShownDetail = 0.0;
	double ChangedAt = -100.0;     // real time, s
	bool bModelCurrent = false;
	int32 ModelTriangles = 0;
	double PivotZ = 0.0;
	double GimbalTime = -1.0;      // s into the check; below 0: none

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<USceneComponent> EngineRoot;

	UPROPERTY()
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> FixedModel;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> MovingModel;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Hook;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Cable;

	UPROPERTY()
	TObjectPtr<USkyLightComponent> Ambient;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Walls;  // the last one is the roof

	TArray<double> RecaptureAt;    // seconds after the start at which the reflections are taken anew
	double Age = 0.0;
	TSharedPtr<SEngineLabPanel> Panel;
};
