#include "FX/VesselFxComponent.h"

#include "Algo/Reverse.h"
#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

#include "Flight/OrbitCameraComponent.h"
#include "Flight/QualitySettings.h"
#include "FX/FxManager.h"
#include "FX/ProceduralSound.h"
#include "Planets/SiteActor.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace VesselFxPrivate
{
	constexpr int32 VolumeSegments = 24;
	constexpr float PlumeGlow = 2.4f;    // emissive scale of a full-throttle kerolox plume
	constexpr float PlasmaGlow = 1.6f;
	constexpr float SmokeGlow = 6.0f;    // how much brighter the flames light the smoke than EngineLight lights the vessel
	constexpr float DelugeSeconds = 14.0f;
	const TCHAR* PlumeMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Plume.M_Plume");
	const TCHAR* PlasmaMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Plasma.M_Plasma");
	const TCHAR* VaporMaterialPath = TEXT("/Game/PlanetSim/Materials/M_Vapor.M_Vapor");
	const TCHAR* HazeMaterialPath = TEXT("/Game/PlanetSim/Materials/M_HeatHaze.M_HeatHaze");
	const TCHAR* ShockMaterialPath = TEXT("/Game/PlanetSim/Materials/M_ShockWave.M_ShockWave");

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

	// Unit cylinder along +X (x 0..100 cm, radius 100) that holds a condensation collar's cloud (M_Vapor).
	void BuildCollarMesh(UProceduralMeshComponent* Mesh)
	{
		UpdateVolumeMesh(Mesh, 102.0, 102.0, 100.0);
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
	PlumeEndRadius = PlumeLength = PlasmaLevel = VaporLevel = ShockLevel = 0.0;
	BurningEngines = VentingTanks = 0;
	DelugeLeft = 0.0f;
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

	// Over the launch pad the flames go down into its trench, and what they make comes out of its ends.
	const AUniverseDirector* Director = Vessel.GetDirector();
	const ASiteActor* Site = Director ? Director->GetSite() : nullptr;
	double AbovePad = 0.0, AsidePad = 0.0;
	const bool bOverPad = Site && Director->GetPadClearance(Vessel, AbovePad, AsidePad) && AsidePad < 12.0 && AbovePad > -2.0 && AbovePad < 100.0;
	FVector Mouths[2], Ways[2];
	if (bOverPad)
	{
		Site->GetTrenchMouths(Mouths, Ways);
	}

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
		const AVessel::FEngineTest* Test = Vessel.EngineTest ? &*Vessel.EngineTest : nullptr;
		const double Throttle = Test ? Test->Fraction : Engine.throttleable ? Vessel.GetThrottle() : 1.0;
		const double Started = Test ? 1.0 : Vessel.GetEngineStart().Of(Engine);
		if (Throttle <= 0.0 || Started <= 0.02)
		{
			continue;
		}
		const double Fraction = Test ? Test->Fraction : (Engine.minThrottle + (1.0 - Engine.minThrottle) * Throttle) * Started;
		const EPropellantKind Kind = PropellantKind(Engine);
		const FPlumeShape Shape = Test ? PlumeShape(Test->JetRadius, Test->AmbientPressure, Fraction, Kind, Test->ExitPressure)
									   : PlumeShape(Engine.ClusterRadius(Definition.profile.front().radius), Air.Pressure, Fraction, Kind,
											 ExitPressure(Engine.ispSeaLevel, Engine.ispVacuum));
		// The flame comes out where the gimbal points the nozzles.
		const FQuat Turn = Vessel.GetNozzleTurn(Index);
		const FVector Pivot = PlanetSim::ToUnreal(astro::Vec3d(0.0, 0.0, Engine.gimbalZ));
		const FQuat PartRotation = PlanetSim::RotationToUnreal(Part.rotation.ToMatrix());
		const FVector Nozzle = Hull.TransformPosition(PlanetSim::ToUnreal(Part.position) +
			PartRotation.RotateVector(Pivot + Turn.RotateVector(PlanetSim::ToUnreal(Engine.thrustPoint) - Pivot)));
		const FVector Exhaust = HullRotation.RotateVector(PartRotation.RotateVector(Turn.RotateVector(PlanetSim::DirectionToUnreal(-Engine.thrustDirection)))).GetSafeNormal();

		FPlume& Plume = Plumes.FindOrAdd(Part.id);
		if (!Plume.Mesh)
		{
			UMaterialInstanceDynamic* Material = nullptr;
			Plume.Mesh = NewFxMesh(Vessel, Material, PlumeMaterialPath);
			Plume.Material = Material;
			Plume.Seed = Random(0.0f, 100.0f);
		}
		const FVector Side = HullRotation.RotateVector(PlanetSim::DirectionToUnreal(Part.rotation.Rotate({1.0, 0.0, 0.0})));
		const double ToBucket = Test && Test->bDeflected ? FVector::DotProduct(Test->DeflectAt - Nozzle, Exhaust) / PlanetSim::UnrealUnitsPerMeter : 0.0;
		const bool bDeflected = ToBucket > 0.0 && Shape.Length > ToBucket;
		UpdatePlume(Plume, Nozzle, Exhaust, Side, Shape, Kind, Engine, bDeflected ? ToBucket : 0.0, Test ? Test->WallRadius : 0.0);
		if (Test && Plume.Material)
		{
			Plume.Material->SetScalarParameterValue(TEXT("Soot"), static_cast<float>(FMath::Clamp(PlumeLook(Kind).Soot * Test->Soot, 0.0, 1.0)));
		}
		if (bDeflected && Test->WallRadius <= 0.0)
		{
			DeflectPlume(Vessel, *Test, Shape, ToBucket, Kind, Engine, Seen);
		}
		// The hot gas goes on past the flame, spreading as it mixes with the air: no haze without air.
		UpdateHaze(Vessel, Plume.Haze, Nozzle, Exhaust, 2.0 * Shape.ExitRadius, 2.0 * Shape.ExitRadius + 0.28 * Shape.Length, 2.0 * Shape.Length,
			0.35 * Shape.ExitRadius + 0.1, 60.0, 0.0035 * FMath::Min(DensityRatio * 1.5, 1.0) * FMath::Sqrt(Fraction));
		Seen.Add(Part.id);
		++BurningEngines;
		PlumeEndRadius = FMath::Max(PlumeEndRadius, Shape.EndRadius);
		PlumeLength = FMath::Max(PlumeLength, Shape.Length);
		LightLocation += Nozzle + Exhaust * (Shape.Length * 0.15 * PlanetSim::UnrealUnitsPerMeter);
		LightColor += PlumeColor(Kind) * static_cast<float>(Fraction * FlameLight(Kind));
		LightPower += (bDeflected ? 1.5 : 1.0) * Fraction * FlameLight(Kind) * Shape.ExitRadius * Shape.ExitRadius;
		ThrustShare += Fraction * Engine.thrustVacuum;
		SolidShare += Kind == EPropellantKind::Solid ? Fraction * Engine.thrustVacuum : 0.0;

		// Smoke or steam from the end of the flame, thick in dense air.
		if (Particles)
		{
			const double Smoke = SmokeAmount(Kind) * FMath::Clamp(DensityRatio * 1.5, 0.05, 1.0);
			Plume.SmokeCarry += bDeflected ? 0.0f : static_cast<float>(Smoke * 45.0 * Fraction * Dt);  // the bucket makes its own clouds
			const bool bSteam = Kind == EPropellantKind::Hydrolox || Kind == EPropellantKind::Methalox;
			for (; Plume.SmokeCarry >= 1.0f; Plume.SmokeCarry -= 1.0f)
			{
				FFxParticle Puff;
				const float Along = Random(0.7f, 1.0f) * static_cast<float>(Shape.Length * PlanetSim::UnrealUnitsPerMeter);
				if (bOverPad && Along > (AbovePad + 4.0) * PlanetSim::UnrealUnitsPerMeter)
				{
					continue;  // it ends in the trench: below
				}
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
			if (Entry.Value.Haze.Mesh)
			{
				Entry.Value.Haze.Mesh->SetVisibility(false);
			}
		}
	}

	// Off the test stand's bucket: water boiled off it, and the engine's own smoke.
	if (Particles && BurningEngines > 0 && Vessel.EngineTest && Vessel.EngineTest->bDeflected)
	{
		const AVessel::FEngineTest& Test = *Vessel.EngineTest;
		const float Force = static_cast<float>(FMath::Clamp(FMath::Sqrt(ThrustShare / 4.0e6), 0.12, 1.5));
		const FVector Side = FVector::CrossProduct(Test.DeflectWay, Up);
		GroundCarry += (14.0f + 26.0f * FMath::Min(Force, 1.0f)) * Dt;
		for (; GroundCarry >= 1.0f; GroundCarry -= 1.0f)
		{
			FFxParticle Cloud;
			const float Along = Random(0.0f, 1.0f);
			Cloud.Position = Test.DeflectEnd + Test.DeflectWay * (Along * 2600.0f * Force) + Side * Random(-350.0f, 350.0f) * (0.4f + Force) + Up * Random(0.0f, 250.0f);
			Cloud.Velocity = AirWorld + (Test.DeflectWay * Random(2500.0f, 5200.0f) + Side * Random(-700.0f, 700.0f) + Up * Random(100.0f, 900.0f)) * Force;
			Cloud.Life = Random(5.0f, 9.0f);
			Cloud.Size0 = Random(500.0f, 850.0f) * (0.35f + 0.65f * Force);
			Cloud.Size1 = Cloud.Size0 * Random(4.0f, 7.0f);
			const float Grey = Random(0.72f, 0.86f);
			Cloud.Color0 = FLinearColor(Grey, Grey, Grey * 0.98f, 0.65f);
			Cloud.Color1 = FLinearColor(Grey, Grey, Grey, 0.0f);
			Cloud.Drag = 0.75f;
			Cloud.Rise = 170.0f;
			Particles->Spawn(Cloud);
		}
	}
	// Steam and smoke out of both ends of the trench, less as the vessel climbs away from it.
	else if (Particles && BurningEngines > 0 && bOverPad)
	{
		const float Share = static_cast<float>(1.0 - FMath::Clamp((AbovePad - 30.0) / 70.0, 0.0, 1.0));
		const float Force = static_cast<float>(FMath::Clamp(FMath::Sqrt(ThrustShare / 7.0e6), 0.3, 1.6));
		GroundCarry += 115.0f * Share * FMath::Min(Force, 1.0f) * Dt;
		for (; GroundCarry >= 1.0f; GroundCarry -= 1.0f)
		{
			const int32 End = FMath::RandBool() ? 1 : 0;
			const FVector Side = FVector::CrossProduct(Ways[End], Up);
			FFxParticle Cloud;
			Cloud.Position = Mouths[End] + Side * Random(-600.0f, 600.0f) + Up * Random(-250.0f, 250.0f);
			Cloud.Velocity = AirWorld + (Ways[End] * Random(3500.0f, 6500.0f) + Side * Random(-900.0f, 900.0f) + Up * Random(100.0f, 1300.0f)) * Force;
			Cloud.Life = Random(8.0f, 14.0f);
			Cloud.Size0 = Random(800.0f, 1250.0f);
			Cloud.Size1 = Cloud.Size0 * Random(4.0f, 6.5f);
			const float Grey = Random(0.72f, 0.85f);
			Cloud.Color0 = FLinearColor(Grey, Grey, Grey * 0.98f, 0.6f);
			Cloud.Color1 = FLinearColor(Grey, Grey, Grey, 0.0f);
			Cloud.Drag = 0.75f;
			Cloud.Rise = 160.0f;
			Particles->Spawn(Cloud);
		}
	}
	// Ground clouds elsewhere: the exhaust hitting the ground or the sea.
	else if (Particles && BurningEngines > 0 && Air.SurfaceAltitude < 150.0 && !Vessel.EngineTest)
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
	if (Particles && Vessel.GetDirector()->GetActiveVesselActor() == &Vessel)
	{
		const FLinearColor Glow = BurningEngines > 0 ? EngineLight->GetLightColor() * (SmokeGlow * EngineLight->Intensity) : FLinearColor::Black;
		if (BurningEngines > 0 || !GlowShown.IsAlmostBlack())
		{
			Particles->SetGlow(BurningEngines > 0 ? LightLocation / BurningEngines : FVector::ZeroVector, Glow);
			GlowShown = Glow;
		}
	}
	UpdatePad(Vessel, Air, AirWorld, Up, bOverPad, Dt);

	UpdatePlasma(Vessel, Air, Dt);
	UpdateVaporCone(Vessel, Air);
	UpdateShockWave(Vessel, Air);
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

void UVesselFxComponent::UpdatePad(AVessel& Vessel, const FAtmosphereState& Air, const FVector& AirWorld, const FVector& Up, bool bOverPad, float Dt)
{
	using namespace VesselFxPrivate;
	AFxManager* Particles = Fx(Vessel);
	const ASiteActor* Site = Vessel.GetDirector() ? Vessel.GetDirector()->GetSite() : nullptr;
	if (bOverPad && BurningEngines > 0)
	{
		DelugeLeft = DelugeSeconds;
	}
	DelugeLeft = FMath::Max(0.0f, DelugeLeft - Dt);
	VentingTanks = 0;
	if (!Particles)
	{
		return;
	}
	if (DelugeLeft > 0.0f && Site && !Site->IsHidden())
	{
		// Water from the launch table's nozzles into the hole in its middle, dwindling at the end.
		const float Flow = FMath::Min(1.0f, 0.4f * DelugeLeft);
		DelugeCarry += 300.0f * Dt;
		for (; DelugeCarry >= 1.0f; DelugeCarry -= 1.0f)
		{
			FVector Place, Way;
			Site->GetDelugeNozzle(FMath::RandRange(0, ASiteActor::DelugeNozzles - 1), Place, Way);
			FFxParticle Water;
			Water.Velocity = AirWorld + Way * (Random(800.0f, 1250.0f) * Flow) + Up * Random(50.0f, 260.0f) + FMath::VRand() * 110.0f;
			Water.Position = Place + (Water.Velocity - AirWorld) * Random(0.0f, Dt);
			Water.Life = Random(0.6f, 0.95f);
			Water.Size0 = Random(30.0f, 45.0f);
			Water.Size1 = Random(120.0f, 200.0f);
			Water.Color0 = FLinearColor(0.9f, 0.95f, 1.0f, 0.75f);
			Water.Color1 = FLinearColor(0.9f, 0.95f, 1.0f, 0.0f);
			Water.Rise = -980.0f;
			Particles->Spawn(Water);
		}
	}

	// Cold tanks, near the ground: their oxygen (or hydrogen, or methane) boils off until the engines
	// start, then the ice on them comes off.
	const double Speed = AirWorld.Size() / PlanetSim::UnrealUnitsPerMeter;
	const FVector HullVelocity = Vessel.GetHull()->GetPhysicsLinearVelocity();
	const double ShipSpeed = (HullVelocity - AirWorld).Size() / PlanetSim::UnrealUnitsPerMeter;
	if (Air.Density < 0.2 || Air.SurfaceAltitude > 600.0 || ShipSpeed > 120.0 || Speed > 1.0e4)
	{
		return;
	}
	struct FColdTank
	{
		FVector Place;  // vessel frame, m: its middle
		double Radius, Low, High;
	};
	TArray<FColdTank, TInlineAllocator<8>> Tanks;
	const vessel::VesselModel& Model = Vessel.GetModel();
	for (int32 Index = 0; Index < Model.PartCount() && Tanks.Num() < 8; ++Index)
	{
		const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model.Definition(Index);
		const double Cold = Part.resources[static_cast<int32>(vessel::Resource::LOX)] + Part.resources[static_cast<int32>(vessel::Resource::LH2)]
			+ Part.resources[static_cast<int32>(vessel::Resource::LCH4)];
		if (Definition.tank && Cold > 1.0 && Definition.Height() > 1.0)
		{
			Tanks.Add({FVector(Part.position.x, Part.position.y, Part.position.z), Definition.MaxRadius(), Definition.MinZ(), Definition.MaxZ()});
		}
	}
	if (Tanks.IsEmpty())
	{
		return;
	}
	const FTransform& Hull = Vessel.GetHull()->GetComponentTransform();
	auto OnSkin = [&Hull](const FColdTank& Tank, double Angle, double Height, FVector& OutWay) {
		const astro::Vec3d Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		OutWay = Hull.TransformVectorNoScale(PlanetSim::DirectionToUnreal(Out));
		return Hull.TransformPosition(PlanetSim::ToUnreal(astro::Vec3d(Tank.Place.X + Tank.Radius * Out.x, Tank.Place.Y + Tank.Radius * Out.y, Tank.Place.Z + Height)));
	};
	if (BurningEngines == 0 && ShipSpeed < 5.0)
	{
		VentingTanks = Tanks.Num();
		VentCarry += 14.0f * Tanks.Num() * Dt;
		for (; VentCarry >= 1.0f; VentCarry -= 1.0f)
		{
			const int32 Chosen = FMath::RandRange(0, Tanks.Num() - 1);
			const FColdTank& Tank = Tanks[Chosen];
			FVector Way;
			FFxParticle Wisp;
			// One vent on each tank, below its top, on the side away from the service tower.
			Wisp.Position = OnSkin(Tank, 0.9 - 1.1 * Chosen, Tank.High - FMath::Min(1.2, 0.2 * (Tank.High - Tank.Low)), Way) + Way * 10.0;
			Wisp.Velocity = AirWorld + Way * Random(120.0f, 480.0f) + FMath::VRand() * 40.0f;
			Wisp.Life = Random(2.0f, 5.5f);
			Wisp.Size0 = Random(25.0f, 40.0f);
			Wisp.Size1 = Random(260.0f, 420.0f);
			Wisp.Color0 = FLinearColor(0.95f, 0.97f, 1.0f, 0.42f);
			Wisp.Color1 = FLinearColor(0.95f, 0.97f, 1.0f, 0.0f);
			Wisp.Drag = 0.9f;
			Wisp.Rise = -45.0f;  // cold, so it sinks
			Particles->Spawn(Wisp);
		}
	}
	else if (BurningEngines > 0)
	{
		IceCarry += 60.0f * Tanks.Num() * Dt;
		for (; IceCarry >= 1.0f; IceCarry -= 1.0f)
		{
			const FColdTank& Tank = Tanks[FMath::RandRange(0, Tanks.Num() - 1)];
			FVector Way;
			FFxParticle Flake;
			Flake.Position = OnSkin(Tank, Random(0.0f, UE_TWO_PI), FMath::Lerp(Tank.Low, Tank.High, FMath::FRand()), Way) + Way * 8.0;
			Flake.Velocity = HullVelocity + Way * Random(20.0f, 160.0f) + FMath::VRand() * 60.0f;
			Flake.Life = Random(2.0f, 3.5f);
			Flake.Size0 = Flake.Size1 = Random(12.0f, 48.0f);
			Flake.Color0 = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
			Flake.Color1 = FLinearColor(1.0f, 1.0f, 1.0f, 0.6f);
			Flake.Drag = 0.35f;
			Flake.Rise = -980.0f;
			Particles->Spawn(Flake);
		}
	}
}

void UVesselFxComponent::UpdatePlume(FPlume& Plume, const FVector& Nozzle, const FVector& Exhaust, const FVector& Side, const PlanetSimFx::FPlumeShape& Shape,
	PlanetSimFx::EPropellantKind Kind, const vessel::EngineModule& Engine, double Cut, double Wall)
{
	using namespace VesselFxPrivate;
	using namespace PlanetSimFx;
	// The bounding cone encloses the plume and its glowing mixing layer (1.6 times
	// the jet radius). The profile bulges out near the nozzle in vacuum; the
	// material clips the field to the cone.
	// In vacuum it fans out wide, and is thin.
	const double Vacuum = FMath::SmoothStep(0.75, 1.0, Shape.Expansion);
	const double EndRadius = Shape.EndRadius * (1.0 + 0.9 * Vacuum);
	const double Bound0 = 1.6 * (1.08 * Shape.ExitRadius + 0.3 * (EndRadius - Shape.ExitRadius));
	const double Bound1 = 1.6 * 1.05 * EndRadius;
	const double Cm = PlanetSim::UnrealUnitsPerMeter;
	UpdateVolumeMesh(Plume.Mesh, Bound0 * Cm, Bound1 * Cm, Shape.Length * Cm);
	Plume.Mesh->SetWorldLocationAndRotation(Nozzle, FRotationMatrix::MakeFromXY(Exhaust, Side).ToQuat());
	Plume.Mesh->SetVisibility(true);
	UMaterialInstanceDynamic* M = Plume.Material;
	if (!M)
	{
		return;
	}
	const FPlumeLook Look = PlumeLook(Kind);
	auto Set = [M](const TCHAR* Name, double Value) { M->SetScalarParameterValue(Name, static_cast<float>(Value)); };
	Set(TEXT("R0"), Shape.ExitRadius);
	Set(TEXT("R1"), EndRadius);
	Set(TEXT("Len"), Shape.Length);
	Set(TEXT("Expo"), FMath::Lerp(FMath::Lerp(1.0, 0.45, Shape.Expansion), 0.65, Vacuum));
	Set(TEXT("Rb0"), Bound0);
	Set(TEXT("Rb1"), Bound1);
	Set(TEXT("Lambda"), FMath::Max(Shape.CellSpacing, 0.1));
	Set(TEXT("Cells"), Shape.Diamonds);
	Set(TEXT("CellVis"), Shape.CellVisibility);
	Set(TEXT("MachDisk"), Shape.MachDisk);
	Set(TEXT("Rj"), Shape.JetRadius);
	Set(TEXT("Vacuum"), Vacuum);
	Set(TEXT("Bright"), PlumeGlow * Shape.Brightness * (1.0 + 1.5 * Vacuum));  // the material thins it out from the nozzle on
	Set(TEXT("FlameK"), Look.FlameStrength * FMath::Lerp(1.0, 0.4, Vacuum));
	Set(TEXT("ShockK"), Look.ShockStrength);
	Set(TEXT("Turb"), Look.Turbulence);
	Set(TEXT("Soot"), Look.Soot);
	Set(TEXT("Opaque"), Look.Opaque);
	Set(TEXT("Steps"), PlanetSimQuality::VolumeSteps());
	Set(TEXT("Seed"), Plume.Seed);
	Set(TEXT("FlowSpeed"), 12.0);
	Set(TEXT("Cut"), Cut > 0.0 ? Cut : 1.0e6);
	Set(TEXT("Wall"), Wall > 0.0 ? Wall : 1.0e6);
	// A cluster's jets run side by side before they join into one, sooner where they can spread.
	Set(TEXT("RingCount"), Engine.nozzleRing);
	Set(TEXT("RingRadius"), Engine.nozzleRingRadius);
	Set(TEXT("NozzleRadius"), Engine.NozzleRadius(Shape.ExitRadius));
	Set(TEXT("JoinLength"), FMath::Lerp(14.0, 3.0, Shape.Expansion) * Engine.NozzleRadius(Shape.ExitRadius));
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
		if (WakeHaze.Mesh)
		{
			WakeHaze.Mesh->SetVisibility(false);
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
	UpdateHaze(Vessel, WakeHaze, Vessel.GetCenterOfMassWorld(), -Motion, 1.3 * HalfWidth, 2.5 * HalfWidth, 1.5 * Wake, 0.3 * HalfWidth + 0.1, 45.0,
		0.003 * FMath::Min(1.0, 2.0 * Level));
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
	ShownCollars = 0;
	if (VaporLevel > 0.02 && AirSpeed >= 1.0)
	{
		UpdateOutline(Vessel);
		const FVector Motion = Air.AirVelocityWorld / AirSpeed;
		const FVector Nose = Vessel.GetNoseDirection();
		const double Along = FVector::DotProduct(Nose, Motion);
		const bool bEndOn = FMath::Abs(Along) > 0.85;
		constexpr int32 MaxCollars = 4;
		TArray<double> Flow = Outline;  // front to back
		if (Along < 0.0)
		{
			Algo::Reverse(Flow);
		}
		TArray<PlanetSimFx::FCollar> Stations;
		if (bEndOn)
		{
			Stations = PlanetSimFx::CollarStations(Flow, OutlineStep, MaxCollars);
		}
		if (Stations.IsEmpty())
		{
			// Broadside, or a body without shoulders: one, round the front quarter.
			Stations.Add({0.25 * OutlineStep * Flow.Num(), FMath::Max(1.0, FMath::Max(Flow)), 1.0});
		}
		const double FrontZ = Along >= 0.0 ? OutlineTop : OutlineTop - OutlineStep * (Outline.Num() - 1);
		const FVector Front = Vessel.GetHull()->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, FrontZ * PlanetSim::UnrealUnitsPerMeter));
		const FQuat Axis = FRotationMatrix::MakeFromX(bEndOn ? (Along >= 0.0 ? -Nose : Nose) : -Motion).ToQuat();
		for (const PlanetSimFx::FCollar& Station : Stations)
		{
			if (ShownCollars == Collars.Num())
			{
				FCollarMesh& New = Collars.AddDefaulted_GetRef();
				UMaterialInstanceDynamic* Material = nullptr;
				New.Mesh = NewFxMesh(Vessel, Material, VesselFxPrivate::VaporMaterialPath);
				New.Mesh->SetUsingAbsoluteScale(true);
				New.Material = Material;
				VesselFxPrivate::BuildCollarMesh(New.Mesh);
				if (Material)
				{
					Material->SetScalarParameterValue(TEXT("Seed"), VesselFxPrivate::Random(0.0f, 100.0f));
				}
			}
			FCollarMesh& Collar = Collars[ShownCollars];
			const bool bMain = ShownCollars == 0;
			++ShownCollars;
			// The strongest is the wide bell; the others are short rings close to the skin.
			const double Width = (bMain ? 2.4 : 1.65 + 0.35 * Station.Strength) * Station.Radius;
			const double Length = (bMain ? 5.0 : 1.2 + 1.2 * Station.Strength) * Station.Radius;
			Collar.Mesh->SetWorldLocationAndRotation(Front + Axis.GetForwardVector() * (Station.X * PlanetSim::UnrealUnitsPerMeter), Axis);
			Collar.Mesh->SetWorldScale3D(FVector(Length, Width, Width));
			Collar.Mesh->SetVisibility(true);
			if (Collar.Material)
			{
				// The weaker ones come and go within a narrower band round Mach 1.
				const double Level = bMain ? 1.1 * VaporLevel : FMath::Max(0.0, 1.5 * VaporLevel - 0.6) * Station.Strength;
				Collar.Material->SetScalarParameterValue(TEXT("Intensity"), static_cast<float>(FMath::Min(1.0, Level)));
				Collar.Material->SetScalarParameterValue(TEXT("Body"), static_cast<float>(Station.Radius / Width));
				Collar.Material->SetScalarParameterValue(TEXT("Aspect"), static_cast<float>(Length / Width));
			}
		}
	}
	for (int32 Index = ShownCollars; Index < Collars.Num(); ++Index)
	{
		Collars[Index].Mesh->SetVisibility(false);
	}
}

void UVesselFxComponent::UpdateOutline(const AVessel& Vessel)
{
	const vessel::VesselModel& Model = Vessel.GetModel();
	uint32 Key = 1;
	for (const vessel::CraftPart& Part : Model.GetCraft().parts)
	{
		Key = HashCombine(Key, GetTypeHash(Part.id));
	}
	if (Key == OutlineKey && !Outline.IsEmpty())
	{
		return;
	}
	OutlineKey = Key;
	OutlineTop = Model.MaxZ();
	const double Length = FMath::Max(Model.MaxZ() - Model.MinZ(), 0.5);
	const int32 Count = FMath::Clamp(FMath::CeilToInt32(Length / 0.2), 8, 600);
	OutlineStep = Length / (Count - 1);
	Outline.Init(0.0, Count);
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
		const std::vector<vessel::ProfilePoint>& Profile = Model.Definition(Index).profile;
		// The stack only: what stands beside it has its own flow.
		if (Profile.size() < 2 || FMath::Square(Part.position.x) + FMath::Square(Part.position.y) > 0.01)
		{
			continue;
		}
		for (int32 Point = 0; Point < Count; ++Point)
		{
			const double Z = OutlineTop - Point * OutlineStep - Part.position.z;
			for (size_t P = 1; P < Profile.size(); ++P)
			{
				const vessel::ProfilePoint& A = Profile[P - 1];
				const vessel::ProfilePoint& B = Profile[P];
				if (Z >= A.z - 1e-6 && Z <= B.z + 1e-6)
				{
					const double T = B.z > A.z ? FMath::Clamp((Z - A.z) / (B.z - A.z), 0.0, 1.0) : 1.0;
					Outline[Point] = FMath::Max(Outline[Point], FMath::Lerp(A.radius, B.radius, T));
				}
			}
		}
	}
	// Air passes over what is hidden between two wider places (an engine inside an interstage).
	TArray<double> Behind = Outline;
	for (int32 Index = Count - 2; Index >= 0; --Index)
	{
		Behind[Index] = FMath::Max(Behind[Index], Behind[Index + 1]);
	}
	double Before = 0.0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Before = FMath::Max(Before, Outline[Index]);
		Outline[Index] = FMath::Min(Before, Behind[Index]);
	}
}

void UVesselFxComponent::UpdateShockWave(AVessel& Vessel, const FAtmosphereState& Air)
{
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	const double AirSpeed = Air.AirVelocityWorld.Size();
	ShockLevel = AirSpeed > 1.0 ? PlanetSimFx::ShockWaveIntensity(Conditions.Mach, Air.Density) : 0.0;
	if (ShockLevel <= 0.02 || !PlanetSimQuality::HeatHaze())
	{
		if (ShockWave)
		{
			ShockWave->SetVisibility(false);
		}
		return;
	}
	if (!ShockWave)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		ShockWave = NewFxMesh(Vessel, Material, VesselFxPrivate::ShockMaterialPath);
		ShockMaterial = Material;
	}
	const vessel::VesselModel& Model = Vessel.GetModel();
	double BodyRadius = 0.5;
	for (int32 Index = 0; Index < Model.PartCount(); ++Index)
	{
		BodyRadius = FMath::Max(BodyRadius, Model.Definition(Index).MaxRadius());
	}
	constexpr double Cm = PlanetSim::UnrealUnitsPerMeter;
	const FVector Motion = Air.AirVelocityWorld / AirSpeed;
	const double BodyLength = Model.MaxZ() - Model.MinZ();
	const double Along = FMath::Abs(FVector::DotProduct(Vessel.GetNoseDirection(), Motion));
	const double HalfLength = 0.5 * BodyLength * Along + BodyRadius * FMath::Sqrt(FMath::Max(0.0, 1.0 - Along * Along));
	const FVector Middle = Vessel.GetHull()->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, 0.5 * (Model.MaxZ() + Model.MinZ()) * Cm));
	// The waves go on for kilometres; these fade out a few body lengths back.
	const double Slope = PlanetSimFx::MachConeSlope(Conditions.Mach);
	const double Length = 7.0 * HalfLength + 4.0 * BodyRadius;
	const double Standoff = 0.3 * BodyRadius;
	const double Bound0 = 0.2 * BodyRadius;
	const double Bound1 = Bound0 + 1.02 * Slope * Length;
	VesselFxPrivate::UpdateVolumeMesh(ShockWave, Bound0 * Cm, Bound1 * Cm, Length * Cm);
	ShockWave->SetWorldLocationAndRotation(Middle + Motion * ((HalfLength + Standoff) * Cm), FRotationMatrix::MakeFromX(-Motion).ToQuat());
	ShockWave->SetVisibility(true);
	if (UMaterialInstanceDynamic* M = ShockMaterial)
	{
		auto Set = [M](const TCHAR* Name, double Value) { M->SetScalarParameterValue(Name, static_cast<float>(Value)); };
		Set(TEXT("Len"), Length);
		Set(TEXT("Rb0"), Bound0);
		Set(TEXT("Rb1"), Bound1);
		Set(TEXT("Slope"), Slope);
		Set(TEXT("Body"), 2.0 * HalfLength + Standoff);
		Set(TEXT("Radius"), BodyRadius);
		Set(TEXT("Strength"), 0.0005 * ShockLevel);
		Set(TEXT("Dark"), 0.16 * ShockLevel);
	}
}

void UVesselFxComponent::UpdateHaze(AVessel& Vessel, FHaze& Haze, const FVector& Start, const FVector& Direction, double Radius0, double Radius1,
	double Length, double Size, double FlowSpeed, double Strength)
{
	if (Strength < 1e-4 || !PlanetSimQuality::HeatHaze())
	{
		if (Haze.Mesh)
		{
			Haze.Mesh->SetVisibility(false);
		}
		return;
	}
	if (!Haze.Mesh)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		Haze.Mesh = NewFxMesh(Vessel, Material, VesselFxPrivate::HazeMaterialPath);
		Haze.Material = Material;
		if (Material)
		{
			Material->SetScalarParameterValue(TEXT("Seed"), VesselFxPrivate::Random(0.0f, 100.0f));
		}
	}
	constexpr double Cm = PlanetSim::UnrealUnitsPerMeter;
	VesselFxPrivate::UpdateVolumeMesh(Haze.Mesh, Radius0 * Cm, Radius1 * Cm, Length * Cm);
	Haze.Mesh->SetWorldLocationAndRotation(Start, FRotationMatrix::MakeFromX(Direction).ToQuat());
	Haze.Mesh->SetVisibility(true);
	if (UMaterialInstanceDynamic* M = Haze.Material)
	{
		auto Set = [M](const TCHAR* Name, double Value) { M->SetScalarParameterValue(Name, static_cast<float>(Value)); };
		Set(TEXT("Len"), Length);
		Set(TEXT("Rb0"), Radius0);
		Set(TEXT("Rb1"), Radius1);
		Set(TEXT("Size"), Size);
		Set(TEXT("FlowSpeed"), FlowSpeed);
		Set(TEXT("Strength"), Strength);
	}
}

bool UVesselFxComponent::IsHazeShown() const
{
	for (const TPair<int32, FPlume>& Entry : Plumes)
	{
		if (Entry.Value.Haze.Mesh && Entry.Value.Haze.Mesh->IsVisible())
		{
			return true;
		}
	}
	return WakeHaze.Mesh && WakeHaze.Mesh->IsVisible();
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

void UVesselFxComponent::DeflectPlume(AVessel& Vessel, const AVessel::FEngineTest& Test, const PlanetSimFx::FPlumeShape& Shape, double ToBucket,
	PlanetSimFx::EPropellantKind Kind, const vessel::EngineModule& Engine, TSet<int32>& Seen)
{
	using namespace PlanetSimFx;
	constexpr int32 Key = -1;  // no part has it
	FPlume& Plume = Plumes.FindOrAdd(Key);
	if (!Plume.Mesh)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		Plume.Mesh = NewFxMesh(Vessel, Material, VesselFxPrivate::PlumeMaterialPath);
		Plume.Material = Material;
		Plume.Seed = VesselFxPrivate::Random(0.0f, 100.0f);
	}
	// Spread over the bucket and slowed down: wider, shorter, without its shock cells.
	const double Round = ToBucket + (Test.DeflectEnd - Test.DeflectAt).Size() / PlanetSim::UnrealUnitsPerMeter;
	FPlumeShape Rest = Shape;
	const double Share = FMath::Clamp(ToBucket / Shape.Length, 0.0, 1.0);
	Rest.ExitRadius = 1.25 * FMath::Lerp(Shape.ExitRadius, Shape.EndRadius, Share);
	Rest.Length = FMath::Max(Shape.Length * 1.15 - 0.6 * Round, 3.0 * Rest.ExitRadius);
	Rest.EndRadius = FMath::Max(1.6 * Shape.EndRadius, 1.5 * Rest.ExitRadius);
	Rest.JetRadius = Rest.ExitRadius;
	Rest.Brightness = Shape.Brightness * FMath::Lerp(0.85, 0.4, Share);
	Rest.Diamonds = 0;
	Rest.CellVisibility = 0.0;
	Rest.MachDisk = 0.0;
	vessel::EngineModule Single = Engine;
	Single.nozzleRing = 0;
	Single.nozzleRadius = Rest.ExitRadius;
	UpdatePlume(Plume, Test.DeflectEnd, Test.DeflectWay, FVector::CrossProduct(FVector::UpVector, Test.DeflectWay).GetSafeNormal(), Rest, Kind, Single, 0.0);
	Seen.Add(Key);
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
	const double PressureRatio = FMath::Clamp((Vessel.EngineTest ? FMath::Max(Vessel.EngineTest->AmbientPressure, 5.0e3) : Air.Pressure) / 101325.0, 0.0, 1.0);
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
