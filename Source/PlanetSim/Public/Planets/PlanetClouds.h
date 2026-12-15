#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "PlanetClouds.generated.h"

class AUniverseDirector;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UPlanetWeather;
class UTexture;
class UTextureRenderTarget2D;

// The clouds near the camera, drawn by our own pass (PlanetSimShaders/CloudPass.h): tells it every
// frame where the planet, the Sun and the weather are. AUniverseDirector has one.
UCLASS()
class PLANETSIM_API UPlanetClouds : public UObject
{
	GENERATED_BODY()

public:
	// ps.NewClouds: ours, instead of the engine's volumetric clouds.
	static bool IsOn();

	// Earth: the body's transform in the world. Share: how much of them to show (0: they are put away).
	void Update(const AUniverseDirector& Director, const UPlanetWeather& Weather, const FTransform& Earth, double RadiusKm, double Ut, float Share);
	// Gives the Sun's light function (M_SunClouds) their shadows.
	void Shade(UMaterialInstanceDynamic& SunClouds) const;
	void Stop();
	// What they leave of the sky's light where the camera is (white: all of it).
	FLinearColor GetAmbient() const { return Ambient; }
	// Whether they are all there: a still view won't change any more.
	bool IsReady() const;
	bool IsShown() const { return bShown; }
	double GetCarried() const { return Carried; }

	virtual void BeginDestroy() override;

private:
	// Lightning in a storm in the dark, now and then.
	void Flash(const UPlanetWeather& Weather, const FVector& Camera, const FVector& Sun, double RadiusKm, double Seconds);
	struct FFlash
	{
		FVector Place = FVector::ZeroVector;  // in the clouds' frame, km
		double Age = 1.0e9;
		double Strength = 0.0;
	};
	FFlash Flashes[2];
	double NextFlash = 2.0;
	FRandomStream Random{4711};

	// Where the Moon and the hurricane are (MPC_PlanetSim, set by the director).
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Parameters;
	bool bShown = false;
	// How far the wind has carried the clouds eastwards, radians; and by how much that lags behind
	// the wind's own way since the epoch, because under time warp they would race across the sky.
	double Carried = 0.0;
	double CarriedUt = -1.0;

	UPROPERTY()
	TObjectPtr<UTexture> Shape;
	UPROPERTY()
	TObjectPtr<UTexture> Billows;
	UPROPERTY()
	TObjectPtr<UTexture> Feathers;
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Shadows;
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> ShadowFrames;
	// How much they cover of the screen: the sky's materials read it (make_assets.py, cloud_gap).
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Cover;
	float ShownShare = 0.0f;
	FLinearColor Ambient = FLinearColor::White;
	bool bLoaded = false;
	float LogTimer = 0.0f;
};
