#include "FX/FxManager.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

namespace FxManagerPrivate
{
	constexpr int32 CustomFloats = 5;  // colour, opacity or brightness, seed
	constexpr int32 InstanceStep = 256;
	UInstancedStaticMeshComponent* MakeSpriteMesh(AActor* Owner, const TCHAR* Name, const TCHAR* MaterialPath)
	{
		UInstancedStaticMeshComponent* Mesh = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (Plane.Succeeded())
		{
			Mesh->SetStaticMesh(Plane.Object);
		}
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(MaterialPath);
		if (Material.Succeeded())
		{
			Mesh->SetMaterial(0, Material.Object);
		}
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->NumCustomDataFloats = CustomFloats;
		Mesh->bUseAsOccluder = false;
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		return Mesh;
	}

	float Random(float Lo, float Hi) { return FMath::FRandRange(Lo, Hi); }
}

AFxManager::AFxManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Additive = FxManagerPrivate::MakeSpriteMesh(this, TEXT("AdditiveSprites"), TEXT("/Game/PlanetSim/Materials/M_ParticleAdditive.M_ParticleAdditive"));
	Translucent = FxManagerPrivate::MakeSpriteMesh(this, TEXT("TranslucentSprites"), TEXT("/Game/PlanetSim/Materials/M_ParticleTranslucent.M_ParticleTranslucent"));
	Additive->SetupAttachment(RootComponent);
	Translucent->SetupAttachment(RootComponent);
	Additive->SetTranslucentSortPriority(1);
}

void AFxManager::SetDirector(AUniverseDirector* InDirector)
{
	Director = InDirector;
	if (InDirector && InDirector->GetPostPhysicsComponent())
	{
		AddTickPrerequisiteComponent(InDirector->GetPostPhysicsComponent());
	}
}

void AFxManager::SetGlow(const FVector& Place, const FLinearColor& Candelas)
{
	if (!SmokeLook && Translucent && Translucent->GetMaterial(0))
	{
		SmokeLook = Translucent->CreateDynamicMaterialInstance(0);
	}
	if (SmokeLook)
	{
		SmokeLook->SetVectorParameterValue(TEXT("GlowPlace"), FLinearColor(static_cast<float>(Place.X), static_cast<float>(Place.Y), static_cast<float>(Place.Z), 0.0f));
		SmokeLook->SetVectorParameterValue(TEXT("GlowColor"), Candelas);
	}
}

void AFxManager::Spawn(const FFxParticle& Particle)
{
	if (Particles.Num() >= MaxParticles)
	{
		Particles.RemoveAtSwap(0, EAllowShrinking::No);  // drop one to make room
	}
	Particles.Add_GetRef(Particle).Seed = FMath::FRand();
}

void AFxManager::SpawnExplosion(const FVector& Location, const FVector& Velocity, float Scale)
{
	using namespace FxManagerPrivate;
	const float S = FMath::Clamp(Scale, 0.3f, 4.0f);
	for (int32 Index = 0; Index < FMath::RoundToInt32(24 * S); ++Index)
	{
		FFxParticle Fire;
		Fire.bAdditive = true;
		Fire.Position = Location + FMath::VRand() * Random(0.0f, 150.0f * S);
		Fire.Velocity = Velocity + FMath::VRand() * Random(300.0f, 1500.0f) * S;
		Fire.Life = Random(0.8f, 1.8f);
		Fire.Size0 = Random(300.0f, 700.0f) * S;
		Fire.Size1 = Fire.Size0 * 3.0f;
		Fire.Color0 = FLinearColor(1.0f, 0.6f, 0.2f, 18.0f);
		Fire.Color1 = FLinearColor(0.8f, 0.15f, 0.02f, 0.0f);
		Fire.Drag = 2.0f;
		Spawn(Fire);
	}
	for (int32 Index = 0; Index < FMath::RoundToInt32(18 * S); ++Index)
	{
		FFxParticle Smoke;
		Smoke.Position = Location + FMath::VRand() * Random(0.0f, 300.0f * S);
		Smoke.Velocity = Velocity + FMath::VRand() * Random(200.0f, 900.0f) * S;
		Smoke.Life = Random(4.0f, 8.0f);
		Smoke.Size0 = Random(400.0f, 800.0f) * S;
		Smoke.Size1 = Smoke.Size0 * 4.0f;
		Smoke.Color0 = FLinearColor(0.12f, 0.11f, 0.1f, 0.7f);
		Smoke.Color1 = FLinearColor(0.3f, 0.3f, 0.3f, 0.0f);
		Smoke.Drag = 1.0f;
		Smoke.Rise = 150.0f;
		Spawn(Smoke);
	}
	for (int32 Index = 0; Index < FMath::RoundToInt32(40 * S); ++Index)
	{
		FFxParticle Spark;
		Spark.bAdditive = true;
		Spark.Position = Location;
		Spark.Velocity = Velocity + FMath::VRand() * Random(1500.0f, 5000.0f) * S;
		Spark.Life = Random(0.5f, 1.5f);
		Spark.Size0 = Random(30.0f, 80.0f);
		Spark.Size1 = 10.0f;
		Spark.Color0 = FLinearColor(1.0f, 0.8f, 0.4f, 25.0f);
		Spark.Color1 = FLinearColor(1.0f, 0.3f, 0.05f, 0.0f);
		Spark.Drag = 0.5f;
		Spark.Streak = 0.02f;
		Spawn(Spark);
	}
}

void AFxManager::SpawnSeparationPuff(const FVector& Location, const FVector& Axis, const FVector& Velocity, float Radius)
{
	using namespace FxManagerPrivate;
	const FVector A = Axis.GetSafeNormal();
	const FVector B = FVector::CrossProduct(A, FMath::Abs(A.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector C = FVector::CrossProduct(A, B);
	for (int32 Index = 0; Index < 20; ++Index)
	{
		const float Angle = 2.0f * UE_PI * Index / 20.0f;
		const FVector Out = B * FMath::Cos(Angle) + C * FMath::Sin(Angle);
		FFxParticle Puff;
		Puff.Position = Location + Out * Radius;
		Puff.Velocity = Velocity + Out * Random(300.0f, 700.0f);
		Puff.Life = Random(1.5f, 2.5f);
		Puff.Size0 = 80.0f;
		Puff.Size1 = Random(300.0f, 500.0f);
		Puff.Color0 = FLinearColor(0.9f, 0.9f, 0.9f, 0.6f);
		Puff.Color1 = FLinearColor(0.9f, 0.9f, 0.9f, 0.0f);
		Puff.Drag = 1.5f;
		Spawn(Puff);
	}
}

void AFxManager::SpawnSplash(const FVector& Location, const FVector& Up, float Scale)
{
	using namespace FxManagerPrivate;
	for (int32 Index = 0; Index < 40; ++Index)
	{
		FFxParticle Spray;
		Spray.Position = Location + FMath::VRand() * 150.0f * Scale;
		Spray.Velocity = (Up * Random(300.0f, 900.0f) + FMath::VRand() * Random(100.0f, 500.0f)) * Scale;
		Spray.Life = Random(1.0f, 2.0f);
		Spray.Size0 = Random(100.0f, 200.0f) * Scale;
		Spray.Size1 = Spray.Size0 * 3.0f;
		Spray.Color0 = FLinearColor(0.95f, 0.97f, 1.0f, 0.8f);
		Spray.Color1 = FLinearColor(0.95f, 0.97f, 1.0f, 0.0f);
		Spray.Drag = 0.8f;
		Spray.Rise = -980.0f;  // falls back
		Spawn(Spray);
	}
}

void AFxManager::ApplyFrameChange(const astro::ReferenceFrame& From, const astro::ReferenceFrame& To, double Ut)
{
	for (FFxParticle& Particle : Particles)
	{
		const astro::FrameState State = astro::TransformState(From, To, {PlanetSim::ToAstro(Particle.Position), PlanetSim::ToAstroVelocity(Particle.Velocity)}, Ut);
		Particle.Position = PlanetSim::ToUnreal(State.position);
		Particle.Velocity = PlanetSim::ToUnrealVelocity(State.velocity);
	}
}

void AFxManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.1f);
	for (int32 Index = Particles.Num() - 1; Index >= 0; --Index)
	{
		FFxParticle& Particle = Particles[Index];
		Particle.Age += Dt;
		if (Particle.Age >= Particle.Life)
		{
			Particles.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		const float Blend = 1.0f - FMath::Exp(-Particle.Drag * Dt);
		Particle.Velocity += (AirVelocityWorld - Particle.Velocity) * Blend + UpWorld * (Particle.Rise * Dt);
		Particle.Position += Particle.Velocity * Dt;
	}

	FVector CameraLocation = GetActorLocation();
	if (const APlayerController* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
	{
		CameraLocation = Controller->PlayerCameraManager->GetCameraLocation();
	}
	const AVessel* Flown = Director.IsValid() ? Director->GetActiveVesselActor() : nullptr;
	const FVector CameraVelocity = Flown && Flown->GetHull() ? Flown->GetHull()->GetPhysicsLinearVelocity() : FVector::ZeroVector;
	UpdateInstances(Additive, true, CameraLocation, CameraVelocity);
	UpdateInstances(Translucent, false, CameraLocation, CameraVelocity);
}

void AFxManager::UpdateInstances(UInstancedStaticMeshComponent* Mesh, bool bAdditiveSet, const FVector& CameraLocation, const FVector& CameraVelocity)
{
	if (!Mesh)
	{
		return;
	}
	TransformScratch.Reset();
	CustomScratch.Reset();
	// The furthest first, so that nearer smoke covers it.
	OrderScratch.Reset();
	for (int32 Index = 0; Index < Particles.Num(); ++Index)
	{
		if (Particles[Index].bAdditive == bAdditiveSet)
		{
			OrderScratch.Emplace(static_cast<float>(FVector::DistSquared(Particles[Index].Position, CameraLocation)), Index);
		}
	}
	if (!bAdditiveSet)
	{
		OrderScratch.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key > B.Key; });
	}
	for (const TPair<float, int32>& Entry : OrderScratch)
	{
		const FFxParticle& Particle = Particles[Entry.Value];
		const float T = Particle.Age / Particle.Life;
		const float Size = FMath::Lerp(Particle.Size0, Particle.Size1, T) / 100.0f;  // the plane is 1 m across
		const FLinearColor Color = FMath::Lerp(Particle.Color0, Particle.Color1, T);
		const FVector ToCamera = (CameraLocation - Particle.Position).GetSafeNormal();
		const FVector Way = Particle.Streak > 0.0f ? FVector::VectorPlaneProject(Particle.Velocity - CameraVelocity, ToCamera) * Particle.Streak : FVector::ZeroVector;
		const double Drawn = FMath::Min(Way.Size() / 100.0, 60.0 * Size);  // m
		if (Drawn > 0.3 * Size)
		{
			TransformScratch.Add(FTransform(FRotationMatrix::MakeFromZX(ToCamera, Way).ToQuat(), Particle.Position, FVector(Size + Drawn, Size, Size)));
		}
		else
		{
			TransformScratch.Add(FTransform(FRotationMatrix::MakeFromZ(ToCamera).ToQuat(), Particle.Position, FVector(Size)));
		}
		CustomScratch.Append({Color.R, Color.G, Color.B, Color.A, Particle.Seed});
	}
	const int32 Slot = bAdditiveSet ? 0 : 1;
	// Adding and removing instances is slow: their number changes in steps, the spare ones being nothing to see.
	using namespace FxManagerPrivate;
	const int32 Wanted = FMath::DivideAndRoundUp(TransformScratch.Num(), InstanceStep) * InstanceStep;
	if (Wanted == 0 && InstanceCount[Slot] == 0)
	{
		return;
	}
	const bool bRemake = Wanted > InstanceCount[Slot] || Wanted + 2 * InstanceStep < InstanceCount[Slot] || Wanted == 0;
	const int32 Held = bRemake ? Wanted : InstanceCount[Slot];
	const FVector Spare = TransformScratch.IsEmpty() ? CameraLocation : TransformScratch.Last().GetLocation();
	while (TransformScratch.Num() < Held)
	{
		TransformScratch.Add(FTransform(FQuat::Identity, Spare, FVector::ZeroVector));
	}
	CustomScratch.SetNumZeroed(Held * CustomFloats);
	if (bRemake)
	{
		Mesh->ClearInstances();
		if (Held > 0)
		{
			Mesh->AddInstances(TransformScratch, /*bShouldReturnIndices=*/false, /*bWorldSpace=*/true);
		}
		InstanceCount[Slot] = Held;
	}
	else
	{
		Mesh->BatchUpdateInstancesTransforms(0, TransformScratch, /*bWorldSpace=*/true, /*bMarkRenderStateDirty=*/false, /*bTeleport=*/true);
	}
	if (Held > 0)
	{
		Mesh->SetCustomData(0, Held - 1, CustomScratch, false);
	}
	Mesh->UpdateBounds();
	Mesh->MarkRenderTransformDirty();
}
