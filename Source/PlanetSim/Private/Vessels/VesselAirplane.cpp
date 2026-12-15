#include "Vessels/VesselAirplane.h"

#include "Components/StaticMeshComponent.h"

#include "Planets/Runway.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/PartModels.h"
#include "Vessels/Vessel.h"

namespace VesselAirplanePrivate
{
	constexpr double ProbeHeight = 250.0;        // m; higher up there is no ground to feel
	constexpr double GrassGrip = 0.75, GrassDrag = 0.03;

	astro::Vec3d Side(const astro::Vec3d& Point, bool bRight) { return bRight ? astro::Vec3d(Point.x, -Point.y, Point.z) : Point; }
	// An axis to turn about: seen in a mirror it turns the other way.
	astro::Vec3d SideAxis(const astro::Vec3d& Axis, bool bRight) { return bRight ? astro::Vec3d(-Axis.x, Axis.y, -Axis.z) : Axis; }

	// Turning about a line, part space, as Unreal sees it.
	FTransform About(const astro::Vec3d& Point, const astro::Vec3d& Axis, double Angle)
	{
		if (FMath::Abs(Angle) < 1e-7 || Axis.LengthSquared() < 1e-12)
		{
			return FTransform::Identity;
		}
		const FQuat Turn = PlanetSim::ToUnreal(astro::Quatd::FromAxisAngle(Axis.Normalized(), Angle));
		const FVector Pivot = PlanetSim::ToUnreal(Point);
		return FTransform(Turn, Pivot - Turn.RotateVector(Pivot));
	}

	const TCHAR* KindName(vessel::ControlKind Kind)
	{
		switch (Kind)
		{
		case vessel::ControlKind::Elevator: return TEXT("elevator");
		case vessel::ControlKind::Aileron: return TEXT("aileron");
		case vessel::ControlKind::Flap: return TEXT("flap");
		case vessel::ControlKind::Slat: return TEXT("slat");
		default: return TEXT("rudder");
		}
	}
}

void FVesselAirplane::Build(vessel::VesselModel& Model)
{
	Plane.Build(Model);
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		if (Model.Definition(Index).airframe && Model.Definition(Index).airframe->jet)
		{
			Model.MutableCraft().parts[Index].activated = true;
		}
	}
}

FVesselAirplane::FSaved FVesselAirplane::Save() const
{
	const vessel::AirplaneState& State = Plane.State();
	return {Flaps, IsAirBrakeOut(), IsParkingBrakeOn(), bGearBroken, State.flap, State.spool, State.reheat};
}

void FVesselAirplane::Restore(const FSaved& Saved)
{
	SetFlaps(Saved.Flaps);
	SetAirBrake(Saved.bAirBrake);
	SetParkingBrake(Saved.bParkingBrake);
	bGearBroken = Saved.bGearBroken;
	vessel::AirplaneState& State = Plane.MutableState();
	State.flap = FMath::Clamp(Saved.Flap, 0.0, 1.0);
	State.airBrake = Saved.bAirBrake ? 1.0 : 0.0;
	State.spool = FMath::Clamp(Saved.Spool, 0.0, 1.0);
	State.reheat = FMath::Clamp(Saved.Reheat, 0.0, 1.0);
}

void FVesselAirplane::AddPieces(AVessel& Vessel, UStaticMeshComponent& Main, int32 Index, TArray<UStaticMeshComponent*>& OutPieces,
	TArray<UMaterialInstanceDynamic*>& OutMaterials)
{
	using namespace VesselAirplanePrivate;
	const vessel::PartDefinition& Definition = Vessel.GetModel().Definition(Index);
	if (!Definition.airframe)
	{
		return;
	}
	const vessel::AirframeModule& Frame = *Definition.airframe;
	auto Add = [&](const FString& Name, EPiece Kind, bool bRight, int32 First, int32 Second) {
		UStaticMeshComponent* Mesh = PlanetSim::AddPartModel(Vessel, Main, Definition, FVector::ZeroVector, FQuat::Identity, OutMaterials, *Name);
		if (Mesh)
		{
			Mesh->SetRelativeScale3D(FVector(1.0, bRight ? -1.0 : 1.0, 1.0));
			OutPieces.Add(Mesh);
			Pieces.Add({Mesh, Kind, Index, bRight, First, Second});
		}
	};
	for (int32 Wing = 0; Wing < static_cast<int32>(Frame.wings.size()); ++Wing)
	{
		const vessel::WingModule& Module = Frame.wings[Wing];
		for (int32 Control = 0; Control < static_cast<int32>(Module.controls.size()); ++Control)
		{
			const FString Name = FString::Printf(TEXT("_%s_%s"), UTF8_TO_TCHAR(Module.name.c_str()), KindName(Module.controls[Control].kind));
			for (int32 Right = 0; Right < (Module.mirrored ? 2 : 1); ++Right)
			{
				Add(Name, EPiece::Surface, Right != 0, Wing, Control);
			}
		}
	}
	for (int32 Wheel = 0; Wheel < static_cast<int32>(Plane.Wheels().size()); ++Wheel)
	{
		const vessel::Airplane::Wheel& Each = Plane.Wheels()[Wheel];
		if (Each.part == Index)
		{
			const FString Name = FString(TEXT("_")) + UTF8_TO_TCHAR(Each.module.name.c_str());
			Add(Name + TEXT("_leg"), EPiece::Leg, Each.right, Wheel, 0);
			Add(Name + TEXT("_foot"), EPiece::Foot, Each.right, Wheel, 0);
			Add(Name + TEXT("_wheel"), EPiece::Wheel, Each.right, Wheel, 0);
		}
	}
	for (int32 Door = 0; Door < static_cast<int32>(Frame.doors.size()); ++Door)
	{
		const FString Name = FString(TEXT("_door_")) + UTF8_TO_TCHAR(Frame.doors[Door].name.c_str());
		for (int32 Right = 0; Right < (Frame.doors[Door].mirrored ? 2 : 1); ++Right)
		{
			Add(Name, EPiece::Door, Right != 0, Door, 0);
		}
	}
	if (!Frame.doors.empty())
	{
		Add(TEXT("_gear_shut"), EPiece::ShutBays, false, 0, 0);
	}
}

void FVesselAirplane::Step(vessel::VesselModel& Model, const FAtmosphereState& Air, const FTransform& Hull, const FVector& Omega, const FVector& Gravity, bool bOxygen,
	float Throttle, double Dt, FVector& OutAcceleration, FVector& OutTurning)
{
	using namespace VesselAirplanePrivate;
	const FQuat Rotation = Hull.GetRotation();
	// Keys are all or nothing: the stick they move takes a moment to get there, and less to come back.
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const bool bBack = FMath::Abs(Keys[Axis]) < FMath::Abs(Held[Axis]) || Keys[Axis] * Held[Axis] < 0.0;
		Held[Axis] = FMath::FInterpConstantTo(Held[Axis], Keys[Axis], Dt, bBack ? 5.0 : 2.0);
	}
	const FVector Wanted = (Held + Stick).BoundToBox(FVector(-1.0), FVector(1.0));
	Controls.pitch = Wanted.X;
	Controls.roll = Wanted.Y;
	Controls.yaw = Wanted.Z;
	Controls.throttle = Throttle;
	Controls.flaps = static_cast<double>(Flaps) / FlapStops;

	vessel::AirplaneMotion Motion;
	Motion.velocity = PlanetSim::DirectionToAstro(Rotation.UnrotateVector(Air.AirVelocityWorld));
	Motion.angularVelocity = PlanetSim::AngularVelocityToAstro(Rotation.UnrotateVector(Omega));
	Motion.gravity = PlanetSim::DirectionToAstro(Rotation.UnrotateVector(Gravity));
	vessel::AirplaneAir Through;
	Through.density = Air.Density;
	Through.pressure = Air.Pressure;
	Through.temperature = Air.Temperature;
	Through.speedOfSound = Air.SpeedOfSound;
	Through.oxygen = bOxygen;

	const astro::Mat3d BodyFixedToLocal = Air.LocalToBodyFixed.Transposed();
	const double Feature = Air.Terrain ? Air.Terrain->Settings().finestFeature : 1.0;
	vessel::GroundProbe Ground;
	if (Air.SurfaceAltitude < ProbeHeight)
	{
		Ground = [&](const astro::Vec3d& Below) {
			vessel::GroundPlane Plane;
			const FVector Outward = Hull.TransformPosition(PlanetSim::ToUnreal(Below)) - Air.BodyCentreWorld;
			FVector Up = Outward.GetSafeNormal();
			double Surface = Air.BodyRadius;
			bool bPaved = false;
			Plane.solid = !Air.bOcean;
			if (Air.Terrain)
			{
				const astro::Vec3d Direction = (Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized();
				Plane.solid = !Air.Terrain->IsWater(Direction);
				bPaved = bOxygen && PlanetSim::Runway::IsPaved(Direction);  // (oxygen: it is Earth)
				Surface += Air.Terrain->SurfaceHeight(Direction, Feature) + (bPaved ? PlanetSim::Runway::Lift : 0.0);
				const FVector Point = Air.BodyCentreWorld + Up * (Surface * PlanetSim::UnrealUnitsPerMeter);
				if (Plane.solid)
				{
					Up = PlanetSim::DirectionToUnreal(BodyFixedToLocal * Air.Terrain->Normal(Direction, 1.0, Feature)).GetSafeNormal();
				}
				Plane.point = PlanetSim::ToAstro(Hull.InverseTransformPosition(Point));
			}
			else
			{
				Plane.point = PlanetSim::ToAstro(Hull.InverseTransformPosition(Air.BodyCentreWorld + Up * (Surface * PlanetSim::UnrealUnitsPerMeter)));
			}
			Plane.normal = PlanetSim::DirectionToAstro(Rotation.UnrotateVector(Up));
			Plane.grip = bPaved ? 1.0 : GrassGrip;
			Plane.drag = bPaved ? 0.0 : GrassDrag;
			return Plane;
		};
	}
	double Deploy = 0.0;
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		if (Model.Definition(Index).airframe && !Model.Definition(Index).airframe->wheels.empty())
		{
			Deploy = FMath::Max(Deploy, Model.GetCraft().parts[Index].legDeploy);
		}
	}
	Last = Plane.Step(Model, Motion, Through, Ground, Controls, bGearBroken ? 0.0 : Deploy, Dt);
	OutAcceleration = Rotation.RotateVector(PlanetSim::DirectionToUnreal(Last.acceleration));
	OutTurning = Rotation.RotateVector(PlanetSim::AngularVelocityToUnreal(Last.angularAcceleration));
}

void FVesselAirplane::Show(const vessel::VesselModel& Model)
{
	using namespace VesselAirplanePrivate;
	for (const FPiece& Piece : Pieces)
	{
		if (!Piece.Mesh || Piece.Part >= Model.PartCount() || !Model.Definition(Piece.Part).airframe)
		{
			continue;
		}
		const vessel::AirframeModule& Frame = *Model.Definition(Piece.Part).airframe;
		const double Deploy = bGearBroken ? 0.0 : Model.GetCraft().parts[Piece.Part].legDeploy;
		// Lids first, then the legs; the other way round going up.
		const double Open = FMath::SmoothStep(0.0, 0.3, Deploy), Out = FMath::SmoothStep(0.2, 1.0, Deploy);
		FTransform Place = FTransform::Identity;
		bool bShown = true;
		switch (Piece.Kind)
		{
		case EPiece::Surface:
		{
			const vessel::WingModule& Wing = Frame.wings[Piece.First];
			const vessel::ControlSurface& Surface = Wing.controls[Piece.Second];
			const vessel::Airplane::Hinge Hinge = vessel::Airplane::HingeOf(Wing, Surface, Piece.bRight);
			Place = About(Hinge.point, Hinge.axis, Plane.Deflection(Surface, Piece.bRight));
			break;
		}
		case EPiece::Leg:
		case EPiece::Foot:
		case EPiece::Wheel:
		{
			bShown = Deploy > 0.02;
			const vessel::WheelModule& Module = Plane.Wheels()[Piece.First].module;
			const vessel::AirplaneState::Wheel& Wheel = Plane.State().wheels[Piece.First];
			const astro::Vec3d Pivot = Side(Module.foldPoint, Piece.bRight), Strut = Side(Module.slide, Piece.bRight);
			if (Piece.Kind == EPiece::Wheel)
			{
				Place = About(Side(Module.contact, Piece.bRight) + astro::Vec3d(-Module.radius, 0.0, 0.0), {0.0, 1.0, 0.0}, Wheel.turned);
			}
			if (Piece.Kind != EPiece::Leg)
			{
				if (Module.steer > 0.0)
				{
					Place = Place * About(Pivot, Strut * -1.0, Plane.State().steer * Out);
				}
				const double Given = (Wheel.give - Module.give) / FMath::Max(FMath::Abs(Module.slide.x), 0.3);
				Place = Place * FTransform(PlanetSim::ToUnreal(Strut * (Given * Out)));
			}
			Place = Place * About(Pivot, SideAxis(Module.foldAxis, Piece.bRight), FMath::DegreesToRadians(Module.foldAngle) * (1.0 - Out));
			break;
		}
		case EPiece::Door:
		{
			bShown = Deploy > 0.02;
			const vessel::GearDoor& Door = Frame.doors[Piece.First];
			Place = About(Side(Door.point, Piece.bRight), SideAxis(Door.axis, Piece.bRight), FMath::DegreesToRadians(Door.angle) * (1.0 - Open));
			break;
		}
		case EPiece::ShutBays:
			bShown = Deploy <= 0.02;
			break;
		}
		if (Piece.Mesh->IsVisible() != bShown)
		{
			Piece.Mesh->SetVisibility(bShown);
		}
		if (bShown)
		{
			Place.SetScale3D(FVector(1.0, Piece.bRight ? -1.0 : 1.0, 1.0));
			if (!Place.Equals(Piece.Mesh->GetRelativeTransform(), 1.0e-5))
			{
				Piece.Mesh->SetRelativeTransform(Place);
			}
		}
	}
}

bool FVesselAirplane::GetHud(const vessel::VesselModel& Model, TArray<astro::Vec3d>& OutCorners) const
{
	OutCorners.Reset();
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		const std::optional<vessel::AirframeModule>& Frame = Model.Definition(Index).airframe;
		if (Frame && Frame->hud.size() == 4)
		{
			const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
			for (const astro::Vec3d& Corner : Frame->hud)
			{
				OutCorners.Add(Part.position + Part.rotation.Rotate(Corner));
			}
			return true;
		}
	}
	return false;
}

bool FVesselAirplane::GetEye(const vessel::VesselModel& Model, astro::Vec3d& OutPoint) const
{
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		const std::optional<vessel::AirframeModule>& Frame = Model.Definition(Index).airframe;
		if (Frame && Frame->eye)
		{
			const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
			OutPoint = Part.position + Part.rotation.Rotate(*Frame->eye);
			return true;
		}
	}
	return false;
}
