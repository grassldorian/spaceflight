#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

#include "MapView.generated.h"

class AUniverseDirector;
class UCameraComponent;

// The map view camera. It lives in the same world as the flight (bodies are
// real size and the planets render as themselves), orbiting a focus point far
// out: the active vessel or a body. "Up" is the focus body's spin axis, so
// equatorial orbits look flat. Orbits, markers and nodes are drawn over it by
// the flight HUD.
//  Right drag: orbit   Wheel: zoom   Tab: next focus (vessel, Earth, Moon)
UCLASS()
class PLANETSIM_API AMapView : public AActor
{
	GENERATED_BODY()

public:
	AMapView();

	void SetDirector(AUniverseDirector* InDirector);
	// Called when the map opens: frames the active vessel.
	void OnMapOpened();

	void FocusVessel();
	void FocusBody(astro::BodyId Body);
	void CycleFocus();
	bool IsFocusOnVessel() const { return bFocusVessel; }
	astro::BodyId GetFocusBody() const { return FocusedBody; }
	FString GetFocusName() const;
	// Focus point relative to the reference body (BCI), m.
	astro::Vec3d GetFocusBci() const;
	double GetDistance() const { return DistanceMeters; }
	void Zoom(double Factor);
	void Rotate(double DeltaYawDeg, double DeltaPitchDeg);

	virtual void Tick(float DeltaSeconds) override;

private:
	void HandleInput();
	void PlaceCamera();
	double MinDistance() const;

	UPROPERTY(VisibleAnywhere, Category = "Map")
	TObjectPtr<UCameraComponent> Camera;

	TWeakObjectPtr<AUniverseDirector> Director;
	bool bFocusVessel = true;
	astro::BodyId FocusedBody = astro::BodyId::Earth;
	double YawDeg = -90.0;
	double PitchDeg = 30.0;
	double DistanceMeters = 3.0e7;
};
