#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/ReferenceFrame.h"

#include "FxManager.generated.h"

class AUniverseDirector;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// One sprite particle in world space (Unreal units: cm, cm/s).
struct FFxParticle
{
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Age = 0.0f;
	float Life = 1.0f;
	float Size0 = 100.0f;   // cm across at birth
	float Size1 = 100.0f;   // cm across at death
	FLinearColor Color0 = FLinearColor::White;  // rgb, a = brightness (additive) or opacity (translucent)
	FLinearColor Color1 = FLinearColor::Transparent;
	float Drag = 0.0f;      // 1/s: how fast it slows to the surrounding air's speed
	float Rise = 0.0f;      // cm/s^2 upwards (hot smoke)
	bool bAdditive = false; // fire, sparks, glow; otherwise smoke and steam
	float Streak = 0.0f;    // s: drawn out over the way it goes past the craft in this time, as a camera sees a spark
	float Seed = 0.0f;      // 0..1, its own shape: given by Spawn
};

// CPU particle effects for the whole world: smoke, steam, sparks, fire and
// explosions, drawn as camera-facing quads through two instanced meshes
// (additive and translucent, using M_ParticleAdditive / M_ParticleTranslucent).
// Particles live in world space, follow the reference frame when it re-centres
// or switches (ApplyFrameChange), and drift with the local air.
UCLASS()
class PLANETSIM_API AFxManager : public AActor
{
	GENERATED_BODY()

public:
	AFxManager();

	void SetDirector(AUniverseDirector* InDirector);
	void Spawn(const FFxParticle& Particle);
	// Fireball, smoke and sparks; Scale ~1 for a part with a few tonnes of propellant.
	void SpawnExplosion(const FVector& Location, const FVector& Velocity, float Scale);
	// A ring of puffs where a stage separates.
	void SpawnSeparationPuff(const FVector& Location, const FVector& Axis, const FVector& Velocity, float Radius);
	// White spray where a capsule hits the water.
	void SpawnSplash(const FVector& Location, const FVector& Up, float Scale);
	// Moves every particle from one frame's coordinates to another's.
	void ApplyFrameChange(const astro::ReferenceFrame& From, const astro::ReferenceFrame& To, double Ut);
	void ClearAll() { Particles.Reset(); }
	// Velocity of the air near the active vessel (world, cm/s) and local up.
	void SetEnvironment(const FVector& AirVelocity, const FVector& Up) { AirVelocityWorld = AirVelocity; UpWorld = Up; }
	// Flames that light the smoke and steam: where (world), and their colour times candelas. Black: none.
	void SetGlow(const FVector& Place, const FLinearColor& Candelas);
	int32 GetParticleCount() const { return Particles.Num(); }

	virtual void Tick(float DeltaSeconds) override;

	static constexpr int32 MaxParticles = 5000;

private:
	// CameraVelocity: the camera goes along with the craft being flown.
	void UpdateInstances(UInstancedStaticMeshComponent* Mesh, bool bAdditive, const FVector& CameraLocation, const FVector& CameraVelocity);

	UPROPERTY(VisibleAnywhere, Category = "Fx")
	TObjectPtr<UInstancedStaticMeshComponent> Additive;

	UPROPERTY(VisibleAnywhere, Category = "Fx")
	TObjectPtr<UInstancedStaticMeshComponent> Translucent;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SmokeLook;

	TWeakObjectPtr<AUniverseDirector> Director;
	TArray<FFxParticle> Particles;
	FVector AirVelocityWorld = FVector::ZeroVector;
	FVector UpWorld = FVector::UpVector;
	TArray<FTransform> TransformScratch;
	TArray<float> CustomScratch;
	TArray<TPair<float, int32>> OrderScratch;
	int32 InstanceCount[2] = {0, 0};
};
