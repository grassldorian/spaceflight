#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"

#include "Astro/Orbit.h"
#include "Astro/ReferenceFrame.h"
#include "Astro/Trajectory.h"
#include "Vessel/Craft.h"
#include "Vessel/PartDefinition.h"

#include <vector>

#include "UniverseDirector.generated.h"

class ACelestialBodyActor;
class AFxManager;
class AAuroraActor;
class ASkyActor;
class ALaunchPadActor;
class ASiteActor;
class UPostProcessComponent;
class AMapView;
class AVessel;
enum class ESasMode : uint8;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UPlanetWeather;
class UVolumetricCloudComponent;
class UPrimitiveComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UUniverseSubsystem;

namespace terrain
{
	class TerrainModel;
}

// What the navball's speed and prograde marker refer to.
enum class ENavSpeedMode : uint8
{
	Auto,     // surface low down, orbit higher up
	Surface,  // relative to the ground (rotating body)
	Orbit,    // relative to the body's centre (inertial)
	Target,   // relative to the target
};

// A target: a body or another vessel.
struct FNavTarget
{
	bool bValid = false;
	bool bIsBody = true;
	astro::BodyId Body = astro::BodyId::Moon;
	TWeakObjectPtr<AVessel> Vessel;
};

// Directions for the navball and SAS, as world (Unreal) unit vectors.
struct FNavVectors
{
	FVector Up = FVector::UpVector;
	FVector North = FVector::ForwardVector;
	FVector East = FVector::RightVector;
	FVector Prograde = FVector::ForwardVector;  // velocity in the speed mode
	FVector Normal = FVector::UpVector;         // orbit normal
	FVector RadialOut = FVector::UpVector;      // prograde x normal
	bool bHasManeuver = false;
	FVector Maneuver = FVector::ForwardVector;  // next node's burn (what is left of it while flying)
	bool bHasTarget = false;
	FVector Target = FVector::ForwardVector;    // towards the target
	double Speed = 0.0;                         // m/s in the speed mode
	ENavSpeedMode Mode = ENavSpeedMode::Orbit;  // resolved (never Auto)
};

// Air and surface around a vessel (from its centre of mass).
struct FAtmosphereState
{
	FVector AirVelocityWorld = FVector::ZeroVector;  // m/s relative to the body's rotating air and ground, world axes
	double Density = 0.0;        // kg/m^3
	double Pressure = 0.0;       // Pa
	double Temperature = 0.0;    // K
	double SpeedOfSound = 340.0; // m/s
	double Altitude = 0.0;       // m above the mean radius
	double SuttonGraves = 0.0;   // heating constant of the gas
	FVector BodyCentreWorld = FVector::ZeroVector;
	double BodyRadius = 0.0;     // m
	double SurfaceGravity = 9.81;
	bool bOcean = false;         // the body has oceans (Earth; the launch pad has its own collision)
	// The body's surface (null: a smooth sphere at BodyRadius) and the rotation from
	// frame-local axes (astro convention) to the body's body-fixed axes.
	const terrain::TerrainModel* Terrain = nullptr;
	astro::Mat3d LocalToBodyFixed;
	double SurfaceAltitude = 0.0;  // m above the ground or sea below
};

// Runs AUniverseDirector's post-physics work (TG_PostPhysics).
UCLASS()
class PLANETSIM_API UUniversePostPhysicsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUniversePostPhysicsComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
};

// Owns the reference frame the Unreal world is expressed in (astro::ReferenceFrame)
// and all vessels. Each frame:
//  - pre-physics: gives every loaded vessel the frame's gravity/tidal/fictitious
//    acceleration (Chaos gravity is off);
//  - post-physics: advances universal time, re-centres the frame on the active
//    vessel, switches rotating <-> free-fall frames and SOI bodies, packs distant
//    vessels onto rails (Kepler orbits) and unpacks nearby ones, then places
//    planets, the launch pad, the sun light and the sky atmosphere.
// During on-rails time warp the frame origin is the active vessel's own orbit and
// SOI changes are found at their exact times (astro::FindSoi*Time).
// Vessel states always refer to the vessel's centre of mass.
UCLASS()
class PLANETSIM_API AUniverseDirector : public AActor
{
	GENERATED_BODY()

public:
	AUniverseDirector();

	// Sets up the frame at a launch site and spawns Earth, Moon and the pad.
	void InitializeAtLaunchSite(double LatitudeDeg, double LongitudeDeg);

	// --- Vessels
	// Spawns a craft (Data/Crafts/<Name>.craft.json) standing on the pad and makes it active.
	AVessel* SpawnVesselOnPad(const FString& CraftName);
	// Puts the active plane on its wheels on the runway, at its western end, nose east.
	void PlaceActivePlaneOnRunway();
	// In level flight eastwards over the runway, wheels up: height over the ground (m), speed (m/s).
	void PlaceActivePlaneInFlight(double HeightAboveGround, double Speed);
	// The same, this far (m) before the runway's marks on its way down, wheels and flaps down.
	void PlaceActivePlaneOnApproach(double Out = 5000.0);
	// A fresh plane of the same kind next frame: on the runway, in the air or about to land.
	enum class EPlaneStart : uint8 { Runway, Air, Approach };
	void RestartPlane(EPlaneStart Start);
	// Spawns a loaded vessel from a craft with the given actor transform (used for staging).
	AVessel* SpawnVesselFromCraft(const vessel::PartCatalog& Catalog, vessel::Craft Craft, const FTransform& Transform);
	// The vessel flown and looked at.
	void SetActive(AVessel* Vessel);
	void DestroyVessel(AVessel* Vessel);
	void SwitchToVessel(AVessel* Vessel);
	void SwitchToAdjacentVessel(int32 Direction);
	// Removes every vessel and launches the craft again from the pad.
	void RelaunchCraft();
	AVessel* GetActiveVesselActor() const { return ActiveVesselActor; }
	const TArray<TObjectPtr<AVessel>>& GetVessels() const { return Vessels; }
	int32 GetPackedVesselCount() const;

	// --- Queries
	double GetUniversalTime() const;
	// What a vessel that nothing pushes does (m/s^2, world): gravity, and what the turning frame adds.
	FVector GetFreeAcceleration(const AVessel& Vessel) const;
	const astro::ReferenceFrame& GetFrame() const { return Frame; }
	astro::BodyId GetReferenceBody() const { return Frame.Body(); }
	UPrimitiveComponent* GetActiveVessel() const;
	// Active vessel centre of mass relative to the reference body (BCI), m and m/s.
	astro::StateVector GetActiveVesselState() const;
	astro::FrameState GetActiveVesselFrameState() const;
	astro::Orbit GetActiveVesselOrbit() const;
	double GetActiveVesselAltitude() const;
	// Height above the ground or sea directly below (radar altitude), m.
	double GetActiveVesselSurfaceAltitude() const;
	double GetActiveVesselSurfaceSpeed() const;
	// A body's surface, or null for a smooth sphere.
	const terrain::TerrainModel* GetTerrain(astro::BodyId Body) const;
	ACelestialBodyActor* GetBodyActor(astro::BodyId Body) const;
	// Earth's weather and its volumetric cloud layer.
	UPlanetWeather* GetWeather() const { return Weather; }
	UVolumetricCloudComponent* GetClouds() const { return Clouds; }
	class UPlanetClouds* GetNearClouds() const { return NearClouds; }
	UMaterialInstanceDynamic* GetCloudMaterial() const { return CloudMaterial; }
	// How much the volumetric clouds are drawn (0..1; they hand over to the far cloud shell high up).
	float GetVolumetricCloudFade() const { return VolumetricCloudFade; }
	ASkyActor* GetSky() const { return Sky; }
	AAuroraActor* GetAurora() const { return Aurora; }
	// Bodies farther than this are drawn in scaled space (m); a test hook.
	double GetRenderDistance() const { return RenderDistance; }
	void SetRenderDistance(double Meters) { RenderDistance = Meters; UpdateScene(); }
	// Where the player's camera is (world), or the active vessel if there is no camera yet.
	FVector GetCameraLocation() const;
	FVector GetSunDirection() const;  // towards the Sun, world axes
	double GetEclipseHere() const { return EclipseHere; }
	double GetEclipseShare() const { return EclipseShare; }
	bool IsSunShadowed() const;  // whether some body's shadow is being drawn
	bool AreCloudShadowsDrawn() const;  // whether the Sun's light function draws the cloud layer's shadows
	bool IsCloudShadowMapOn() const;    // the engine's cloud shadow map (kept off: the light function draws them)
	double GetSpaceSunlight() const { return SpaceSunlight; }  // 1: the camera is in sunlight above the air; 0: in air or shadow
	double GetAirSunlight() const { return AirSunlight; }      // 1: the camera is low in Earth's air by day
	// Sets a scalar of MPC_PlanetSim (look constants shared by the materials, e.g. CityLights).
	void SetWorldParameter(FName Name, float Value);
	// Metres from a world position down to the ground (or sea) of the current body.
	double GetHeightAboveGround(const FVector& WorldLocation) const;
	// Any vessel: the body it orbits and its state relative to that body.
	astro::BodyId GetVesselBody(const AVessel* Vessel) const;
	astro::StateVector GetVesselState(const AVessel* Vessel) const;
	double GetAmbientPressure(const AVessel* Vessel) const;
	FAtmosphereState GetAtmosphereState(const AVessel* Vessel) const;
	// A vessel lost its last part. The active one stays as a wreck (relaunch or load).
	void OnVesselDestroyed(AVessel* Vessel, const FString& Message);
	// Unit vector away from the reference body's centre at a world location.
	FVector GetLocalUp(const FVector& WorldLocation) const;
	// Converts a direction in BCI axes to a world (Unreal) direction.
	FVector BciDirectionToWorld(const astro::Vec3d& Direction) const;
	bool IsOnRails() const { return bOnRails; }
	bool IsCrashed() const { return bCrashed; }
	int32 GetSoiTransitionCount() const { return SoiTransitions; }
	const FString& GetStatusMessage() const { return StatusMessage; }
	// Ground and clouds are there: what a loading screen waits for.
	bool IsSceneReady() const;
	UUniversePostPhysicsComponent* GetPostPhysicsComponent() const { return PostPhysics; }

	// Converts a world (Unreal) location or direction to BCI.
	FVector BciToWorld(const astro::Vec3d& BciPosition) const;
	astro::Vec3d WorldDirectionToBci(const FVector& Direction) const;

	// --- Time warp
	int32 GetWarpIndex() const;
	double GetWarpRate() const;
	// Returns false (and sets the status message) if the level isn't allowed now.
	bool RequestWarpIndex(int32 Index);
	// On-rails warp that stops exactly at Ut.
	bool WarpTo(double Ut);
	double GetWarpTarget() const { return WarpTargetUt; }

	// --- Trajectory and maneuver nodes (active vessel)
	// Patched-conic prediction with the active vessel's nodes, refreshed a few
	// times a second and whenever the nodes change.
	const std::vector<astro::TrajectoryPatch>& GetActiveTrajectory() const;
	void InvalidateTrajectory() { TrajectoryAge = 1.0e9; }
	// Burn vector of a vessel's node in inertial (BCI) axes: the node's delta-v
	// applied to the predicted state just before it. While the node autopilot is
	// flying node 0, this is what is left of that burn.
	bool GetNodeBurnVector(const AVessel* Vessel, int32 NodeIndex, astro::Vec3d& OutBci) const;
	// Next encounter with the target body (or the Moon) on the active trajectory.
	TOptional<astro::Encounter> GetActiveEncounter() const;
	// Adds an empty node to the active vessel at Ut; returns its index.
	int32 AddNodeAt(double Ut);
	// Planners. Each adds a node to the active vessel, or sets the status message
	// to say why it can't.
	bool PlanCircularizeAtApsis(bool bApoapsis);
	bool PlanTransferToBody(astro::BodyId Target, double PeriapsisAltitude);
	// Re-aims the current encounter (a burn DelaySeconds from now). True without a node when
	// it is already on course.
	bool PlanCourseCorrection(double PeriapsisAltitude, double DelaySeconds = 120.0);
	// Circularizes at the periapsis inside the encounter's SOI (or the current orbit's).
	bool PlanCapture();
	// Starts the node autopilot on the active vessel.
	bool ExecuteNextNode();
	// Warps until shortly before the next node's burn starts.
	bool WarpToNextNode();

	// --- Navigation and target
	ENavSpeedMode GetNavSpeedModeSetting() const { return NavSpeedMode; }
	void SetNavSpeedMode(ENavSpeedMode Mode) { NavSpeedMode = Mode; }
	void CycleNavSpeedMode();
	FNavVectors GetNavVectors(const AVessel* Vessel) const;
	bool GetSasDirection(const AVessel* Vessel, ESasMode Mode, FVector& OutWorld) const;
	const FNavTarget& GetTarget() const { return Target; }
	void SetTargetBody(astro::BodyId Body);
	void SetTargetVessel(AVessel* Vessel);
	void ClearTarget() { Target = FNavTarget(); }
	FString GetTargetName() const;
	// Target state relative to a body (BCI); false without a target.
	bool GetTargetState(astro::BodyId RelativeTo, astro::StateVector& OutState) const;

	// --- Map view
	void ToggleMap() { SetMapActive(!bMapActive); }
	void SetMapActive(bool bActive);
	bool IsMapActive() const { return bMapActive; }
	AMapView* GetMapView() const { return MapView; }
	// Particle effects for the world.
	ASiteActor* GetSite() const { return Site; }
	// How far a vessel's lowest point is above the pad (m), and how far it is from the pad's middle.
	bool GetPadClearance(const AVessel& Vessel, double& OutAbove, double& OutAside) const;
	// The launch table's hold-down arms are on it; they stay there until told to let go.
	bool IsHeldByPad(const AVessel& Vessel) const;
	void ReleaseFromPad();
	AFxManager* GetFx() const { return Fx; }

	// --- Saves: Saved/Saves/<Name>.json
	bool SaveGame(const FString& Name);
	bool LoadGame(const FString& Name);
	static FString GetSavePath(const FString& Name);
	// Where saves are kept; empty for Saved/Saves (tests keep theirs apart from the player's).
	static void SetSaveDirectory(const FString& Directory);

	// --- Cheats and test hooks
	void PlaceActiveVesselInOrbit(double AltitudeMeters);
	void PlaceActiveVesselOnLunarTransfer();
	// Reentry: altitude (m) above the surface, inertial speed (m/s) and flight-path
	// angle (degrees, negative descending), eastwards, heat shield first, SAS retrograde.
	// NoseDeg: between its nose and the way it moves through the air; 180: heat shield first.
	void PlaceActiveVesselOnReentry(double Speed, double FlightPathDeg, double Altitude, double NoseDeg = 180.0);
	// Moves the clock on to when the Sun stands that high over the pad (rising or setting), on a day with
	// less cloud than that (0: any). Whoever is there has to be put in place again.
	bool AdvanceToSun(double ElevationDeg, bool bMorning, double MaxCover);
	// The same over any place on Earth (latitude and longitude in degrees).
	bool AdvanceToSunAt(double LatitudeDeg, double LongitudeDeg, double ElevationDeg, bool bMorning, double MaxCover);
	// Hovers the active vessel at rest above a body's surface (latitude and longitude in
	// degrees, height above the ground in m), upright, in the body's rotating frame.
	void PlaceActiveVesselAboveSurface(astro::BodyId Body, double LatitudeDeg, double LongitudeDeg, double HeightAboveGround);
	// A circular parking orbit around the current planet whose plane contains the
	// departure direction of the next transfer window to Target (what a launch timed
	// for the window gives). False if there is no window.
	bool PlaceActiveVesselInParkingOrbitFor(astro::BodyId Target, double AltitudeMeters);
	// On a hyperbolic approach to a body: excess speed (m/s), periapsis altitude (m) and
	// distance from its centre (m), in the body's equatorial plane, eastwards.
	void PlaceActiveVesselOnApproach(astro::BodyId Body, double ExcessSpeed, double PeriapsisAltitude, double Distance);
	// Advances universal time on rails, handling SOI and low-altitude events. Only valid on rails.
	void AdvanceOnRails(double Seconds);

	// Called by UUniversePostPhysicsComponent.
	void PostPhysicsTick(float DeltaSeconds);

	// Sets the status line shown on the HUD.
	void SetStatusMessage(const FString& Message) { StatusMessage = Message; }

	// Craft relaunched by RelaunchCraft.
	FString LaunchCraftName = TEXT("Orbiter2");

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UUniverseSubsystem* GetUniverse() const;
	void RegisterPhysicsBody(UPrimitiveComponent* Body);
	void UnregisterPhysicsBody(UPrimitiveComponent* Body);
	void ManageFrame();
	void ApplyFrame(const astro::ReferenceFrame& NewFrame);
	void EnterRails();
	void ExitRails();
	void PackVessel(AVessel* Vessel);
	void UnpackVessel(AVessel* Vessel);
	void PackAllExceptActive();
	void UpdateVessels();
	// Places a body so its centre of mass has the given frame-local state.
	void PlaceBody(UPrimitiveComponent* Body, const astro::FrameState& CentreOfMass, const FQuat& Rotation);
	// At rest over the ground there, or flying east: Height is its centre of mass's.
	// Path, Nose: degrees over the horizon.
	void PlaceActivePlane(const astro::Vec3d& Direction, double Height, double Speed, double Path = 0.0, double Nose = 0.0);
	void CheckForCrash();
	void UpdateScene();
	// Lowest altitude for on-rails warp: the top of the atmosphere, or clear of the highest ground.
	double RailsMinAltitude(astro::BodyId Body) const;
	// Sets the sky atmosphere up for a body (Earth or Mars).
	void ConfigureAtmosphere(astro::BodyId Body);
	void SetupWeather();
	void UpdateClouds(double Ut, bool bAtmosphereVisible);
	// How far ahead trajectories are predicted.
	static astro::TrajectorySettings PredictionSettings();
	// Spawns a vessel straight onto rails (used when loading a save).
	AVessel* SpawnPackedVessel(const vessel::PartCatalog& Catalog, vessel::Craft Craft, astro::BodyId Body, const astro::StateVector& State,
		const astro::Quatd& AttitudeBci);
	// State just before node NodeIndex on a trajectory, if the prediction reaches it.
	static bool StateBeforeNode(const std::vector<astro::TrajectoryPatch>& Patches, int32 NodeIndex, astro::StateVector& OutState);

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UUniversePostPhysicsComponent> PostPhysics;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UDirectionalLightComponent> SunLight;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UDirectionalLightComponent> ShineLight;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UPostProcessComponent> EclipseAir;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> EclipseAirMaterial;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<USkyAtmosphereComponent> Atmosphere;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<USkyLightComponent> SkyLight;

	UPROPERTY()
	TObjectPtr<UVolumetricCloudComponent> Clouds;

	// Our own clouds near the camera (ps.NewClouds); the engine's then only light the sky.
	UPROPERTY()
	TObjectPtr<class UPlanetClouds> NearClouds;

	UPROPERTY()
	TObjectPtr<UPlanetWeather> Weather;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> PlanetParameters;

	float VolumetricCloudFade = 0.0f;
	// The clouds' drift (body-fixed km, wrapped) and the UT it was last advanced to.
	FVector CloudDriftKm = FVector::ZeroVector;
	FVector CloudWindDirection = FVector(1.0, 0.0, 0.0);
	// The tropical cyclone the clouds draw finer than the maps do (UPlanetWeather::NearestCyclone).
	FVector4 CloudCyclone = FVector4(0.0, 0.0, 0.0, 0.0);
	uint64 CloudCycloneId = 0;
	FVector GroundWindWorld = FVector::ZeroVector;  // cm/s at the ground where the camera is: what smoke drifts with
	double CloudDriftUt = -1.0;
	bool bCityLightsSet = false;
	// How much of the Sun the camera sees, smoothed (bodies, the vessel, air and cloud in the way).
	double SunInView = 1.0;
	double SpaceSunlight = 0.0;
	double AirSunlight = 0.0;
	void UpdateSunView();
	// Eclipses, night behind a moon without air, moonlight and earthshine (Shaders/Public/SunShadow.ush).
	void UpdateSunShadows(double Ut, bool bAtmosphereVisible);
	double EclipseHere = 1.0;   // how much of daylight the air around the camera has left
	double EclipseShare = 1.0;  // how much of the Sun the Moon leaves there
	float FullSunlight = 0.0f;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SunShadowMaterial;
	// M_SunShadow plus the cloud layer's shadows (Tools/Content/make_clouds.py), while the layer is drawn.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SunCloudsMaterial;
	bool bSunCloudsLoaded = false;
	bool bBodyShadow = false;  // some body's shadow is in the light function
	bool bCloudErrorLogged = false;
	bool bCloudMaterialAttached = false;
	FString CloudReadiness;
	float CloudLogTimer = 0.0f;

	UPROPERTY()
	TArray<TObjectPtr<ACelestialBodyActor>> Bodies;

	UPROPERTY()
	TObjectPtr<ALaunchPadActor> LaunchPad;

	// The launch complex round it.
	UPROPERTY()
	TObjectPtr<ASiteActor> Site;
	TWeakObjectPtr<AVessel> SiteVessel;  // the one its tower was built for
	double SiteTime = 0.0;

	UPROPERTY()
	TObjectPtr<AMapView> MapView;

	UPROPERTY()
	TObjectPtr<AFxManager> Fx;

	UPROPERTY()
	TObjectPtr<ASkyActor> Sky;

	UPROPERTY()
	TObjectPtr<AAuroraActor> Aurora;

	double RenderDistance = 1.0e9;  // m, see UniverseDirectorPrivate::MaxRenderDistance
	astro::BodyId AtmosphereBody = astro::BodyId::Earth;
	float AtmosphereHaze = 8.0f;  // what the sky has
	float HazeHere = 8.0f;        // what the weather at the camera asks for
	double UnderDeck = 0.0;       // 1: the camera is under a deck of low clouds

	UPROPERTY()
	TArray<TObjectPtr<AVessel>> Vessels;

	UPROPERTY()
	TObjectPtr<AVessel> ActiveVesselActor;

	TArray<TWeakObjectPtr<UPrimitiveComponent>> PhysicsBodies;

	astro::ReferenceFrame Frame;
	// The camera follows later in the frame than the world moves: where it was before the last move, and where
	// that place is now (GetCameraLocation).
	FVector CameraBeforeMove = FVector::ZeroVector;
	FVector CameraAfterMove = FVector::ZeroVector;
	uint64 WorldMovedAt = 0;
	astro::Vec3d LaunchSiteBodyFixed;
	astro::Mat3d LaunchSiteAxes;

	bool bOnRails = false;
	bool bCrashed = false;
	int32 SoiTransitions = 0;
	astro::BodyId LastExitedBody = astro::BodyId::Sun;
	double LastExitTime = -1.0e300;
	FString StatusMessage;
	double WarpTargetUt = -1.0;

	bool bMapActive = false;
	ENavSpeedMode NavSpeedMode = ENavSpeedMode::Auto;
	FNavTarget Target;

	// Active-vessel trajectory cache.
	mutable std::vector<astro::TrajectoryPatch> Trajectory;
	mutable double TrajectoryAge = 1.0e9;  // real seconds since computed
	mutable TWeakObjectPtr<const AVessel> TrajectoryVessel;
	mutable uint32 TrajectoryNodeRevision = 0;
	mutable double TrajectoryUt = 0.0;
};
