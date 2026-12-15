#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Components/ActorComponent.h"

#include "FX/FxMath.h"
#include "Vessel/FlowMap.h"
#include "Vessels/Vessel.h"

#include "VesselFxComponent.generated.h"

class AFxManager;
class UAudioComponent;
class UPlanetSimSynth;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProceduralMeshComponent;
class UTexture2D;
struct FAtmosphereState;

// The visible side of a vessel's flight, rebuilt every physics frame:
//  - a plume per burning engine, ray-marched by M_Plume inside a capped cone:
//    shaped by the ambient pressure (a narrow column with shock cells and Mach
//    disks at sea level, a wide faint cone in vacuum), coloured by the
//    propellants, plus a flickering light at the engines;
//  - the reentry glow, ray-marched by M_Plasma round the craft's own shape as the air meets
//    it (vessel::FlowMap): a thin white-hot layer ahead, flames off its edges, a ragged wake;
//    pink at first, orange from low orbit, white and magenta from the Moon; with a light;
//  - condensation collars (lit, noise-eroded) behind each shoulder of the vessel through the
//    sound barrier in dense air;
//  - on High and Epic, refraction: heat haze behind engines and reentry, and the shock waves
//    off nose and tail (M_HeatHaze, M_ShockWave);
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
	const vessel::FlowMap& GetFlowMap() const { return FlowMap; }
	double GetVaporConeIntensity() const { return VaporLevel; }
	int32 GetCollarCount() const { return VaporLevel > 0.02 ? ShownCollars : 0; }
	bool IsHazeShown() const;
	double GetShockWaveIntensity() const { return ShockLevel; }
	float GetShake() const { return Shake; }
	bool IsDelugeOn() const { return DelugeLeft > 0.0f; }
	int32 GetVentingTankCount() const { return VentingTanks; }
	int32 GetBurningEngineCount() const { return BurningEngines; }
	// Current sound levels (0..1), for tests and debugging.
	float GetEngineSoundLevel() const { return EngineSoundLevel; }
	float GetWindSoundLevel() const { return WindSoundLevel; }

private:
	// Hot air that bends light (M_HeatHaze), in a cone.
	struct FHaze
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		TObjectPtr<UMaterialInstanceDynamic> Material;
	};

	struct FPlume
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		TObjectPtr<UMaterialInstanceDynamic> Material;
		float SmokeCarry = 0.0f;
		float Seed = 0.0f;
		FHaze Haze;
	};

	UProceduralMeshComponent* NewFxMesh(AVessel& Vessel, UMaterialInstanceDynamic*& OutMaterial, const TCHAR* MaterialPath);
	// Side: the engine's own x axis (where the first nozzle of a cluster's ring is).
	void UpdatePlume(FPlume& Plume, const FVector& Nozzle, const FVector& Exhaust, const FVector& Side, const PlanetSimFx::FPlumeShape& Shape,
		PlanetSimFx::EPropellantKind Kind, const vessel::EngineModule& Engine, double Cut, double Wall = 0.0);
	// On the test stand: the flame after the bucket has turned it. Cut: where the bucket is (m down the first one).
	void DeflectPlume(AVessel& Vessel, const AVessel::FEngineTest& Test, const PlanetSimFx::FPlumeShape& Shape, double ToBucket,
		PlanetSimFx::EPropellantKind Kind, const vessel::EngineModule& Engine, TSet<int32>& Seen);
	// The jets of a plane: afterburners, hot air, light. Returns how many are lit.
	int32 UpdateJets(AVessel& Vessel, const FAtmosphereState& Air, TSet<int32>& Seen, FVector& LightLocation, FLinearColor& LightColor, double& LightPower);
	void UpdatePlasma(AVessel& Vessel, const FAtmosphereState& Air, float Dt);
	// Keeps FlowMap up to date for the air that goes past this way (craft space); false while there is none yet.
	bool UpdateFlowMap(const AVessel& Vessel, const astro::Vec3d& AirFlow);
	void ShowFlowMap();
	void UpdateVaporCone(AVessel& Vessel, const FAtmosphereState& Air);
	void UpdateShockWave(AVessel& Vessel, const FAtmosphereState& Air);
	// Strength: how far it bends light, radians; 0 hides it. Radii, length and Size (of its swirls): m.
	void UpdateHaze(AVessel& Vessel, FHaze& Haze, const FVector& Start, const FVector& Direction, double Radius0, double Radius1, double Length,
		double Size, double FlowSpeed, double Strength);
	// The stack's radius every OutlineStep metres from its nose back, remade when its parts change.
	void UpdateOutline(const AVessel& Vessel);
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
	TObjectPtr<UPointLightComponent> PlasmaLight;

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
	float PlasmaSeed = 0.0f;
	// The craft as the air meets it, worked out on another thread, and as M_Plasma reads it.
	TSharedPtr<const vessel::FlowHull, ESPMode::ThreadSafe> FlowHull;
	uint32 FlowKey = 0;
	vessel::FlowMap FlowMap;
	TFuture<vessel::FlowMap> FlowJob;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FlowTexture;

	struct FCollarMesh
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		TObjectPtr<UMaterialInstanceDynamic> Material;
	};
	TArray<FCollarMesh> Collars;
	int32 ShownCollars = 0;
	TArray<double> Outline;
	double OutlineStep = 0.25;
	double OutlineTop = 0.0;  // z of its first point, vessel frame
	uint32 OutlineKey = 0;

	TObjectPtr<UProceduralMeshComponent> ShockWave;
	TObjectPtr<UMaterialInstanceDynamic> ShockMaterial;
	double ShockLevel = 0.0;
	FHaze WakeHaze;

	double PlumeEndRadius = 0.0;
	double PlumeLength = 0.0;
	double PlasmaLevel = 0.0;
	double VaporLevel = 0.0;
	float Shake = 0.0f;
	float ShakeKick = 0.0f;
	int32 BurningEngines = 0;
	int32 VentingTanks = 0;
	float SparkCarry = 0.0f;
	float GroundCarry = 0.0f;

	// Round a vessel on the pad: water, oxygen boiling off, ice shaken from the cold tanks.
	void UpdatePad(AVessel& Vessel, const FAtmosphereState& Air, const FVector& AirWorld, const FVector& Up, bool bOverPad, float Dt);
	float DelugeLeft = 0.0f;  // s
	float DelugeCarry = 0.0f;
	float VentCarry = 0.0f;
	float IceCarry = 0.0f;
	FLinearColor GlowShown = FLinearColor::Black;
};
