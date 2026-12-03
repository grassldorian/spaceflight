#pragma once

#include "CoreMinimal.h"
#include "Tasks/Task.h"
#include "UObject/Object.h"

#include "Weather/WeatherModel.h"

#include "PlanetWeather.generated.h"

class UTexture2D;

// Earth's weather in the game: WeatherCore's model (Data/Weather/earth_climate.bin),
// evaluated into two RGBA8 maps (1024 x 512, encoding in Weather/WeatherModel.h)
// that the volumetric clouds and the far cloud shell read. Maps are rebuilt on a
// worker thread whenever a minute or more of game time has passed, so the clouds
// drift and evolve, and faster under time warp. The weather is a pure function
// of UT, so saves and jumps in time just work.
UCLASS()
class PLANETSIM_API UPlanetWeather : public UObject
{
	GENERATED_BODY()

public:
	// Loads the climate grid and builds the first maps (blocking).
	void Initialize(double Ut);
	// Starts a rebuild when the maps are stale; uploads one that has finished.
	void Update(double Ut);
	// Builds maps for this UT right away (blocking), e.g. after a jump in time.
	void Rebuild(double Ut);

	UTexture2D* GetMapA() const { return MapA; }
	UTexture2D* GetMapB() const { return MapB; }
	double GetMapUt() const { return MapUt; }
	int32 GetBuildCount() const { return BuildCount; }
	bool HasClimate() const { return bHasClimate; }
	const weather::WeatherModel* GetModel() const { return Model.Get(); }
	// The weather at a place, at the time of the current maps.
	weather::WeatherSample Sample(double LatitudeDeg, double LongitudeDeg) const;
	// The current maps' texels (RGBA8), for tests.
	const TArray<uint8>& GetPixelsA() const { return PixelsA; }
	// The organised tropical cyclone nearest to a place (a body-fixed direction): the maps are too
	// coarse for its eye, so the clouds draw it themselves. The direction to its centre, as long as
	// its overcast shield reaches (km), and in W its eye's radius (km); zero: there is none. Id is the
	// one shown so far, which stays until another is clearly nearer, and becomes the one returned.
	FVector4 NearestCyclone(const FVector& Here, uint64& Id) const;
	// The Sun and the storms at the time of the current maps.
	const weather::WeatherContext& GetContext() const { return Context; }
	// A sunlit place with the asked-for weather ("cumulus", "storm", "deck", "hurricane",
	// "front"), for screenshots; false if there is none right now.
	bool FindWeather(const FString& Kind, double& OutLatitudeDeg, double& OutLongitudeDeg) const;
	// A clear spot 60-120 km from a sunlit cumulonimbus area, on its sunward side so the
	// towers are lit from behind the viewer, and the bearing from there to the storm
	// (degrees clockwise from north).
	bool FindStormVantage(double& OutLatitudeDeg, double& OutLongitudeDeg, double& OutBearingDeg) const;
	// The clearest dark place a few hundred km from the auroral oval, on its equator side, and
	// the bearing from there to the curtains. Activity: the aurora's, 0..1.
	bool FindAuroraVantage(double Activity, double& OutLatitudeDeg, double& OutLongitudeDeg, double& OutBearingDeg) const;

	static constexpr int32 Width = 1024;
	static constexpr int32 Height = 512;
	static constexpr double UpdateInterval = 60.0;  // s of game time

	// Seasons offset for screenshots (PsWeather): added to UT when building, in days.
	double DayOffset = 0.0;

	virtual void BeginDestroy() override;

private:
	void Build(double Ut, TArray<uint8>& OutA, TArray<uint8>& OutB, weather::WeatherContext& OutContext) const;
	void Upload();
	UTexture2D* MakeTexture(const TCHAR* Name);

	TSharedPtr<weather::WeatherModel> Model;
	bool bHasClimate = false;

	UPROPERTY()
	TObjectPtr<UTexture2D> MapA;
	UPROPERTY()
	TObjectPtr<UTexture2D> MapB;

	TArray<uint8> PixelsA, PixelsB;
	weather::WeatherContext Context;
	double MapUt = -1e30;
	int32 BuildCount = 0;

	// The job in flight.
	UE::Tasks::FTask Job;
	bool bJobRunning = false;
	double JobUt = 0.0;
	TSharedPtr<TArray<uint8>> JobA, JobB;
	TSharedPtr<weather::WeatherContext> JobContext;
};
