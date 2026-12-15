#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class APlayerController;

// What the player can do with a key in flight, and which key does it. The keys are changed on the
// menu's settings page and saved in GameUserSettings.ini; Esc (the menu) and the hangar's editing
// keys are fixed.
enum class EPlanetSimKey : uint8
{
	PitchDown,
	PitchUp,
	YawLeft,
	YawRight,
	RollLeft,
	RollRight,
	ThrottleUp,
	ThrottleDown,
	ThrottleFull,
	ThrottleCut,
	Stage,
	Sas,
	Legs,
	AscentPilot,
	FlapsDown,
	FlapsUp,
	AirBrake,
	ParkingBrake,
	WarpFaster,
	WarpSlower,
	WarpStop,
	Map,
	MapFocus,
	DeleteNode,
	PreviousVessel,
	NextVessel,
	QuickSave,
	QuickLoad,
	Relaunch,
	Hangar,
	ToOrbit,
	ToMoon,
	View,
	HideUi,
	Details,
	Count
};

namespace PlanetSimKeys
{
	constexpr int32 Count = static_cast<int32>(EPlanetSimKey::Count);

	struct FAction
	{
		const TCHAR* Id;     // in the settings file
		const TCHAR* Name;   // on the settings page
		const TCHAR* Group;
		FKey Default;
	};

	PLANETSIM_API const FAction& Action(EPlanetSimKey Key);
	PLANETSIM_API FKey Get(EPlanetSimKey Key);
	// Gives an action this key. Whatever used it gets the old one in return, and is returned (or Count).
	PLANETSIM_API EPlanetSimKey Set(EPlanetSimKey Key, const FKey& To);
	PLANETSIM_API bool CanUse(const FKey& Key);  // not Esc, the mouse or a lone console key
	PLANETSIM_API void Reset();
	PLANETSIM_API bool IsChanged();
	// The key's short name ("Space", "Shift", ",").
	PLANETSIM_API FString Label(EPlanetSimKey Key);
	PLANETSIM_API FString KeyLabel(const FKey& Key);

	PLANETSIM_API bool Pressed(const APlayerController* Controller, EPlanetSimKey Key);
	PLANETSIM_API bool Down(const APlayerController* Controller, EPlanetSimKey Key);
}
