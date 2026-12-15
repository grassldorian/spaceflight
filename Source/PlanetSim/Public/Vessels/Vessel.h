#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"

#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"
#include "Astro/Trajectory.h"
#include "Flight/VesselAutopilot.h"
#include "Vessel/Aerothermal.h"
#include "Vessel/VesselModel.h"
#include "Vessels/PartModels.h"
#include "Vessels/VesselAirplane.h"

#include "Vessel.generated.h"

class AUniverseDirector;
class FManeuverAutopilot;
class UVesselFxComponent;
class UMaterialInstanceDynamic;
class UOrbitCameraComponent;
class UProceduralMeshComponent;

// What SAS points the nose at. Prograde/retrograde follow the navball's speed
// mode (surface or orbital velocity).
enum class ESasMode : uint8
{
	Stability,  // hold the current attitude
	Prograde,
	Retrograde,
	Normal,
	AntiNormal,
	RadialOut,
	RadialIn,
	Maneuver,   // along the next maneuver node's burn
	Target,
	AntiTarget,
	Count
};

PLANETSIM_API const TCHAR* SasModeName(ESasMode Mode);

// A vessel: one rigid body built from a craft's parts (welded into a single
// procedural hull with one convex collision hull per part). VesselCore's model
// supplies mass properties, fuel flow, engines, staging, drag, parachutes and
// heating; this actor applies the resulting forces to Chaos. Decoupling, parts
// burning up or breaking on impact spawn new AVessel actors for the pieces.
// Surface contact is analytic against the body's sphere: Earth's surface is
// ocean (buoyancy and water drag; the launch pad has real collision), airless
// bodies are hard ground (spring-damper contact with friction, softer for legs).
//
// Controls when possessed: W/S pitch, A/D yaw, Q/E roll, Shift/Ctrl throttle,
// Z full, X cut, Space stage, T SAS, comma/period/slash warp, [ ] switch vessel,
// M map, R relaunch, H hangar, F5 quicksave, F9 quickload, F8 ascent autopilot,
// F6 400 km orbit, F7 lunar transfer, right mouse drag + wheel camera.
// A vessel with wings (GetAirplane) also flies by them, and then A/D roll and Q/E are the pedals.
UCLASS()
class PLANETSIM_API AVessel : public APawn
{
	GENERATED_BODY()

public:
	AVessel();

	// Builds the hull, collision and mass from a craft. Craft space maps to the
	// actor's component space (craft origin = actor origin, +z = actor up).
	void InitializeFromCraft(const vessel::PartCatalog& Catalog, vessel::Craft Craft);
	void SetDirector(AUniverseDirector* InDirector);

	UProceduralMeshComponent* GetHull() const { return Hull; }
	AUniverseDirector* GetDirector() const { return Director; }
	UVesselFxComponent* GetFx() const { return Fx; }
	UOrbitCameraComponent* GetCamera() const { return Camera; }
	const vessel::VesselModel& GetModel() const { return *Model; }
	const vessel::MassProperties& GetMassProperties() const { return MassProps; }
	FString GetVesselName() const;
	bool HasCommand() const;
	FVector GetCenterOfMassWorld() const;
	// Its wings, wheels and jets; null without wings.
	FVesselAirplane* GetAirplane() const { return Airplane.Get(); }

	// --- Controls
	float GetThrottle() const { return Throttle; }
	void SetThrottle(float Value) { Throttle = FMath::Clamp(Value, 0.0f, 1.0f); }
	// The most delta-v (m/s) the engines may give in the coming step: they cut off part way
	// through it. For the end of a burn, set every step; a big engine at its lowest throttle
	// can give more in one step than a small correction needs.
	void LimitNextBurn(double DeltaV) { BurnLimit = DeltaV; }
	// Rotation command about the vessel's local axes (-1..1): X yaw, Y pitch, Z roll.
	void SetRotationInput(const FVector& LocalInput) { RotationInput = LocalInput; }
	bool IsSasEnabled() const { return bSas; }
	void SetSasEnabled(bool bEnabled) { bSas = bEnabled; bHoldValid = false; }
	ESasMode GetSasMode() const { return SasMode; }
	// Also switches SAS on. Directional modes fall back to Stability when their
	// direction doesn't exist (no node, no target).
	void SetSasMode(ESasMode Mode);
	// SAS points the nose (+Z) along a world direction until cleared.
	void SetPointingTarget(const FVector& WorldDirection);
	void ClearPointingTarget() { bHasPointTarget = false; bHoldValid = false; }
	FVector GetNoseDirection() const;
	bool IsThrusting() const;
	// On the launch table its arms hold the vessel while the liquid engines come up to thrust, for
	// about three seconds. They let go once the thrust lifts it, and solids light then.
	static constexpr double EngineStartSeconds = 2.6;
	bool IsHeldDown() const { return bHeldDown; }
	const vessel::EngineStart& GetEngineStart() const { return EngineStart; }

	// --- Staging
	void ActivateNextStage();
	// Cuts every open (or opening) parachute, e.g. before a powered landing.
	void CutParachutes();

	// Landing legs: out or in (they take a few seconds). They come out by themselves on the way
	// down to the ground.
	void SetLegs(bool bDown);
	bool HasLegs() const;
	bool AreLegsDown() const;
	// What the key does: not while a plane stands on its wheels. Says so in the status line.
	void ToggleLegs();
	// Planes only.
	void StepFlaps(int32 Stops);
	void ToggleAirBrake();
	void ToggleParkingBrake();
	int32 GetNextStage() const { return Model ? Model->NextStage() : -1; }
	// True when every lit engine has run dry (or none is lit yet).
	bool AreEnginesStarved() const;
	// Remaining stages (vacuum delta-v), refreshed twice a second.
	const TArray<vessel::StageInfo>& GetStageInfo() const { return StageInfo; }
	double GetCurrentThrust() const { return LastThrust; }
	// How an engine's nozzles are turned by the gimbal now (part space).
	FQuat GetNozzleTurn(int32 PartIndex) const;

	// On the test stand the vessel is an engine that is held still and run by AEngineTestDirector.
	struct FEngineTest
	{
		double Fraction = 0.0;         // of full chamber pressure
		double AmbientPressure = 0.0;  // Pa round the nozzle
		double ExitPressure = 4.0e4;   // Pa, at full chamber pressure
		double JetRadius = 0.0;        // m, where the flow leaves the bell
		double Flow = 0.0;             // kg/s
		double Soot = 1.0;             // how dark the flame burns, against the usual
		astro::Vec3d Gimbal;           // rotation vector, part space, rad
		double WallRadius = 0.0;       // m, the altitude cell's diffuser round the flame (0: none)
		// The bucket under the stand, world (cm): the flame hits it there and leaves this way.
		bool bDeflected = false;
		FVector DeflectAt = FVector::ZeroVector, DeflectEnd = FVector::ZeroVector, DeflectWay = FVector::ForwardVector;
	};
	TOptional<FEngineTest> EngineTest;

	// Seconds to deliver DeltaV with the remaining stages (vacuum figures);
	// infinite if the vessel doesn't have that much.
	double EstimateBurnTime(double DeltaV) const;
	double GetTotalDeltaV() const;
	// Velocity change the engines gave during the last physics step: world (Unreal)
	// direction, length in m/s.
	FVector GetLastBurnDeltaV() const { return LastBurnDeltaV; }

	// --- Maneuver nodes, kept in time order
	const TArray<astro::ManeuverNode>& GetManeuverNodes() const { return ManeuverNodes; }
	// Each returns the node's index after sorting.
	int32 AddManeuverNode(const astro::ManeuverNode& Node);
	int32 SetManeuverNode(int32 Index, const astro::ManeuverNode& Node);
	void RemoveManeuverNode(int32 Index);
	void ClearManeuverNodes();
	// Changes whenever the nodes change (for caching predictions).
	uint32 GetNodeRevision() const { return NodeRevision; }

	// --- Flight conditions (last physics step)
	struct FFlightConditions
	{
		double DynamicPressure = 0.0;     // Pa
		double MaxDynamicPressure = 0.0;  // Pa since this vessel appeared
		double Mach = 0.0;
		double GForce = 0.0;              // non-gravitational acceleration / g0
		double PeakGForce = 0.0;
		double PeakHeatFlux = 0.0;        // W/m^2
		double HottestFraction = 0.0;     // hottest part temperature / its limit
		int32 HottestPart = INDEX_NONE;   // part index
		bool bSplashed = false;           // floating in water
		bool bLanded = false;             // resting on solid ground
		double AblatorUsed = 0.0;         // kg since this vessel appeared
	};
	const FFlightConditions& GetConditions() const { return Conditions; }
	// Removes parts (by part id) as destroyed, spawning whatever comes away as new
	// vessels. Reports to the director when nothing is left.
	void DestroyParts(const TArray<int32>& PartIds, const FString& Cause);

	// --- Autopilot
	void StartAscentAutopilot(double TargetAltitudeMeters);
	// Flies the first maneuver node.
	void StartManeuverAutopilot();
	void StopAutopilot();
	const IVesselAutopilot* GetAutopilot() const { return Autopilot.Get(); }
	const FManeuverAutopilot* GetManeuverAutopilot() const;

	// --- On-rails state (managed by AUniverseDirector)
	struct FRailsState
	{
		bool bPacked = false;
		astro::BodyId Body = astro::BodyId::Earth;
		astro::Orbit Orbit;
		astro::Quatd AttitudeBci;  // vessel axes in body-centred inertial axes
	};
	FRailsState Rails;
	// Pushes the current mass properties to the physics body.
	void ApplyMassProperties();
	// Turns physics back on after rails or packing.
	void ResumePhysics();
	// Debug: the Chaos particle's state as the game thread sees it.
	FString DescribePhysicsBody() const;

	virtual void Tick(float DeltaSeconds) override;

	// Console commands (~ console).
	UFUNCTION(Exec)
	void PsOrbit(float AltitudeKm);

	UFUNCTION(Exec)
	void PsMoon();

	UFUNCTION(Exec)
	void PsRelaunch();

	UFUNCTION(Exec)
	void PsWarp(int32 Index);

	UFUNCTION(Exec)
	void PsAscent(float TargetAltitudeKm);

	UFUNCTION(Exec)
	void PsSave(const FString& Name);

	UFUNCTION(Exec)
	void PsLoad(const FString& Name);

	// Plans a transfer to the Moon arriving at the given periapsis altitude.
	UFUNCTION(Exec)
	void PsMoonTransfer(float PeriapsisKm);

	UFUNCTION(Exec)
	void PsExecuteNode();

	UFUNCTION(Exec)
	void PsMap();

	UFUNCTION(Exec)
	void PsWarpToNode();

	// Puts the active vessel on a reentry path: 78 km up (or HeightKm), speed (m/s)
	// and flight-path angle (degrees, negative = descending), heat shield first; or with its nose
	// NoseDeg off the way it moves (90 broadside, 360 nose first), for trying the glow on any craft.
	UFUNCTION(Exec)
	void PsReentry(float Speed, float FlightPathDeg, float HeightKm = 0.0f, float NoseDeg = 0.0f);

	// Relaunches with another craft (Data/Crafts/<Name>.craft.json).
	UFUNCTION(Exec)
	void PsCraft(const FString& Name);

	// Fires the next stage (same as Space).
	UFUNCTION(Exec)
	void PsStage();

	// Sets the throttle, 0..1.
	UFUNCTION(Exec)
	void PsThrottle(float Value);

	// Holds the stick over, -1..1 each (0 0 0: let go).
	UFUNCTION(Exec)
	void PsTurn(float Pitch, float Yaw, float Roll);

	// Places the flight camera: distance (m), pitch and yaw (degrees).
	UFUNCTION(Exec)
	void PsCamera(float Distance, float Pitch, float Yaw);

	// Moves the camera's focus along the vessel (m, negative towards the engines).
	UFUNCTION(Exec)
	void PsCameraFocus(float Meters);

	// Cuts the parachutes.
	UFUNCTION(Exec)
	void PsCutChute();

	// Landing legs out (1) or in (0).
	UFUNCTION(Exec)
	void PsLegs(int32 Out);

	// Planes: flaps 0 (up), 1 or 2, air brake, wheel brakes (0..1), parking brake, stability help (-1: leave it).
	UFUNCTION(Exec)
	void PsPlane(int32 Flaps, int32 AirBrake, float WheelBrake, int32 ParkingBrake, int32 Help);

	// Puts a plane in level flight at this height over the ground (m) and speed (m/s), wheels up.
	UFUNCTION(Exec)
	void PsFly(float HeightMeters, float Speed);
	// Planes: about to land, this far (m) from the runway.
	UFUNCTION(Exec)
	void PsApproach(float DistanceMeters = 5000.0f);

	// Planes: 0 behind it, 1 from the cockpit, 2 free.
	UFUNCTION(Exec)
	void PsView(int32 View);

	// From the cockpit: look this far round (deg, + right) and up (deg, - down), as the stick's hat does.
	UFUNCTION(Exec)
	void PsLookAround(float YawDeg, float PitchDeg);

	// Graphics preset: 0 Low, 1 Medium, 2 High, 3 Epic.
	UFUNCTION(Exec)
	void PsQuality(int32 Level);

	// Shows the weather some days ahead (or behind): seasons and storms, for screenshots.
	UFUNCTION(Exec)
	void PsWeather(float DayOffset);

	// Moves the clock to when the Sun next stands that high over the launch pad (rising if Morning is above 0, else
	// setting) and puts the craft back on it. With MaxCover above 0: on a day when less of the sky is clouded than that.
	UFUNCTION(Exec)
	void PsPadTime(float SunElevationDeg, float Morning, float MaxCover);

	// Hangs the vessel in the air by the launch site, so many metres east, north and up from the pad.
	UFUNCTION(Exec)
	void PsSite(float East, float North, float Up);

	// Aurora from 0 (quiet) to 1 (a great storm); below 0: what the time says.
	UFUNCTION(Exec)
	void PsAurora(float Activity);

	// Moves the clock to the next eclipse (solar, total or lunar) plus some minutes, and the vessel to the
	// middle of the shadow (on the Earth, or above the Moon's near side) at this height.
	UFUNCTION(Exec)
	void PsEclipse(const FString& Kind, float HeightMeters, float MinutesLater);

	// Takes the vessel to a sunlit place with that weather (cumulus, storm, deck, front,
	// hurricane), or to a clear, dark one by the aurora ("aurora"), HeightMeters above the ground and OffsetKm south of it (to look at it).
	UFUNCTION(Exec)
	void PsGoToWeather(const FString& Kind, float HeightMeters, float OffsetKm);

	// Sets a scalar parameter of the volumetric cloud material (Extinction, Albedo,
	// MultiScattering, MultiScatteringOcclusion, MultiScatteringEccentricity) for tuning without recompiling shaders.
	// Dev aid: turn the camera to look towards a compass bearing (degrees from north).
	UFUNCTION(Exec)
	void PsCameraBearing(float BearingDeg);

	// Dev aid: a look constant shared by the planet materials (MPC_PlanetSim), e.g. CityLights.
	UFUNCTION(Exec)
	void PsWorldParam(const FString& Name, float Value);

	UFUNCTION(Exec)
	void PsCloudParam(const FString& Name, float Value);

	// Puts the vessel in a 300 km parking orbit lined up with the next transfer window to a planet ("Mars").
	UFUNCTION(Exec)
	void PsParking(const FString& BodyName);

	// Hovers the vessel at rest above the Moon: latitude, longitude (degrees) and height above the ground (m).
	UFUNCTION(Exec)
	void PsLand(float LatitudeDeg, float LongitudeDeg, float HeightMeters);

	// Hovers the vessel above a body where it is afternoon, the Sun SunElevationDeg above the horizon.
	UFUNCTION(Exec)
	void PsLandSunlit(const FString& BodyName, float SunElevationDeg, float HeightMeters);

	// Moves the clock on to an afternoon when the Sun is SunElevationDeg high over that place on Earth
	// (with less cloud than MaxCover there; 0: any), and hovers the vessel above it.
	UFUNCTION(Exec)
	void PsLandLit(float LatitudeDeg, float LongitudeDeg, float SunElevationDeg, float HeightMeters, float MaxCover = 0.0f);

	// Hovers the vessel at rest above any body: "PsLandOn Mars 18.4 77.5 500".
	UFUNCTION(Exec)
	void PsLandOn(const FString& BodyName, float LatitudeDeg, float LongitudeDeg, float HeightMeters);

	// Turns the flight camera to look past the vessel towards a body: "PsLook Mars" or
	// "PsLook Mars 14" to put the body 14 degrees to the side of the vessel.
	UFUNCTION(Exec)
	void PsLook(const FString& BodyName, float OffsetDeg);

private:
	void RebuildHull();
	void HandleInput(class APlayerController* Controller, float RealDeltaSeconds);
	void HandleFlightKeys(class APlayerController* PlayerController, float RealDeltaSeconds);
	// Drag, parachutes, heating; returns the non-gravitational force applied (N, world).
	FVector UpdateAerodynamics(double Dt, TArray<int32>& OutDestroyed, TArray<FString>& OutCauses);
	void UpdateHoldDown(double Dt, double Pressure);
	// Water and ground contact; returns the force applied (N, world).
	FVector UpdateSurfaceContact(double Dt, TArray<int32>& OutDestroyed, TArray<FString>& OutCauses);
	void UpdateCanopies(const struct FAtmosphereState& Air);
	// Heat glow, and soot and char that build up on the surface (engines blacken as
	// they burn, hot skin chars); GameSeconds is the flight time since the last call.
	void UpdateHeatGlow(float GameSeconds);
	// Spawns pieces split off this vessel with its motion (and an optional push apart).
	void SpawnPieces(TArray<vessel::Craft> Pieces, const FVector& Velocity, const FVector& AngularVelocity, const FVector& CentreBefore,
		const FTransform& Transform, double Impulse);
	void UpdateControl(double Dt, astro::Vec3d& OutGimbalCommand, FVector& OutWheelTorqueWorld);
	int32 FindPartIndex(int32 PartId) const;

	UPROPERTY(VisibleAnywhere, Category = "Vessel")
	TObjectPtr<UProceduralMeshComponent> Hull;

	UPROPERTY(VisibleAnywhere, Category = "Vessel")
	TObjectPtr<UOrbitCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere, Category = "Vessel")
	TObjectPtr<UVesselFxComponent> Fx;

	UPROPERTY()
	TObjectPtr<AUniverseDirector> Director;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;
	// Which part (index) each of them is on: a modelled part has several.
	TArray<int32> MaterialParts;
	// The models of fixed parts; their sections of the hull are hidden.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PartModels;
	// How hot each engine's nozzle is, 0..1 of its nozzleTemperature, by part id.
	TMap<int32, float> NozzleHeat;

	// By part index: what moves on it (PartModels keeps it alive).
	struct FMovingPart
	{
		PlanetSim::FPartPieces Pieces;
		double Wanted = 0.0;  // legs: how far the ground pushes the foot in (m)
		double Pushed = 0.0;
		astro::Vec3d Turn;    // engines: how the nozzles stand now (rotation vector, part space, rad)
	};
	TMap<int32, FMovingPart> Moving;
	void UpdateNozzles(double Dt);
	double LastLegAltitude = -1.0;
	void UpdateLegs(double Dt);
	TUniquePtr<FVesselAirplane> Airplane;
	// Wings, jets and wheels; returns the force (N, world).
	FVector UpdateAirplane(double Dt);
	void HandlePlaneKeys(class APlayerController* PlayerController);
	// The flight stick (Flight/FlightStick): planes, and rockets too.
	void HandleStick(float RealDeltaSeconds);
	float StickLever = -1.0f;     // where its throttle lever last was; it takes over when it moves
	uint32 StickButtons = ~0u;    // held last time (all: nothing counts as pressed at first)
	bool bStickBrake = false, bStickLook = false;
	float HeldWheelBrake = 0.0f;  // PsPlane
	// Soot and char (0..1) by part id; it only ever builds up.
	TMap<int32, float> PartChar;
	// Where the air has been heating the craft from (its own space); shorter than 1 when it came from all sides.
	FVector HeatFrom = FVector::ZeroVector;
	float GlowGameSeconds = 0.0f;

	TUniquePtr<vessel::VesselModel> Model;
	vessel::MassProperties MassProps;
	TArray<vessel::StageInfo> StageInfo;
	float StageInfoTimer = 0.0f;

	float Throttle = 0.0f;
	bool bHeldDown = false;
	double StartTime = 0.0;  // s since the engines were lit on the pad
	vessel::EngineStart EngineStart;
	FVector RotationInput = FVector::ZeroVector;
	FVector HeldInput = FVector::ZeroVector;  // PsTurn
	bool bSas = true;
	ESasMode SasMode = ESasMode::Stability;
	bool bHasPointTarget = false;
	FVector PointTarget = FVector::UpVector;
	bool bHoldValid = false;
	FQuat HoldAttitude = FQuat::Identity;
	double LastThrust = 0.0;
	FVector LastBurnDeltaV = FVector::ZeroVector;
	double BurnLimit = UE_DOUBLE_BIG_NUMBER;

	TArray<astro::ManeuverNode> ManeuverNodes;
	uint32 NodeRevision = 0;

	TUniquePtr<IVesselAutopilot> Autopilot;
	bool bManeuverAutopilot = false;

	// Aerodynamics and contact.
	std::vector<vessel::DragCube> DragCubes;
	bool bDragDirty = true;
	TArray<TArray<FVector>> PartContactPoints;  // per part, component space (cm)
	TSet<int32> TouchingParts;                  // part ids touching water or ground last step
	FFlightConditions Conditions;
	float GlowTimer = 0.0f;

	UPROPERTY()
	TMap<int32, TObjectPtr<UProceduralMeshComponent>> Canopies;  // by parachute part id
	TMap<int32, float> CanopyInflation;                          // what each is built for
};
