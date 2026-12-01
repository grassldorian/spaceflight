#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"

#include "FlightHUD.generated.h"

class AUniverseDirector;
class AVessel;

// The flight UI, drawn on the Canvas each frame as immediate-mode widgets:
//  - top: date, time warp and altitude; status messages;
//  - left: orbit and target info, the staging stack and resources (flight view)
//    or the tracking list of vessels and bodies (map view);
//  - bottom centre: navball with speed mode, throttle and SAS mode buttons;
//  - right: the maneuver node editor and planners;
//  - map view: predicted orbits (patched conics), apsides, encounters, nodes
//    with drag handles; click an orbit to add a node.
// F1 hides the UI, F3 shows frame debug info.
UCLASS()
class PLANETSIM_API APlanetSimFlightHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	int32 GetSelectedNode() const { return SelectedNode; }

	// Shows or hides the flight UI (same as F1).
	UFUNCTION(Exec)
	void PsHud(int32 bShow) { bShowUi = bShow != 0; }

private:
	// --- Immediate-mode widgets
	bool Button(const FVector2D& Position, const FVector2D& Size, const FString& Label, bool bActive = false, bool bEnabled = true);
	void Panel(const FVector2D& Position, const FVector2D& Size);
	bool IsMouseIn(const FVector2D& Position, const FVector2D& Size) const;
	void Label(const FString& Text, const FVector2D& Position, const FLinearColor& Color, float Scale = 1.0f, float Alignment = 0.0f);

	// --- Sections
	void DrawTopBar(AUniverseDirector& Director);
	float DrawInfoPanel(AUniverseDirector& Director, AVessel& Vessel, const FVector2D& Position);
	void DrawStaging(AVessel& Vessel, const FVector2D& Position);
	void DrawTrackingPanel(AUniverseDirector& Director, const FVector2D& Position);
	void DrawNavballCluster(AUniverseDirector& Director, AVessel& Vessel);
	void DrawNodePanel(AUniverseDirector& Director, AVessel& Vessel);
	void DrawDebugText(AUniverseDirector& Director, AVessel& Vessel);
	void DrawHints(AUniverseDirector& Director);

	// --- Map overlay
	bool UpdateProjection();
	bool Project(const FVector& World, FVector2D& OutScreen) const;
	bool IsOccluded(const FVector& World) const;
	void DrawConic(AUniverseDirector& Director, const astro::Orbit& Orbit, astro::BodyId Body, double Start, double End, double ReferenceTime,
		const FLinearColor& Color, float Thickness, bool bCollectSamples);
	void DrawMapOverlay(AUniverseDirector& Director, AVessel& Vessel);
	void HandleMapClick(AUniverseDirector& Director, AVessel& Vessel);
	FVector PatchPointToWorld(AUniverseDirector& Director, astro::BodyId Body, const astro::Vec3d& Position, double ReferenceTime) const;

	TWeakObjectPtr<AUniverseDirector> Director;

	FVector2D Mouse = FVector2D::ZeroVector;
	bool bClick = false;
	bool bClickUsed = false;
	bool bMouseDown = false;
	bool bMouseOverUi = false;
	float S = 1.0f;
	double RealDelta = 0.0;

	bool bShowUi = true;
	bool bShowDebug = false;
	int32 SelectedNode = 0;
	double PlanPeriapsisKm = 100.0;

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
