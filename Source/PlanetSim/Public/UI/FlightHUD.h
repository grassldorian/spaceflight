#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"
#include "UI/Navball.h"

#include "FlightHUD.generated.h"

class AUniverseDirector;
class AVessel;
class SHudLayer;
struct FSlateFontInfo;

// The flight UI, laid out anew each frame as immediate-mode widgets and painted by a Slate layer
// (UI/HudDraw.h) in the menus' style (PlanetSimUi), so it follows the interface size:
//  - top middle: date and time warp; status messages;
//  - top left: the vessel and its orbit, flight conditions, target, parachutes, legs;
//  - bottom left: the staging stack and propellants (flight view) or the tracking
//    list of vessels and bodies (map view);
//  - bottom middle: speed and altitude, the navball with throttle and fuel round it, SAS modes;
//  - top right: the planners and the maneuver node editor;
//  - along the bottom: the keys;
//  - map view: predicted orbits (patched conics), apsides, encounters, nodes
//    with drag handles; click an orbit to add a node.
// F1 hides the UI, F3 shows frame debug info.
UCLASS()
class PLANETSIM_API APlanetSimFlightHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	int32 GetSelectedNode() const { return SelectedNode; }

	// Shows or hides the flight UI (same as F1).
	UFUNCTION(Exec)
	void PsHud(int32 bShow) { bShowUi = bShow != 0; }

	// Dev aid: writes what feeds the nav ball to Saved/Logs/navball.csv, every frame for that many seconds.
	UFUNCTION(Exec)
	void PsNavLog(float Seconds);

private:
	// --- Immediate-mode widgets. Positions are in HUD units; texts stand on the line At.Y.
	bool BeginPaint();
	bool IsMouseIn(const FVector2D& At, const FVector2D& Size) const;
	void Panel(const FVector2D& At, const FVector2D& Size);
	void Divider(const FVector2D& At, double Width);
	bool Button(const FVector2D& At, const FVector2D& Size, const FString& Label, bool bActive = false, bool bEnabled = true,
		TOptional<PlanetSimNavball::EMarker> Sign = {});
	void Caption(const FString& Label, const FVector2D& At, double Share = 0.0);
	// A figure with its unit small behind it. Share 1: the figure ends at At and the unit follows, so neither moves as digits come and go.
	void Figure(const FString& Value, const FVector2D& At, const FSlateFontInfo& Face, const FLinearColor& Color, double Share = 0.0);
	// A caption with its figure below.
	void Tile(const FString& Label, const FString& Value, const FVector2D& At, const FLinearColor& Color);
	// A key's cap, its middle on At.Y. Returns its width.
	double KeyCap(const FString& Key, const FVector2D& At);

	void LogNavball(const AUniverseDirector& Universe, const AVessel& Vessel);
	double NavLogUntil = 0.0;  // world time; 0: not logging
	TArray<FString> NavLog;

	// --- Sections. Those that return a number return where they end.
	void DrawTopBar(AUniverseDirector& Universe);
	double DrawVesselPanel(AUniverseDirector& Universe, AVessel& Vessel);
	void DrawStaging(AVessel& Vessel, double Top, double Bottom);
	void DrawTrackingPanel(AUniverseDirector& Universe, double Top, double Bottom);
	void DrawInstruments(AUniverseDirector& Universe, AVessel& Vessel, double Bottom);
	// What a plane has there instead of the directions to hold.
	void DrawPlaneButtons(AUniverseDirector& Universe, AVessel& Vessel, const FVector2D& Grid, const FVector2D& Cell, double GapX, double GapY);
	void DrawGauge(const FVector2D& Centre, double Way, double Share, const FString& Label, double LabelLine, const FLinearColor& Color);
	double DrawPlanners(AUniverseDirector& Universe, AVessel& Vessel);
	void DrawNodePanel(AUniverseDirector& Universe, AVessel& Vessel, double Top);
	void DrawDebugText(AUniverseDirector& Universe, AVessel& Vessel);
	double DrawHints(AUniverseDirector& Universe);

	// How much is left of the propellant the burning engines (or the next to burn) can reach, 0 to 1; below 0 without engines.
	double FuelLeft(const AVessel& Vessel);

	// --- Map overlay
	bool UpdateProjection();
	bool Project(const FVector& World, FVector2D& OutScreen) const;
	bool IsOccluded(const FVector& World) const;
	void MapText(const FString& Label, const FVector2D& At, const FLinearColor& Color, double Share = 0.0);
	void DrawConic(AUniverseDirector& Universe, const astro::Orbit& Orbit, astro::BodyId Body, double Start, double End, double ReferenceTime,
		const FLinearColor& Color, float Thickness, bool bCollectSamples);
	void DrawMapOverlay(AUniverseDirector& Universe, AVessel& Vessel);
	void HandleMapClick(AUniverseDirector& Universe, AVessel& Vessel);
	FVector PatchPointToWorld(AUniverseDirector& Universe, astro::BodyId Body, const astro::Vec3d& Position, double ReferenceTime) const;

	TWeakObjectPtr<AUniverseDirector> Director;
	TSharedPtr<SHudLayer> Screen;
	// A plane's own screens on its panel, drawn while one sits in its cockpit.
	UPROPERTY()
	TObjectPtr<class UCockpitScreens> CockpitScreens;

	FVector2D ViewSize = FVector2D(1920.0, 1080.0);  // the screen in HUD units
	double UnitPixels = 1.0;
	FVector2D Mouse = FVector2D::ZeroVector;
	bool bClick = false;
	bool bClickUsed = false;
	bool bMouseDown = false;
	bool bMouseOverUi = false;
	double RealDelta = 0.0;

	bool bShowUi = true;
	bool bShowDebug = false;
	int32 SelectedNode = 0;
	int32 TrackingPage = 0;
	double PlanPeriapsisKm = 40.0;

	// Which tanks feed the engines (part, resource), looked up now and then.
	TArray<TPair<int32, int32>> FuelParts;
	TWeakObjectPtr<const AVessel> FuelVessel;
	int32 FuelPartCount = 0;
	double FuelLookup = 0.0;

	// Map projection for this frame.
	bool bProjectionValid = false;
	FMatrix ViewProjection = FMatrix::Identity;
	FIntRect ViewRect;
	FVector CameraLocation = FVector::ZeroVector;
	FVector CameraRight = FVector::RightVector;

	struct FOccluder
	{
		FVector Centre;
		double Radius;
	};
	TArray<FOccluder> Occluders;

	struct FOrbitSample
	{
		FVector2D Screen;
		double Time;
	};
	TArray<FOrbitSample> OrbitSamples;
	TArray<FVector2D> NodeScreens;

	// Node handle dragging.
	struct FHandle
	{
		FVector2D Screen;
		FVector2D Direction;
		int32 Axis;
		double Sign;
	};
	TArray<FHandle> Handles;
	int32 DragHandle = INDEX_NONE;
	FVector2D DragOrigin = FVector2D::ZeroVector;
};
