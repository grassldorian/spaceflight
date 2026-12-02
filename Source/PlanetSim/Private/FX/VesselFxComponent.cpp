#include "FX/VesselFxComponent.h"

#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

#include "Flight/OrbitCameraComponent.h"
#include "Flight/QualitySettings.h"
#include "FX/FxManager.h"
#include "FX/ProceduralSound.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace VesselFxPrivate
{
	constexpr int32 VolumeSegments = 24;
	constexpr float PlumeGlow = 2.4f;    // emissive scale of a full-throttle kerolox plume
	constexpr float PlasmaGlow = 1.6f;
	const TCHAR* PlumeMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Plume.M_Plume");
	const TCHAR* PlasmaMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Plasma.M_Plasma");
	const TCHAR* VaporMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Vapor.M_Vapor");

	float Random(float Lo, float Hi) { return FMath::FRandRange(Lo, Hi); }

	// The volume a ray-marching material fills: a capped truncated cone along +X
	// from radius Radius0 at x = 0 to Radius1 at x = Length (cm). The material does
	// the real shape; this only covers the pixels.
	void UpdateVolumeMesh(UProceduralMeshComponent* Mesh, double Radius0, double Radius1, double Length)
	{
		TArray<FVector> Vertices;
		Vertices.Reserve(2 * VolumeSegments + 2);
		for (int32 End = 0; End < 2; ++End)
		{
			const double Radius = End == 0 ? Radius0 : Radius1;
			for (int32 Segment = 0; Segment < VolumeSegments; ++Segment)
			{
				const double Angle = 2.0 * UE_DOUBLE_PI * Segment / VolumeSegments;
				Vertices.Add(FVector(End * Length, Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle)));
			}
		}
		Vertices.Add(FVector::ZeroVector);
		Vertices.Add(FVector(Length, 0.0, 0.0));
		if (Mesh->GetNumSections() == 0)
		{
			TArray<int32> Triangles;
			const int32 CapStart = 2 * VolumeSegments;
			for (int32 Segment = 0; Segment < VolumeSegments; ++Segment)
			{
				const int32 A = Segment;
				const int32 B = (Segment + 1) % VolumeSegments;
				Triangles.Append({A, VolumeSegments + A, B, B, VolumeSegments + A, VolumeSegments + B});
				Triangles.Append({CapStart, A, B});
				Triangles.Append({CapStart + 1, VolumeSegments + B, VolumeSegments + A});
			}
			Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FLinearColor>(),
				TArray<FProcMeshTangent>(), false);
		}
		else
		{
			Mesh->UpdateMeshSection_LinearColor(0, Vertices, TArray<FVector>(), TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>());
		}
	}

	// Unit condensation collar along +X (x 0..100 cm): a bell from radius 55 at the
	// sharp leading edge to 100 at the back, opaque at the front and fading out behind.
	void BuildCollarMesh(UProceduralMeshComponent* Mesh)
	{
		constexpr int32 Rings = 10, Segments = 32;
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FLinearColor> Colors;
		TArray<int32> Triangles;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float S = static_cast<float>(Ring) / Rings;
			const float Radius = 0.55f + 0.45f * FMath::Sqrt(S);
			const float Alpha = FMath::SmoothStep(0.0f, 0.08f, S) * FMath::Pow(1.0f - S, 1.5f);
			for (int32 Segment = 0; Segment <= Segments; ++Segment)
			{
				const float Angle = 2.0f * UE_PI * Segment / Segments;
				Vertices.Add(FVector(S, Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle)) * 100.0f);
				Normals.Add(FVector(-0.4f, FMath::Cos(Angle), FMath::Sin(Angle)).GetSafeNormal());
				Colors.Add(FLinearColor(1.0f, 1.0f, 1.0f, Alpha));
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Segment = 0; Segment < Segments; ++Segment)
			{
				const int32 A = Ring * (Segments + 1) + Segment;
				const int32 B = A + Segments + 1;
				Triangles.Append({A, B, A + 1, A + 1, B, B + 1});
			}
		}
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
	}
}

UVesselFxComponent::UVesselFxComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

AFxManager* UVesselFxComponent::Fx(AVessel& Vessel) const
{
	const AUniverseDirector* Director = Vessel.GetDirector();
	return Director ? Director->GetFx() : nullptr;
}

UProceduralMeshComponent* UVesselFxComponent::NewFxMesh(AVessel& Vessel, UMaterialInstanceDynamic*& OutMaterial, const TCHAR* MaterialPath)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(&Vessel);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	// Attached to the hull, so it moves with the rendered vessel between physics
	// updates (placed in world space, it would trail by a frame: metres at speed).
	Mesh->SetupAttachment(Vessel.GetHull());
	Mesh->RegisterComponent();
	OwnedMeshes.Add(Mesh);
	OutMaterial = nullptr;
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MaterialPath))
	{
		OutMaterial = UMaterialInstanceDynamic::Create(Base, this);
		Mesh->SetMaterial(0, OutMaterial);
		OwnedMaterials.Add(OutMaterial);
	}
	return Mesh;
}

void UVesselFxComponent::HideAll()
{
	for (UProceduralMeshComponent* Mesh : OwnedMeshes)
	{
		if (Mesh)
		{
			Mesh->SetVisibility(false);
		}
	}
	for (UPointLightComponent* Light : {EngineLight.Get(), PlasmaLight.Get()})
	{
		if (Light)
		{
			Light->SetVisibility(false);
		}
	}
	PlumeEndRadius = PlumeLength = PlasmaLevel = VaporLevel = 0.0;
	BurningEngines = 0;
	Shake = 0.0f;
	EngineSoundLevel = WindSoundLevel = 0.0f;
	for (UPlanetSimSynth* Synth : {EngineSynth.Get(), WindSynth.Get()})
	{
		if (Synth)
		{
			Synth->SetSound(0.0f, 500.0f, 0.5f);
		}
	}
}

void UVesselFxComponent::UpdateFx(AVessel& Vessel, const FAtmosphereState& Air, float Dt)
{
	using namespace VesselFxPrivate;
	using namespace PlanetSimFx;
	const vessel::VesselModel& Model = Vessel.GetModel();
	const FTransform& Hull = Vessel.GetHull()->GetComponentTransform();
	const FQuat HullRotation = Hull.GetRotation();
	AFxManager* Particles = Fx(Vessel);
	const FVector AirWorld = Vessel.GetHull()->GetPhysicsLinearVelocity() - Air.AirVelocityWorld * PlanetSim::UnrealUnitsPerMeter;  // cm/s
	const FVector Up = (Vessel.GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal();
	const double DensityRatio = FMath::Clamp(Air.Density / 1.225, 0.0, 1.5);

	// --- Engines
	PlumeEndRadius = 0.0;
	PlumeLength = 0.0;
	BurningEngines = 0;
	TSet<int32> Seen;
	double ThrustShare = 0.0;
	double SolidShare = 0.0;
	FVector LightLocation = FVector::ZeroVector;
	FLinearColor LightColor = FLinearColor::Black;
	double LightPower = 0.0;
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model.Definition(Index);
		if (!Definition.engine || !Part.activated || Part.flamedOut)
		{
			continue;
		}
		const vessel::EngineModule& Engine = *Definition.engine;
		const double Throttle = Engine.throttleable ? Vessel.GetThrottle() : 1.0;
		if (Throttle <= 0.0)
		{
			continue;
		}
		const double Fraction = Engine.minThrottle + (1.0 - Engine.minThrottle) * Throttle;
		const EPropellantKind Kind = PropellantKind(Engine);
		const FPlumeShape Shape = PlumeShape(Definition.profile.front().radius, Air.Pressure, Fraction, Kind,
			ExitPressure(Engine.ispSeaLevel, Engine.ispVacuum));
		const FVector Nozzle = Hull.TransformPosition(PlanetSim::ToUnreal(Part.position + Part.rotation.Rotate(Engine.thrustPoint)));
		const FVector Exhaust = HullRotation.RotateVector(PlanetSim::DirectionToUnreal(Part.rotation.Rotate(-Engine.thrustDirection))).GetSafeNormal();

		FPlume& Plume = Plumes.FindOrAdd(Part.id);
		if (!Plume.Mesh)
		{
			UMaterialInstanceDynamic* Material = nullptr;
			Plume.Mesh = NewFxMesh(Vessel, Material, PlumeMaterialPath);
			Plume.Material = Material;
			Plume.Seed = Random(0.0f, 100.0f);
		}
		UpdatePlume(Plume, Nozzle, Exhaust, Shape, Kind);
		Seen.Add(Part.id);
		++BurningEngines;
		PlumeEndRadius = FMath::Max(PlumeEndRadius, Shape.EndRadius);
		PlumeLength = FMath::Max(PlumeLength, Shape.Length);
		LightLocation += Nozzle + Exhaust * (Shape.Length * 0.15 * PlanetSim::UnrealUnitsPerMeter);
		LightColor += PlumeColor(Kind) * static_cast<float>(Fraction);
		LightPower += Fraction * Shape.ExitRadius * Shape.ExitRadius;
		ThrustShare += Fraction * Engine.thrustVacuum;
		SolidShare += Kind == EPropellantKind::Solid ? Fraction * Engine.thrustVacuum : 0.0;

		// Smoke or steam from the end of the flame, thick in dense air.
		if (Particles)
		{
			const double Smoke = SmokeAmount(Kind) * FMath::Clamp(DensityRatio * 1.5, 0.05, 1.0);
			Plume.SmokeCarry += static_cast<float>(Smoke * 45.0 * Fraction * Dt);
			const bool bSteam = Kind == EPropellantKind::Hydrolox || Kind == EPropellantKind::Methalox;
			for (; Plume.SmokeCarry >= 1.0f; Plume.SmokeCarry -= 1.0f)
			{
				FFxParticle Puff;
				const float Along = Random(0.7f, 1.0f) * static_cast<float>(Shape.Length * PlanetSim::UnrealUnitsPerMeter);
				Puff.Position = Nozzle + Exhaust * Along + FMath::VRand() * static_cast<float>(Shape.EndRadius * 50.0);
				Puff.Velocity = AirWorld + Exhaust * Random(500.0f, 1500.0f) + FMath::VRand() * 300.0f;
				Puff.Life = Random(5.0f, 10.0f) * static_cast<float>(FMath::Max(DensityRatio, 0.3));
				Puff.Size0 = static_cast<float>(Shape.EndRadius * 200.0) * Random(0.8f, 1.4f);
				Puff.Size1 = Puff.Size0 * Random(3.0f, 6.0f);
				const float Grey = bSteam ? 0.7f : Kind == EPropellantKind::Solid ? 0.5f : 0.3f;
				Puff.Color0 = FLinearColor(Grey, Grey, Grey * 0.97f, bSteam ? 0.25f : 0.4f);
				Puff.Color1 = FLinearColor(Grey, Grey, Grey, 0.0f);
				Puff.Drag = 1.2f;
				Puff.Rise = 60.0f;
				Particles->Spawn(Puff);
			}
		}
	}
	for (TPair<int32, FPlume>& Entry : Plumes)
	{
		if (!Seen.Contains(Entry.Key) && Entry.Value.Mesh)
		{
			Entry.Value.Mesh->SetVisibility(false);
		}
	}

	// Ground clouds at liftoff: the exhaust hitting the pad or the sea.
	if (Particles && BurningEngines > 0 && Air.SurfaceAltitude < 150.0)
	{
		GroundCarry += 60.0f * Dt;
		const FVector Ground = Vessel.GetCenterOfMassWorld() - Up * (Air.SurfaceAltitude * PlanetSim::UnrealUnitsPerMeter);
		for (; GroundCarry >= 1.0f; GroundCarry -= 1.0f)
		{
			const FVector Out = FVector::VectorPlaneProject(FMath::VRand(), Up).GetSafeNormal();
			FFxParticle Cloud;
			Cloud.Position = Ground + Out * Random(500.0f, 1500.0f) + Up * Random(100.0f, 600.0f);
			Cloud.Velocity = AirWorld + Out * Random(2000.0f, 4500.0f) + Up * Random(0.0f, 600.0f);
			Cloud.Life = Random(5.0f, 9.0f);
			Cloud.Size0 = Random(600.0f, 1000.0f);
			Cloud.Size1 = Cloud.Size0 * Random(3.0f, 5.0f);
			Cloud.Color0 = FLinearColor(0.7f, 0.7f, 0.68f, 0.45f);
			Cloud.Color1 = FLinearColor(0.6f, 0.6f, 0.6f, 0.0f);
			Cloud.Drag = 0.6f;
			Cloud.Rise = 120.0f;
			Particles->Spawn(Cloud);
		}
	}

	// One light for all the engines.
	if (!EngineLight)
	{
		EngineLight = NewObject<UPointLightComponent>(&Vessel);
		EngineLight->SetupAttachment(Vessel.GetHull());
		EngineLight->SetCastShadows(false);
		EngineLight->SetIntensityUnits(ELightUnits::Candelas);
		EngineLight->SetAttenuationRadius(30000.0f);
		EngineLight->RegisterComponent();
	}
	EngineLight->SetVisibility(BurningEngines > 0);
	if (BurningEngines > 0)
	{
		EngineLight->SetWorldLocation(LightLocation / BurningEngines);
		EngineLight->SetLightColor(LightColor / FMath::Max(LightColor.GetMax(), 0.01f));
		// Flames flicker: two incommensurate wobbles.
		const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
		const float Flicker = 0.85f + 0.1f * FMath::PerlinNoise1D(Time * 11.0f) + 0.05f * FMath::PerlinNoise1D(Time * 37.0f + 3.1f);
		EngineLight->SetIntensity(static_cast<float>(2.0e3 * LightPower) * Flicker);
	}

	UpdatePlasma(Vessel, Air, Dt);
	UpdateVaporCone(Vessel, Air);
	UpdateAudio(Vessel, Air, ThrustShare, ThrustShare > 0.0 ? SolidShare / ThrustShare : 0.0);

	// Camera shake: buffeting at high dynamic pressure, engines near the ground, reentry.
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	const double Low = BurningEngines > 0 ? FMath::Clamp(1.0 - Air.SurfaceAltitude / 3000.0, 0.0, 1.0) * 0.3 : 0.0;
	ShakeKick = FMath::Max(0.0f, ShakeKick - Dt * 1.5f);
	Shake = static_cast<float>(FMath::Clamp(Conditions.DynamicPressure / 35000.0, 0.0, 1.0) * 0.35 + PlasmaLevel * 0.45 + Low) + ShakeKick;
	if (UOrbitCameraComponent* Camera = Vessel.GetCamera())
	{
		Camera->SetShake(Shake);
	}
}

void UVesselFxComponent::UpdatePlume(FPlume& Plume, const FVector& Nozzle, const FVector& Exhaust, const PlanetSimFx::FPlumeShape& Shape,
	PlanetSimFx::EPropellantKind Kind)
{
	using namespace VesselFxPrivate;
	using namespace PlanetSimFx;
	// The bounding cone encloses the plume and its glowing mixing layer (1.6 times
	// the jet radius). The profile bulges out near the nozzle in vacuum; the
	// material clips the field to the cone.
	const double Bound0 = 1.6 * (1.08 * Shape.ExitRadius + 0.4 * (Shape.EndRadius - Shape.ExitRadius));
	const double Bound1 = 1.6 * 1.05 * Shape.EndRadius;
	const double Cm = PlanetSim::UnrealUnitsPerMeter;
	UpdateVolumeMesh(Plume.Mesh, Bound0 * Cm, Bound1 * Cm, Shape.Length * Cm);
	Plume.Mesh->SetWorldLocationAndRotation(Nozzle, FRotationMatrix::MakeFromX(Exhaust).ToQuat());
	Plume.Mesh->SetVisibility(true);
	UMaterialInstanceDynamic* M = Plume.Material;
	if (!M)
	{
		return;
	}
	const FPlumeLook Look = PlumeLook(Kind);
	auto Set = [M](const TCHAR* Name, double Value) { M->SetScalarParameterValue(Name, static_cast<float>(Value)); };
	Set(TEXT("R0"), Shape.ExitRadius);
	Set(TEXT("R1"), Shape.EndRadius);
	Set(TEXT("Len"), Shape.Length);
	Set(TEXT("Expo"), FMath::Lerp(1.0, 0.45, Shape.Expansion));
	Set(TEXT("Rb0"), Bound0);
	Set(TEXT("Rb1"), Bound1);
	Set(TEXT("Lambda"), FMath::Max(Shape.CellSpacing, 0.1));
	Set(TEXT("Cells"), Shape.Diamonds);
	Set(TEXT("CellVis"), Shape.CellVisibility);
	Set(TEXT("MachDisk"), Shape.MachDisk);
	Set(TEXT("Rj"), Shape.JetRadius);
	Set(TEXT("Bright"), PlumeGlow * Shape.Brightness);
	Set(TEXT("FlameK"), Look.FlameStrength);
	Set(TEXT("ShockK"), Look.ShockStrength);
	Set(TEXT("Turb"), Look.Turbulence);
	Set(TEXT("Soot"), Look.Soot);
	Set(TEXT("Steps"), PlanetSimQuality::VolumeSteps());
	Set(TEXT("Seed"), Plume.Seed);
	Set(TEXT("FlowSpeed"), 12.0);
	M->SetVectorParameterValue(TEXT("FlameColor"), Look.Flame);
	M->SetVectorParameterValue(TEXT("CoreColor"), Look.Core);
	M->SetVectorParameterValue(TEXT("ShockColor"), Look.Shock);
}

void UVesselFxComponent::UpdatePlasma(AVessel& Vessel, const FAtmosphereState& Air, float Dt)
{
	using namespace VesselFxPrivate;
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	PlasmaLevel = PlanetSimFx::PlasmaIntensity(Conditions.PeakHeatFlux);
	const double AirSpeed = Air.AirVelocityWorld.Size();
	if (PlasmaLevel <= 0.01 || AirSpeed < 1.0)
	{
		if (Plasma)
		{
			Plasma->SetVisibility(false);
		}
		if (PlasmaLight)
		{
			PlasmaLight->SetVisibility(false);
		}
		return;
	}
	if (!Plasma)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		Plasma = NewFxMesh(Vessel, Material, VesselFxPrivate::PlasmaMaterialPath);
		PlasmaMaterial = Material;
		PlasmaSeed = Random(0.0f, 100.0f);
	}

	// The vessel as a cylinder: its extent along the flow and its half-width across it.
	const vessel::VesselModel& Model = Vessel.GetModel();
	double BodyRadius = 0.5;
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		BodyRadius = FMath::Max(BodyRadius, Model.Definition(Index).MaxRadius());
	}
	const double BodyLength = Model.MaxZ() - Model.MinZ();
	const FVector Motion = Air.AirVelocityWorld / AirSpeed;
	const FVector Axis = Vessel.GetNoseDirection();
	const double Cos = FMath::Abs(FVector::DotProduct(Axis, Motion));
	const double Sin = FMath::Sqrt(FMath::Max(0.0, 1.0 - Cos * Cos));
	const double Extent = 0.5 * BodyLength * Cos + BodyRadius * Sin;    // m, centre to front
	const double HalfWidth = 0.5 * BodyLength * Sin + BodyRadius * Cos;  // m

	// A shock layer standing off the front, enveloping the body and trailing a
	// long, fading wake that grows with the heating.
	const double Level = PlasmaLevel;
	const double Standoff = 0.25 * HalfWidth + 0.3;
	const double Wake = (2.0 * Extent + 10.0) * (1.0 + 3.0 * Level);
	const double Total = Standoff + 2.0 * Extent + Wake;
	const double Shell = 1.4 * HalfWidth + 0.4;
	const FLinearColor Color = PlanetSimFx::PlasmaColor(AirSpeed);

	// Local +X runs downstream from just ahead of the vessel's front; the material
	// draws the shock layer, the sheath and the wake inside this cylinder.
	UpdateVolumeMesh(Plasma, Shell * PlanetSim::UnrealUnitsPerMeter, Shell * PlanetSim::UnrealUnitsPerMeter, Total * PlanetSim::UnrealUnitsPerMeter);
	const FVector Front = Vessel.GetCenterOfMassWorld() + Motion * ((Extent + Standoff) * PlanetSim::UnrealUnitsPerMeter);
	Plasma->SetWorldLocationAndRotation(Front, FRotationMatrix::MakeFromX(-Motion).ToQuat());
	Plasma->SetVisibility(true);
	if (UMaterialInstanceDynamic* M = PlasmaMaterial)
	{
		auto Set = [M](const TCHAR* Name, double Value) { M->SetScalarParameterValue(Name, static_cast<float>(Value)); };
		Set(TEXT("Total"), Total);
		Set(TEXT("Shell"), Shell);
		Set(TEXT("Standoff"), Standoff);
		Set(TEXT("HalfWidth"), HalfWidth);
		Set(TEXT("Extent"), Extent);
		Set(TEXT("Bright"), PlasmaGlow * FMath::Pow(Level, 1.2));
		Set(TEXT("Steps"), PlanetSimQuality::VolumeSteps());
		Set(TEXT("Seed"), PlasmaSeed);
		// White-hot at the stagnation point (about 6000 K in the shock layer), orange
		// off the shoulder, the speed-dependent glow of the ionised wake behind.
		M->SetVectorParameterValue(TEXT("HotColor"), FMath::Lerp(PlanetSimFx::BlackBodyColor(5200.0), Color, 0.35f));
		M->SetVectorParameterValue(TEXT("MidColor"), FMath::Lerp(FLinearColor(1.0f, 0.45f, 0.12f), Color, 0.35f));
		M->SetVectorParameterValue(TEXT("WakeColor"), Color);
	}

	// The glow lights the hull orange from the front.
	if (!PlasmaLight)
	{
		PlasmaLight = NewObject<UPointLightComponent>(&Vessel);
		PlasmaLight->SetupAttachment(Vessel.GetHull());
		PlasmaLight->SetCastShadows(false);
		PlasmaLight->SetIntensityUnits(ELightUnits::Candelas);
		PlasmaLight->RegisterComponent();
	}
	const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	PlasmaLight->SetVisibility(true);
	PlasmaLight->SetWorldLocation(Vessel.GetCenterOfMassWorld() + Motion * ((Extent + 0.5 * Standoff) * PlanetSim::UnrealUnitsPerMeter));
	PlasmaLight->SetAttenuationRadius(static_cast<float>((HalfWidth * 6.0 + 2.0 * Extent) * PlanetSim::UnrealUnitsPerMeter));
	PlasmaLight->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.5f, 0.2f), Color, 0.4f));
	PlasmaLight->SetIntensity(static_cast<float>(4.0e3 * Level * HalfWidth * HalfWidth) * (0.9f + 0.1f * FMath::PerlinNoise1D(Time * 17.0f)));

	// Sparks and flakes streaming off the hot side.
	if (AFxManager* Particles = Fx(Vessel); Particles && PlasmaLevel > 0.3)
	{
		const FVector AirWorld = Vessel.GetHull()->GetPhysicsLinearVelocity() - Air.AirVelocityWorld * PlanetSim::UnrealUnitsPerMeter;
		SparkCarry += static_cast<float>(90.0 * PlasmaLevel * Dt);
		for (; SparkCarry >= 1.0f; SparkCarry -= 1.0f)
		{
			FFxParticle Spark;
			Spark.bAdditive = true;
			const FVector Lateral = FVector::VectorPlaneProject(FMath::VRand(), Motion).GetSafeNormal();
			Spark.Position = Vessel.GetCenterOfMassWorld() + Motion * static_cast<float>(Extent * 60.0) + Lateral * Random(0.5f, 1.1f) * static_cast<float>(HalfWidth * 100.0);
			Spark.Velocity = Vessel.GetHull()->GetPhysicsLinearVelocity() * Random(0.3f, 0.9f) + AirWorld * 0.1f + Lateral * Random(100.0f, 600.0f);
			Spark.Life = Random(0.4f, 1.2f);
			Spark.Size0 = Random(20.0f, 70.0f);
			Spark.Size1 = 5.0f;
			Spark.Color0 = FLinearColor(1.0f, 0.7f, 0.3f, 12.0f);
			Spark.Color1 = FLinearColor(1.0f, 0.3f, 0.05f, 0.0f);
			Spark.Drag = 3.0f;
			Particles->Spawn(Spark);
		}
	}
}

void UVesselFxComponent::UpdateVaporCone(AVessel& Vessel, const FAtmosphereState& Air)
{
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	VaporLevel = PlanetSimFx::VaporConeIntensity(Conditions.Mach, Air.Density);
	const double AirSpeed = Air.AirVelocityWorld.Size();
	if (VaporLevel <= 0.02 || AirSpeed < 1.0)
	{
		if (VaporCone)
		{
			VaporCone->SetVisibility(false);
		}
		return;
	}
	if (!VaporCone)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		VaporCone = NewFxMesh(Vessel, Material, VesselFxPrivate::VaporMaterialPath);
		VaporCone->SetUsingAbsoluteScale(true);
		VaporMaterial = Material;
		VesselFxPrivate::BuildCollarMesh(VaporCone);
		if (VaporMaterial)
		{
			VaporMaterial->SetScalarParameterValue(TEXT("Seed"), VesselFxPrivate::Random(0.0f, 100.0f));
		}
	}
	const vessel::VesselModel& Model = Vessel.GetModel();
	double MaxRadius = 1.0;
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		MaxRadius = FMath::Max(MaxRadius, Model.Definition(Index).MaxRadius());
	}
	const FVector Motion = Air.AirVelocityWorld / AirSpeed;
	const double Length = Model.MaxZ() - Model.MinZ();
	const FVector Apex = Vessel.GetCenterOfMassWorld() + Motion * (Length * 0.25 * PlanetSim::UnrealUnitsPerMeter);
	VaporCone->SetWorldLocationAndRotation(Apex, FRotationMatrix::MakeFromX(-Motion).ToQuat());
	VaporCone->SetWorldScale3D(FVector(MaxRadius * 5.0, MaxRadius * 2.4, MaxRadius * 2.4));
	VaporCone->SetVisibility(true);
	if (VaporMaterial)
	{
		VaporMaterial->SetScalarParameterValue(TEXT("Intensity"), static_cast<float>(FMath::Min(1.0, 1.1 * VaporLevel)));
	}
}

void UVesselFxComponent::OnPartDestroyed(const FVector& Location, const FVector& Velocity, double PropellantKg, bool bBurnedUp)
{
	AFxManager* Particles = GetOwner() ? Fx(*CastChecked<AVessel>(GetOwner())) : nullptr;
	if (!Particles)
	{
		return;
	}
	// Bigger with more propellant on board; a burn-up is a smaller flash.
	const float Scale = static_cast<float>(FMath::Clamp(0.6 + FMath::Pow(PropellantKg / 3000.0, 1.0 / 3.0), 0.5, 4.0)) * (bBurnedUp ? 0.6f : 1.0f);
	Particles->SpawnExplosion(Location, Velocity, Scale);
	ShakeKick = FMath::Min(1.5f, ShakeKick + Scale * 0.5f);
	TriggerEvent(FMath::Min(1.0f, 0.5f + 0.25f * Scale), 900.0f, 0.85f, 35.0f, 0.4f, 1.1f);
}

void UVesselFxComponent::OnSeparation(const FVector& Location, const FVector& Axis, const FVector& Velocity, double Radius)
{
	if (AFxManager* Particles = GetOwner() ? Fx(*CastChecked<AVessel>(GetOwner())) : nullptr)
	{
		Particles->SpawnSeparationPuff(Location, Axis, Velocity, static_cast<float>(Radius * PlanetSim::UnrealUnitsPerMeter));
	}
	ShakeKick = FMath::Min(1.5f, ShakeKick + 0.4f);
	TriggerEvent(0.8f, 250.0f, 1.0f, 45.0f, 0.7f, 7.0f);
}

void UVesselFxComponent::OnSplash(const FVector& Location, const FVector& Up, double Speed)
{
	if (AFxManager* Particles = GetOwner() ? Fx(*CastChecked<AVessel>(GetOwner())) : nullptr)
	{
		Particles->SpawnSplash(Location, Up, static_cast<float>(FMath::Clamp(Speed / 8.0, 0.5, 2.5)));
	}
	ShakeKick = FMath::Min(1.5f, ShakeKick + 0.3f);
	TriggerEvent(0.7f, 3500.0f, 0.15f, 60.0f, 0.2f, 2.0f);
}

UPlanetSimSynth* UVesselFxComponent::EnsureSynth(AVessel& Vessel, TObjectPtr<UPlanetSimSynth>& Synth, TObjectPtr<UAudioComponent>& Audio)
{
	if (!Synth)
	{
		Synth = NewObject<UPlanetSimSynth>(this);
		Audio = NewObject<UAudioComponent>(&Vessel);
		Audio->bAutoDestroy = false;
		Audio->bAllowSpatialization = false;  // heard from the cockpit, not the camera
		Audio->SetSound(Synth);
		Audio->RegisterComponent();
		Audio->Play();
	}
	return Synth;
}

void UVesselFxComponent::UpdateAudio(AVessel& Vessel, const FAtmosphereState& Air, double ThrustShare, double SolidShare)
{
	const AUniverseDirector* Director = Vessel.GetDirector();
	bHeard = Director && Director->GetActiveVesselActor() == &Vessel;
	if (!bHeard)
	{
		EngineSoundLevel = WindSoundLevel = 0.0f;
		if (EngineSynth)
		{
			EngineSynth->SetSound(0.0f, 500.0f, 0.5f);
		}
		if (WindSynth)
		{
			WindSynth->SetSound(0.0f, 500.0f, 0.5f);
		}
		return;
	}
	// Engines: loud rumble in air; in vacuum only what carries through the
	// structure, low and muffled.
	const double PressureRatio = FMath::Clamp(Air.Pressure / 101325.0, 0.0, 1.0);
	const double Thrust = FMath::Clamp(ThrustShare / 2.0e6, 0.0, 1.0);
	const float ThrustLevel = static_cast<float>(FMath::Sqrt(Thrust));
	EngineSoundLevel = ThrustLevel * static_cast<float>(FMath::Lerp(0.35, 1.0, FMath::Sqrt(PressureRatio)));
	EnsureSynth(Vessel, EngineSynth, EngineAudio)->SetSound(EngineSoundLevel, static_cast<float>(250.0 + 2500.0 * FMath::Sqrt(PressureRatio)),
		static_cast<float>(0.8 - 0.4 * SolidShare), 42.0f, 0.12f * ThrustLevel);

	// Wind and plasma roar with dynamic pressure.
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	const double Buffet = FMath::Clamp(Conditions.DynamicPressure / 30000.0, 0.0, 1.0);
	WindSoundLevel = static_cast<float>(FMath::Clamp(0.6 * FMath::Pow(Buffet, 0.7) + 0.4 * PlasmaLevel, 0.0, 1.0));
	EnsureSynth(Vessel, WindSynth, WindAudio)->SetSound(WindSoundLevel, static_cast<float>(350.0 + 1500.0 * FMath::Min(Conditions.Mach / 3.0, 1.0)), 0.35f);
}

void UVesselFxComponent::TriggerEvent(float Level, float CutoffHz, float BrownShare, float ToneHz, float ToneLevel, float Decay)
{
	AVessel* Vessel = Cast<AVessel>(GetOwner());
	if (!Vessel || !bHeard)
	{
		return;
	}
	EnsureSynth(*Vessel, EventSynth, EventAudio)->Trigger(Level, CutoffHz, BrownShare, ToneHz, ToneLevel, Decay);
}
