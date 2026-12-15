// The FC-1's screens: drawn like the flight HUD (FHudPaint, the same nav ball) into textures on its
// panel, the model's Screen0 (flight, left), Screen1 (map, low in the middle), Screen2 (engine and
// systems, right) and ScreenRadio (the strip over the keypad), while one sits in its cockpit.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "CockpitScreens.generated.h"

class AUniverseDirector;
class AVessel;
class FHudPaint;
class FWidgetRenderer;
class SHudLayer;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

namespace PlanetSimCockpitScreens
{
	enum class EScreen : uint8 { Flight, Map, Systems, Radio, Count };
	constexpr int32 ScreenCount = static_cast<int32>(EScreen::Count);

	// What the screens keep from one picture to the next.
	struct FScreenMemory
	{
		TArray<FVector2D> Trail;    // where the plane has been: m east and north of the runway's middle
		double TrailAt = -1.0e9;    // when the last point was added (s)
		double MaxLoad = 1.0;       // g, since the wheels left the ground
		double FuelAt = 0.0;        // when the fuel flow was last taken in (s)
		double FuelFlow = 0.0;      // kg/s, steadied
		double Range = 5000.0;      // the map's (m)
		TMap<uint64, bool> Water;   // the map's cells (by range and place): sea or lake
	};

	PLANETSIM_API const TCHAR* SlotName(EScreen Screen);
	PLANETSIM_API FIntPoint Pixels(EScreen Screen);
	// The map's range (m): the next step out that has the runway on it, within 100 km.
	PLANETSIM_API double MapRange(double RunwayFar, bool bOnGround);
	// Kilograms of propellant on board, and room for it.
	PLANETSIM_API double FuelOnBoard(const AVessel& Vessel, double& OutRoom);
	// Brings the memory up to Time: the trail, the highest load, the fuel flow, the map's range.
	PLANETSIM_API void Remember(FScreenMemory& Memory, AUniverseDirector& Director, const AVessel& Vessel, double Time);
	// One screen, in its own pixels (Paint begun with scale 1 and the size Pixels gives).
	PLANETSIM_API void Draw(FHudPaint& Paint, EScreen Screen, AUniverseDirector& Director, const AVessel& Vessel, FScreenMemory& Memory, double Time);
}

// Owns the screens' textures and materials, and draws the ones that are due.
UCLASS()
class PLANETSIM_API UCockpitScreens : public UObject
{
	GENERATED_BODY()

public:
	// Once a frame while in the plane's cockpit: the flight screen 30 times a second, the others less often,
	// at most two a frame.
	void Update(AUniverseDirector& Director, AVessel& Vessel, double Time);

	const PlanetSimCockpitScreens::FScreenMemory& GetMemory() const { return Memory; }
	UTextureRenderTarget2D* GetTarget(PlanetSimCockpitScreens::EScreen Screen) const;

	virtual void BeginDestroy() override;

private:
	// Finds the panel on the vessel and puts the screens' materials on it.
	bool Bind(AVessel& Vessel);

	UPROPERTY()
	TArray<TObjectPtr<UTextureRenderTarget2D>> Targets;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;
	TWeakObjectPtr<UStaticMeshComponent> Model;
	FWidgetRenderer* Renderer = nullptr;  // cleaned up on the render thread (BeginCleanup)
	TSharedPtr<SHudLayer> Layer;
	PlanetSimCockpitScreens::FScreenMemory Memory;
	double Drawn[PlanetSimCockpitScreens::ScreenCount] = {};
};
