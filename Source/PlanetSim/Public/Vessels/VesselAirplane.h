#pragma once

#include "CoreMinimal.h"

#include "Vessel/Airplane.h"

class AVessel;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
struct FAtmosphereState;

// What an AVessel with wings has on top of the rest: it flies by vessel::Airplane, has flaps, an
// air brake and wheels with brakes, and shows all that moves on its model (Tools/Blender/plane.py).
class PLANETSIM_API FVesselAirplane
{
public:
	// Whenever the craft's parts change. Starts the jets idling.
	void Build(vessel::VesselModel& Model);
	// Puts the moving pieces of part Index on its model Main. The components belong to the vessel.
	void AddPieces(AVessel& Vessel, UStaticMeshComponent& Main, int32 Index, TArray<UStaticMeshComponent*>& OutPieces, TArray<UMaterialInstanceDynamic*>& OutMaterials);
	void ClearPieces() { Pieces.Reset(); }

	// One physics step: what the air, the jets and the ground do to it, for a rigid body with Hull's place and
	// Omega (rad/s, world). Acceleration: m/s^2, world, without gravity; Turning: rad/s^2, world.
	void Step(vessel::VesselModel& Model, const FAtmosphereState& Air, const FTransform& Hull, const FVector& Omega, const FVector& Gravity, bool bOxygen,
		float Throttle, double Dt, FVector& OutAcceleration, FVector& OutTurning);
	// Moves the pieces to where the physics has them.
	void Show(const vessel::VesselModel& Model);

	// --- The pilot's side
	// Stick and pedals, -1..1: + nose up, right wing down, nose right. Keys go there smoothly, a flight stick at once.
	void SetKeys(double Pitch, double Roll, double Yaw) { Keys = FVector(Pitch, Roll, Yaw); }
	void SetStick(double Pitch, double Roll, double Yaw) { Stick = FVector(Pitch, Roll, Yaw); }
	void SetWheelBrake(double Amount) { Controls.wheelBrake = Amount; }
	void SetAssist(bool bOn) { Controls.assist = bOn; }
	bool HasAssist() const { return Controls.assist; }
	static constexpr int32 FlapStops = 2;  // up, half, down
	void SetFlaps(int32 Stop) { Flaps = FMath::Clamp(Stop, 0, FlapStops); }
	int32 GetFlaps() const { return Flaps; }
	void SetAirBrake(bool bOut) { Controls.airBrake = bOut ? 1.0 : 0.0; }
	bool IsAirBrakeOut() const { return Controls.airBrake > 0.5; }
	void SetParkingBrake(bool bOn) { Controls.parkingBrake = bOn; }
	bool IsParkingBrakeOn() const { return Controls.parkingBrake; }

	const vessel::AirplaneControls& GetControls() const { return Controls; }
	const vessel::AirplaneReadings& GetReadings() const { return Last.readings; }
	const vessel::AirplaneStep& GetLastStep() const { return Last; }
	const vessel::AirplaneState& GetState() const { return Plane.State(); }
	const vessel::Airplane& GetPlane() const { return Plane; }
	bool IsOnWheels() const { return Last.readings.wheelsDown > 0; }
	bool bGearBroken = false;

	// What a saved flight keeps of it besides its parts.
	struct FSaved
	{
		int32 Flaps = 0;
		bool bAirBrake = false, bParkingBrake = false, bGearBroken = false;
		double Flap = 0.0, Spool = 0.0, Reheat = 0.0;  // as far as they have come
	};
	FSaved Save() const;
	void Restore(const FSaved& Saved);

	// Where the pilot's eyes are (craft space), and where the jets end; false without one.
	bool GetEye(const vessel::VesselModel& Model, astro::Vec3d& OutPoint) const;
	// The head-up display's glass (craft space; lower left, lower right, upper right, upper left); false without one.
	bool GetHud(const vessel::VesselModel& Model, TArray<astro::Vec3d>& OutCorners) const;

private:
	enum class EPiece : uint8
	{
		Surface,
		Leg,
		Foot,
		Wheel,
		Door,
		ShutBays,
	};
	struct FPiece
	{
		UStaticMeshComponent* Mesh = nullptr;  // (the vessel keeps it alive)
		EPiece Kind = EPiece::Surface;
		int32 Part = 0;
		bool bRight = false;
		int32 First = 0, Second = 0;  // Surface: wing and control; wheels: in Plane.Wheels(); Door: in the airframe
	};
	TArray<FPiece> Pieces;

	vessel::Airplane Plane;
	vessel::AirplaneControls Controls;
	vessel::AirplaneStep Last;
	FVector Keys = FVector::ZeroVector, Held = FVector::ZeroVector, Stick = FVector::ZeroVector;
	int32 Flaps = 0;
};
