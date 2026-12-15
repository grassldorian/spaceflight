#pragma once

#include "CoreMinimal.h"

#include <array>

struct FPlanetSimSettings;

// What a flight stick's button does; chosen on the settings page (saved by number: add new ones at the end).
enum class EStickAction : uint8
{
	None,
	WheelBrake,    // while held
	AirBrake,
	FlapsDown,
	FlapsUp,
	Gear,
	View,
	ParkingBrake,
	Stability,
	Stage,
	Map,
	Count
};

namespace PlanetSimStick
{
	constexpr int32 ButtonCount = 12;  // that can be given something to do
	using FButtons = std::array<uint8, ButtonCount>;  // an EStickAction each

	// The trigger brakes the wheels, the rest round it is what one needs in the air.
	constexpr FButtons StandardButtons = {
		static_cast<uint8>(EStickAction::WheelBrake), static_cast<uint8>(EStickAction::AirBrake), static_cast<uint8>(EStickAction::FlapsUp),
		static_cast<uint8>(EStickAction::FlapsDown), static_cast<uint8>(EStickAction::Gear), static_cast<uint8>(EStickAction::View),
		static_cast<uint8>(EStickAction::ParkingBrake), static_cast<uint8>(EStickAction::Stability), 0, 0, 0, 0};

	// How the stick stands now, as the device tells it.
	struct FReading
	{
		bool bConnected = false;
		FString Name;
		float Right = 0.0f, Back = 0.0f, Twist = 0.0f;  // -1..1
		float Throttle = -1.0f;                         // 0..1 (lever ahead: full); -1 without one
		int32 Hat = -1;                                 // degrees clockwise from ahead; -1: let go
		uint32 Buttons = 0;                             // a bit each
	};

	// The stick in use. The first call starts looking for one (every few seconds, on a thread of its own, so one
	// can be plugged in at any time). Nothing in tests and without a screen, unless one is made up.
	PLANETSIM_API FReading Read();
	// Every stick, pad and wheel there is, as of a moment ago; asks for them to be counted again.
	PLANETSIM_API TArray<FString> Devices();
	// A made-up stick in place of the real one (tests, pictures, PsStick); unset: the real one again.
	PLANETSIM_API void Pretend(const TOptional<FReading>& Reading);

	// Nothing near the middle, then finer near it than further out (Curve 0: straight, 1: all cubic).
	PLANETSIM_API float Shape(float Value, float DeadZone, float Curve);
	// What it asks for: X nose up, Y right wing down, Z nose right, -1..1.
	PLANETSIM_API FVector Steering(const FReading& Reading, const FPlanetSimSettings& Settings);
	// 0..1, the lever's ends made sure of; -1 without one.
	PLANETSIM_API float Throttle(const FReading& Reading, const FPlanetSimSettings& Settings);
	PLANETSIM_API const TCHAR* ActionName(EStickAction Action);
	// How well a device suits flying; below 0: never taken by itself (pads, wheels, keyboards that look like sticks).
	PLANETSIM_API int32 Suits(uint8 Type, uint16 Vendor, uint16 Product, int32 Axes, bool bTwist, bool bLever, bool bHat, const FString& Name);
}
