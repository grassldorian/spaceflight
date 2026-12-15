#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "SiteActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class USpotLightComponent;
class USceneComponent;
class UStaticMesh;

namespace vessel
{
	class VesselModel;
}

// One model of a launch site, metres east, north and up from the middle of the pad.
struct FSitePiece
{
	FString Model;
	FVector Place = FVector::ZeroVector;
	double Yaw = 0.0;  // degrees, anticlockwise from above
	double Scale = 1.0;
	bool bOnRunway = false;    // Place is metres along the runway, left of it and above its paving (Planets/Runway.h)
};

// What Data/Sites/<name>.json holds.
struct PLANETSIM_API FSiteLayout
{
	TArray<FSitePiece> Pieces;  // rows already spread out
	TArray<FSitePiece> Plants;  // from Data/Sites/<name>_plants.json
	FVector Tower = FVector(-21.0, 0.0, 12.0);
	double Storey = 8.0;
	double TowerClearance = 4.0;  // its roof above the vessel's top, at least
	double ArmLength = 10.5;
	int32 HoldDowns = 4;
	double TrenchEnd = 62.0;    // from the middle of the pad to the trench's mouths, north and south
	double TrenchFloor = 1.0;
	// The ground map painted on the terrain (T_SiteGround): its middle, and how wide it is.
	FVector2D GroundCentre = FVector2D::ZeroVector;
	double GroundSize = 0.0;

	static bool Parse(const FString& Json, FSiteLayout& Out, FString& Error);
	static bool Load(const FString& Name, FSiteLayout& Out, FString& Error);
};

// The launch complex round ALaunchPadActor: only looked at (the pad's plate is what the vessel
// stands on). The service tower, its arms and the hold-down arms fit themselves to the vessel on
// the pad and swing back when it lifts off. AUniverseDirector moves it with the Earth.
UCLASS()
class PLANETSIM_API ASiteActor : public AActor
{
	GENERATED_BODY()

public:
	ASiteActor();

	void Setup(astro::BodyId InBody, double LatitudeRad, double LongitudeRad, const FString& LayoutName = TEXT("cape"));

	astro::BodyId GetBody() const { return Body; }
	const astro::Vec3d& GetBodyFixedPosition() const { return BodyFixedPosition; }
	const astro::Mat3d& GetBodyFixedAxes() const { return BodyFixedAxes; }

	// Builds the tower and the arms to suit this craft, standing with its lowest point on the pad
	// (null: a tower alone, for an empty pad).
	void FitTo(const vessel::VesselModel* Model);
	// Where the pad's trench comes out (world), and which way each end blows.
	void GetTrenchMouths(FVector (&OutPlace)[2], FVector (&OutWay)[2]) const;
	// The deluge nozzles on the launch table (world), and which way their water goes.
	static constexpr int32 DelugeNozzles = 8;
	void GetDelugeNozzle(int32 Index, FVector& OutPlace, FVector& OutWay) const;
	// Clearance: how far the vessel's lowest point is above the pad (m); beyond a hand's breadth
	// the arms let go, if nothing released them before. Dt: game seconds.
	void UpdateArms(double Clearance, double Dt);
	void Release() { bReleased = true; }
	// The hold-down arms are on the vessel the site was fitted to.
	bool IsHolding() const { return !bReleased && Retraction <= 0.0; }
	// 0: the arms hold the vessel, 1: they are back.
	void HideModel(const FString& Model);
	// Lamps, windows and floodlights come on as the Sun goes down; the red beacons blink. Seconds: any clock.
	void UpdateLights(double SunElevationDeg, double Seconds);
	double GetNightLevel() const { return NightLevel; }
	// For a camera that exposes for the evening sky (the menu's): a share of the lights' usual strength.
	void DimLights(double Share);
	double GetRetraction() const { return Retraction; }
	double GetTowerTop() const { return TowerTop; }
	int32 GetUmbilicalCount() const { return Umbilicals.Num(); }
	const FSiteLayout& GetLayout() const { return Layout; }
	// How high the Sun stands over the pad then (degrees).
	double SunElevation(double Ut) const;

	// The (first) such model's place in the world.
	bool FindPiece(const FString& Model, FTransform& OutWorld) const;
	// The same for every model: site metres -> this actor's space.
	static FTransform PieceTransform(const FVector& Place, double YawDegrees, double PitchDegrees = 0.0);

private:
	UStaticMesh* FindModel(const FString& Model) const;
	UInstancedStaticMeshComponent* GetInstances(const FString& Model);
	UInstancedStaticMeshComponent* AddMoving(const FString& Model);
	// A spotlight from one place to another (metres: east, north, up).
	USpotLightComponent* AddFlood(const FVector& From, const FVector& To, double Candelas, double Cone, double Reach, bool bShadows);
	void PlaceTowerLamps();
	UInstancedStaticMeshComponent* NewInstances(UStaticMesh* Mesh, const FString& Model);
	void PlaceArms();

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;
	UPROPERTY()
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> Fixed;
	// The tower and what hangs on it: remade for each vessel.
	UPROPERTY()
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> Moving;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Lamps;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Beacons;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Windows;
	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> Floods;
	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> TowerLamps;
	TArray<double> FloodCandelas;  // of each of Floods, by night
	double NightLevel = -1.0;
	double LightShare = 1.0;
	double BeaconLevel = -1.0;

	struct FArm
	{
		double Height = 0.0;  // of its floor, m above sea level
		double Reach = 0.0;   // the vessel's radius there
	};

	FSiteLayout Layout;
	TArray<FArm> Umbilicals;
	FArm CrewArm;
	bool bCrewArm = false;
	double BaseRadius = 0.0;  // of the vessel's foot
	double TowerTop = 0.0;
	double Retraction = 0.0;
	bool bReleased = false;
	double ShownRetraction = -1.0;

	astro::BodyId Body = astro::BodyId::Earth;
	astro::Vec3d BodyFixedPosition;
	astro::Mat3d BodyFixedAxes;
};
