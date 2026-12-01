#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

#include "FX/FxMath.h"

#include "VesselFxComponent.generated.h"

class AVessel;
class AFxManager;
class UAudioComponent;
class UPlanetSimSynth;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProceduralMeshComponent;
struct FAtmosphereState;

// The visible side of a vessel's flight, rebuilt every physics frame:
//  - a plume per burning engine, shaped by the ambient pressure (a narrow column
//    with shock diamonds at sea level, a wide faint cone in vacuum) and coloured
//    by the propellants, plus a light at the engines;
//  - the reentry plasma sheath: a copy of the hull inflated, pushed forward into a
//    shock layer on the windward side and stretched into a long wake behind,
//    glowing orange at orbital speed and violet near 11 km/s;
//  - a vapour cone through the sound barrier in dense air;
//  - particles (through AFxManager): exhaust smoke and steam, ground clouds at
//    liftoff, reentry sparks, explosions, separation puffs, splashes;
//  - camera shake from dynamic pressure, engines and reentry;
//  - sound for the vessel being flown (UPlanetSimSynth): engine rumble muffled
//    as the air thins, wind and plasma roar rising with dynamic pressure, and
//    one-shots for separations, explosions and splashdown.
UCLASS()
class PLANETSIM_API UVesselFxComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVesselFxComponent();

	// Called from the vessel's physics tick.
	void UpdateFx(AVessel& Vessel, const FAtmosphereState& Air, float Dt);
	void HideAll();

	// Event effects (world positions, cm).
	void OnPartDestroyed(const FVector& Location, const FVector& Velocity, double PropellantKg, bool bBurnedUp);
	void OnSeparation(const FVector& Location, const FVector& Axis, const FVector& Velocity, double Radius);
	void OnSplash(const FVector& Location, const FVector& Up, double Speed);

	// --- Read-outs (HUD, tests)
	// Widest plume end radius (m) among burning engines; 0 when none burn.
	double GetPlumeEndRadius() const { return PlumeEndRadius; }
	double GetPlumeLength() const { return PlumeLength; }
	double GetPlasmaIntensity() const { return PlasmaLevel; }
	double GetVaporConeIntensity() const { return VaporLevel; }
	float GetShake() const { return Shake; }
	int32 GetBurningEngineCount() const { return BurningEngines; }
	// Current sound levels (0..1), for tests and debugging.
	float GetEngineSoundLevel() const { return EngineSoundLevel; }
	float GetWindSoundLevel() const { return WindSoundLevel; }

private:
	struct FPlume
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		TObjectPtr<UMaterialInstanceDynamic> Material;
		float SmokeCarry = 0.0f;
	};

	UProceduralMeshComponent* NewFxMesh(AVessel& Vessel, UMaterialInstanceDynamic*& OutMaterial, float RimMix, float FresnelExponent);
	void UpdatePlume(FPlume& Plume, const FVector& Nozzle, const FVector& Exhaust, const PlanetSimFx::FPlumeShape& Shape,
		PlanetSimFx::EPropellantKind Kind);
	void UpdatePlasma(AVessel& Vessel, const FAtmosphereState& Air, float Dt);
	void UpdateVaporCone(AVessel& Vessel, const FAtmosphereState& Air);
	AFxManager* Fx(AVessel& Vessel) const;
	void UpdateAudio(AVessel& Vessel, const FAtmosphereState& Air, double ThrustShare, double SolidShare);
	UPlanetSimSynth* EnsureSynth(AVessel& Vessel, TObjectPtr<UPlanetSimSynth>& Synth, TObjectPtr<UAudioComponent>& Audio);
	void TriggerEvent(float Level, float CutoffHz, float BrownShare, float ToneHz, float ToneLevel, float Decay);

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> OwnedMeshes;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OwnedMaterials;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> EngineLight;

	UPROPERTY()
	TObjectPtr<UPlanetSimSynth> EngineSynth;
	UPROPERTY()
	TObjectPtr<UPlanetSimSynth> WindSynth;
	UPROPERTY()
	TObjectPtr<UPlanetSimSynth> EventSynth;
	UPROPERTY()
	TObjectPtr<UAudioComponent> EngineAudio;
	UPROPERTY()
	TObjectPtr<UAudioComponent> WindAudio;
	UPROPERTY()
	TObjectPtr<UAudioComponent> EventAudio;
	bool bHeard = false;  // this vessel is the one being flown
	float EngineSoundLevel = 0.0f;
	float WindSoundLevel = 0.0f;

	TMap<int32, FPlume> Plumes;  // by engine part id

	TObjectPtr<UProceduralMeshComponent> Plasma;
	TObjectPtr<UMaterialInstanceDynamic> PlasmaMaterial;
	TArray<FVector> PlasmaVertices;
	TArray<FLinearColor> PlasmaColors;

	TObjectPtr<UProceduralMeshComponent> VaporCone;
	TObjectPtr<UMaterialInstanceDynamic> VaporMaterial;

	double PlumeEndRadius = 0.0;
	double PlumeLength = 0.0;
	double PlasmaLevel = 0.0;
	double VaporLevel = 0.0;
	float Shake = 0.0f;
	float ShakeKick = 0.0f;
	int32 BurningEngines = 0;
	float SparkCarry = 0.0f;
	float GroundCarry = 0.0f;
};
