#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "AuroraActor.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UTextureRenderTarget2D;

// Earth's aurora and airglow. The light along each view ray is traced (Shaders/Public/Aurora.ush,
// M_AuroraTrace) into a texture smaller than the screen, as the curtains are soft; a sphere around
// the camera (M_Aurora) lays it over the sky. It is traced after the frame's camera has moved:
// for the frame before, it trailed behind the planet whenever the camera swung round it.
UCLASS()
class PLANETSIM_API AAuroraActor : public AActor
{
	GENERATED_BODY()

public:
	AAuroraActor();

	void Setup();
	virtual void Tick(float DeltaSeconds) override;

	// Earth: its actor's transform (centre, body-fixed axes, scale 1). ToSun: world. Drawn later in
	// the frame, once the camera is where it will be seen from.
	void UpdateAurora(const FTransform& Earth, const FVector& ToSun, double Ut);
	void Hide();

	// 0 quiet .. 1 a great storm; below 0: whatever weather::AuroraActivity says (PsAurora).
	float ActivityOverride = -1.0f;

	// --- Read-outs for tests and the log
	bool IsShown() const;
	float GetActivity() const { return Activity; }
	// Whether a camera could see any of it: near a pole at night, or from space. (Body-fixed km,
	// and the direction to the Sun in the same axes.)
	static bool CouldBeSeen(const FVector& CameraKm, const FVector& SunDirection, double InActivity);

private:
	void Draw();

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Mesh;

	FTransform EarthNow;
	FVector ToSunNow = FVector::ForwardVector;
	double UtNow = 0.0;
	bool bWanted = false;  // this frame

	// This frame's picture and the last one, which goes into it.
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Targets[2];

	struct FView
	{
		FVector Forward, Right, Up;  // body-fixed; Right and Up over the tangents of half the fields of view
		FVector CameraKm;
		bool bValid = false;
	};
	FView LastView;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Trace;

	// Below the clouds they cover the aurora; from space it is in front of them.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> FromBelow;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> FromSpace;

	float Activity = 0.0f;
	double Time = -1.0;  // the curtains' own clock, s (it doesn't race ahead in time warp)
	double LastUt = 0.0;
	int32 FrameCounter = 0;
};
