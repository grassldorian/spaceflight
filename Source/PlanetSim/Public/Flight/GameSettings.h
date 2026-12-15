#pragma once

#include "CoreMinimal.h"

#include "Flight/FlightStick.h"

// The player's settings other than graphics (Flight/QualitySettings) and keys (Flight/KeyBindings).
// Saved in GameUserSettings.ini; the menu's settings page changes them.
struct FPlanetSimSettings
{
	// 0 to 1.
	float MasterVolume = 1.0f;
	float EngineVolume = 1.0f;
	float AirVolume = 1.0f;
	float InterfaceVolume = 0.6f;

	float MouseSpeed = 1.0f;
	bool bInvertMouse = false;
	float FieldOfView = 90.0f;     // degrees across, outside the vessel
	float CockpitMotion = 1.0f;    // how much the head moves and shakes in a cockpit: 0 not at all .. 1.5
	float InterfaceScale = 1.0f;
	int32 MenuScene = 0;           // EMenuScene; what is behind the main menu
	bool bAutosave = true;         // when a flight is left
	bool bShowFrameRate = false;

	// The flight stick.
	bool bStick = true;
	FString StickDevice;           // by name; empty: the one that suits best
	float StickDeadZone = 0.03f;
	float StickCurve = 0.35f;      // 0 straight; more: finer near the middle
	bool bStickInvertPitch = false;
	bool bStickInvertThrottle = false;
	bool bStickTwist = true;       // turns the rudder
	PlanetSimStick::FButtons StickButtons = PlanetSimStick::StandardButtons;

	bool operator==(const FPlanetSimSettings& Other) const = default;
};

namespace PlanetSimSettings
{
	enum class ESound : uint8
	{
		Engine,
		Air,
		Interface,
	};

	PLANETSIM_API const FPlanetSimSettings& Get();
	// Keeps every value in its range, applies them and saves them.
	PLANETSIM_API void Set(const FPlanetSimSettings& Settings);
	// Reads them again from the file (tests).
	PLANETSIM_API void Reload();
	// Puts what the engine has to know into effect; at the start of every scene.
	PLANETSIM_API void Apply();
	// Overall volume times that kind of sound's.
	PLANETSIM_API float Volume(ESound Sound);
	// A game started to take a picture: its settings are its own and nothing is saved.
	PLANETSIM_API bool IsScreenshotRun();
}
