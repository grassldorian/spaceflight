#include "Vessels/Vessel.h"


#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "PhysicsEngine/BodyInstance.h"
#include "ProceduralMeshComponent.h"

#include <cmath>
#include <limits>

#include "Astro/Constants.h"
#include "Astro/Eclipse.h"
#include "Astro/Planner.h"
#include "Astro/Time.h"
#include "Flight/AscentAutopilot.h"
#include "Flight/GameSettings.h"
#include "Flight/KeyBindings.h"
#include "Flight/ManeuverAutopilot.h"
#include "Flight/OrbitCameraComponent.h"
#include "Flight/PlanetSimGameMode.h"
#include "Flight/QualitySettings.h"
#include "Flight/SavedFlights.h"
#include "UI/GameUiSubsystem.h"
#include "Planets/AuroraActor.h"
#include "Planets/PlanetWeather.h"
#include "Planets/SiteActor.h"
#include "FX/FxMath.h"
#include "FX/VesselFxComponent.h"
#include "PlanetSim.h"
#include "TimerManager.h"
#include "Universe/AstroConversions.h"
#include "Terrain/Terrain.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Vessels/CanopyMesh.h"
#include "Vessels/PartMeshBuilder.h"
#include "Vessels/PartModels.h"
#include "Vessels/VesselAirplane.h"
#include "Weather/Aurora.h"

namespace VesselPrivate
{
	constexpr float ThrottleRate = 0.8f;          // per second
	constexpr double SasPointGain = 1.2;          // (rad/s) per rad of pointing error
	constexpr double SasMaxRate = 0.25;           // rad/s
	// The rate loop closes in this many physics steps (at least 0.1 s): stiff enough
	// to hold a capsule against aerodynamic torque, never overshooting in one step.
	constexpr double SasRateSteps = 2.5;
	constexpr double SasMinRateTime = 0.1;        // s
	constexpr double MaxPhysicsStep = 0.1;        // s, matches MaxPhysicsDeltaTime
	constexpr double KgM2ToUnreal = 1.0e4;        // kg m^2 -> kg cm^2 (and N m -> kg cm^2/s^2)
	constexpr double WaterDensity = 1025.0;       // kg/m^3, sea water
	constexpr double GroundFriction = 0.8;
	constexpr double StandardGravity = 9.80665;
	constexpr double LegsOutAltitude = 500.0;     // m above the ground

	// A parachute's coloured cloth, its white cloth and its lines.
	const FLinearColor CanopyColors[3] = {FLinearColor(0.82f, 0.2f, 0.03f), FLinearColor(0.82f, 0.8f, 0.75f), FLinearColor(0.6f, 0.58f, 0.52f)};
}

const TCHAR* SasModeName(ESasMode Mode)
{
	switch (Mode)
	{
	case ESasMode::Stability: return TEXT("Stability");
	case ESasMode::Prograde: return TEXT("Prograde");
	case ESasMode::Retrograde: return TEXT("Retrograde");
	case ESasMode::Normal: return TEXT("Normal");
	case ESasMode::AntiNormal: return TEXT("Anti-normal");
	case ESasMode::RadialOut: return TEXT("Radial out");
	case ESasMode::RadialIn: return TEXT("Radial in");
	case ESasMode::Maneuver: return TEXT("Maneuver");
	case ESasMode::Target: return TEXT("Target");
	case ESasMode::AntiTarget: return TEXT("Anti-target");
	default: return TEXT("?");
	}
}

AVessel::AVessel()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Hull = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Hull"));
	Hull->bUseAsyncCooking = false;  // collision must exist before the body simulates
	Hull->bUseComplexAsSimpleCollision = false;
	Hull->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Hull->BodyInstance.bEnableGravity = false;      // gravity comes from the universe director
	Hull->BodyInstance.bUseCCD = true;
	Hull->BodyInstance.LinearDamping = 0.0f;
	Hull->BodyInstance.AngularDamping = 0.0f;
	Hull->SetMobility(EComponentMobility::Movable);
	RootComponent = Hull;

	Camera = CreateDefaultSubobject<UOrbitCameraComponent>(TEXT("Camera"));
	Fx = CreateDefaultSubobject<UVesselFxComponent>(TEXT("Fx"));
	Camera->SetupAttachment(Hull);

	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

void AVessel::InitializeFromCraft(const vessel::PartCatalog& Catalog, vessel::Craft Craft)
{
	Model = MakeUnique<vessel::VesselModel>(Catalog, MoveTemp(Craft));
	RebuildHull();
	// Keep the real inertia of long, thin rockets (Chaos would inflate it for stability).
	Hull->BodyInstance.SetInertiaConditioningEnabled(false);
	Hull->SetSimulatePhysics(true);
	ApplyMassProperties();
	Camera->DistanceMeters = static_cast<float>(FMath::Max(25.0, 1.4 * (Model->MaxZ() - Model->MinZ())));
	if (Airplane)
	{
		Camera->SetView(EFlightView::Behind);
		Camera->ChaseDistance = static_cast<float>(FMath::Clamp(1.6 * (Model->MaxZ() - Model->MinZ()), 12.0, 80.0));
	}
	const std::vector<vessel::StageInfo> Stages = Model->AnalyzeStages(0.0);
	StageInfo = TArray<vessel::StageInfo>(Stages.data(), static_cast<int32>(Stages.size()));
}

void AVessel::SetDirector(AUniverseDirector* InDirector)
{
	Director = InDirector;
	Camera->SetDirector(InDirector);
}

FString AVessel::GetVesselName() const
{
	return Model ? FString(UTF8_TO_TCHAR(Model->GetCraft().name.c_str())) : FString();
}

bool AVessel::HasCommand() const
{
	return Model && Model->ReactionTorque() > 0.0;
}

FVector AVessel::GetCenterOfMassWorld() const
{
	return Hull->GetComponentTransform().TransformPosition(PlanetSim::ToUnreal(MassProps.centerOfMass));
}

FVector AVessel::GetNoseDirection() const
{
	return Hull->GetComponentQuat().GetUpVector();
}

void AVessel::SetPointingTarget(const FVector& WorldDirection)
{
	PointTarget = WorldDirection.GetSafeNormal();
	bHasPointTarget = !PointTarget.IsNearlyZero();
}

void AVessel::SetSasMode(ESasMode Mode)
{
	bSas = true;
	SasMode = Mode;
	if (Mode == ESasMode::Stability)
	{
		ClearPointingTarget();
	}
}

int32 AVessel::AddManeuverNode(const astro::ManeuverNode& Node)
{
	ManeuverNodes.Add(Node);
	return SetManeuverNode(ManeuverNodes.Num() - 1, Node);
}

int32 AVessel::SetManeuverNode(int32 Index, const astro::ManeuverNode& Node)
{
	if (!ManeuverNodes.IsValidIndex(Index))
	{
		return INDEX_NONE;
	}
	// Re-insert in time order and report where the node ended up.
	ManeuverNodes.RemoveAt(Index);
	int32 Insert = 0;
	while (Insert < ManeuverNodes.Num() && ManeuverNodes[Insert].ut <= Node.ut)
	{
		++Insert;
	}
	ManeuverNodes.Insert(Node, Insert);
	++NodeRevision;
	return Insert;
}

void AVessel::RemoveManeuverNode(int32 Index)
{
	if (ManeuverNodes.IsValidIndex(Index))
	{
		ManeuverNodes.RemoveAt(Index);
		++NodeRevision;
	}
}

void AVessel::ClearManeuverNodes()
{
	ManeuverNodes.Reset();
	++NodeRevision;
}

double AVessel::EstimateBurnTime(double DeltaV) const
{
	double Remaining = DeltaV;
	double Seconds = 0.0;
	for (const vessel::StageInfo& Stage : StageInfo)
	{
		if (Remaining <= 0.0)
		{
			break;
		}
		if (Stage.deltaV <= 0.0 || Stage.thrust <= 0.0 || Stage.endMass <= 0.0 || Stage.startMass <= Stage.endMass)
		{
			continue;
		}
		if (Remaining <= Stage.deltaV)
		{
			const double ExhaustVelocity = Stage.deltaV / std::log(Stage.startMass / Stage.endMass);
			return Seconds + astro::EstimateBurnTime(Remaining, Stage.thrust, ExhaustVelocity, Stage.startMass);
		}
		Seconds += Stage.burnTime;
		Remaining -= Stage.deltaV;
	}
	return Remaining <= 0.0 ? Seconds : std::numeric_limits<double>::infinity();
}

double AVessel::GetTotalDeltaV() const
{
	double Total = 0.0;
	for (const vessel::StageInfo& Stage : StageInfo)
	{
		Total += Stage.deltaV;
	}
	return Total;
}

bool AVessel::IsThrusting() const
{
	if (Airplane)
	{
		return Airplane->GetReadings().thrust > 1.0;
	}
	return Throttle > 0.0f && Model && !AreEnginesStarved();
}

int32 AVessel::FindPartIndex(int32 PartId) const
{
	const std::vector<vessel::CraftPart>& Parts = Model->GetCraft().parts;
	for (int32 Index = 0; Index < static_cast<int32>(Parts.size()); ++Index)
	{
		if (Parts[Index].id == PartId)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool AVessel::AreEnginesStarved() const
{
	if (!Model)
	{
		return true;
	}
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		if (Model->Definition(Index).engine && Part.activated && !Part.flamedOut)
		{
			return false;
		}
	}
	return true;
}

// --- Hull and mass ---------------------------------------------------------------

void AVessel::RebuildHull()
{
	Hull->ClearAllMeshSections();
	TArray<TArray<FVector>> ConvexHulls;
	PartContactPoints.Reset();
	bDragDirty = true;
	Materials.Reset();
	MaterialParts.Reset();
	for (UStaticMeshComponent* PartModel : PartModels)
	{
		if (PartModel)
		{
			PartModel->DestroyComponent();
		}
	}
	PartModels.Reset();
	Moving.Reset();
	if (vessel::Airplane::Is(*Model))
	{
		if (!Airplane)
		{
			Airplane = MakeUnique<FVesselAirplane>();
		}
		Airplane->ClearPieces();
		Airplane->Build(*Model);
	}
	else
	{
		Airplane.Reset();
	}
	// One section per part (its surface, or hidden under its model), then the interstages.
	int32 NextSection = Model->PartCount();
	auto Paint = [this](int32 Section, int32 Index, const vessel::PartDefinition& Definition, UMaterialInterface* BaseMaterial) -> UMaterialInterface* {
		if (!BaseMaterial)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(Definition.color[0], Definition.color[1], Definition.color[2]));
		Hull->SetMaterial(Section, Material);
		Materials.Add(Material);
		MaterialParts.Add(Index);
		return Material;
	};
	// Where a surface is on its part, for the heat and the soot that spread along it (M_Part): the part's middle and
	// axis in the surface's own space, and where its ends are (m along the axis).
	auto Place = [](UMaterialInterface* Surface, const FVector& Middle, const FVector& Axis, double Low, double High) {
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Surface))
		{
			Material->SetVectorParameterValue(TEXT("PartOrigin"), FLinearColor(Middle));
			Material->SetVectorParameterValue(TEXT("PartAxis"), FLinearColor(Axis));
			Material->SetVectorParameterValue(TEXT("PartEnds"), FLinearColor(static_cast<float>(Low), static_cast<float>(High), 0.0f, 0.0f));
		}
	};
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		TArray<UMaterialInstanceDynamic*> ModelMaterials;
		UStaticMeshComponent* PartModel = PlanetSim::AddPartModel(*this, *Hull, Definition, PlanetSim::ToUnreal(Part.position),
			PlanetSim::RotationToUnreal(Part.rotation.ToMatrix()), ModelMaterials);
		const FVector Middle = PlanetSim::ToUnreal(Part.position);
		const FVector Axis = PlanetSim::DirectionToUnreal(Part.rotation.Rotate({0.0, 0.0, 1.0}));
		const double Low = Definition.profile.empty() ? -1.0 : Definition.profile.front().z;
		const double High = Definition.profile.empty() ? 1.0 : Definition.profile.back().z;
		const PlanetSim::FPartMesh Mesh = PlanetSim::BuildPartMesh(Definition, Part.position, Part.rotation, PartModel ? 12 : 0);
		Hull->CreateMeshSection(Index, Mesh.Vertices, Mesh.Triangles, Mesh.Normals, Mesh.UVs, Mesh.Colors, Mesh.Tangents, false);
		if (PartModel)
		{
			Hull->SetMeshSectionVisible(Index, false);
			PartModels.Add(PartModel);
			const PlanetSim::FPartPieces Pieces = PlanetSim::AddPartPieces(*this, *PartModel, Definition, ModelMaterials);
			TArray<UStaticMeshComponent*> Models = Pieces.All();
			Models.Add(PartModel);
			for (const UStaticMeshComponent* Model3D : Models)
			{
				for (UMaterialInterface* Surface : Model3D->GetMaterials())
				{
					Place(Surface, Model3D == PartModel ? FVector::ZeroVector : -Model3D->GetRelativeLocation(), FVector::UpVector, Low, High);
				}
			}
			if (Definition.leg || !Pieces.Nozzles.IsEmpty())
			{
				Moving.Add(Index).Pieces = Pieces;
				PartModels.Append(Pieces.All());
			}
			if (Airplane)
			{
				TArray<UStaticMeshComponent*> PlanePieces;
				Airplane->AddPieces(*this, *PartModel, Index, PlanePieces, ModelMaterials);
				PartModels.Append(PlanePieces);
			}
			for (UMaterialInstanceDynamic* Material : ModelMaterials)
			{
				Materials.Add(Material);
				MaterialParts.Add(Index);
			}
		}
		else
		{
			Place(Paint(Index, Index, Definition, PlanetSim::PartMaterial(Definition)), Middle, Axis, Low, High);
		}
		if (Part.shroudLength > 0.0)
		{
			const PlanetSim::FPartMesh Shroud = PlanetSim::BuildShroudMesh(Definition, Part, Part.position, Part.rotation);
			Hull->CreateMeshSection(NextSection, Shroud.Vertices, Shroud.Triangles, Shroud.Normals, Shroud.UVs, Shroud.Colors, Shroud.Tangents, false);
			const vessel::AttachNode* Node = Definition.FindNode(Part.shroudNode);
			const double Near = Node ? Node->position.z : High;
			const double Far = Near + (Node && Node->direction.z < 0.0 ? -1.0 : 1.0) * Part.shroudLength;
			Place(Paint(NextSection, Index, PlanetSim::ShroudLook(), PlanetSim::PartMaterial(PlanetSim::ShroudLook())), Middle, Axis,
				FMath::Min(Near, Far), FMath::Max(Near, Far));
			++NextSection;
		}
		ConvexHulls.Add(Mesh.HullPoints);
		if (Definition.airframe && !Definition.airframe->contacts.empty())
		{
			// A plane's body, wing tips and fins; its wheels are Airplane's.
			TArray<FVector>& Points = PartContactPoints.AddDefaulted_GetRef();
			for (const astro::Vec3d& Point : Definition.airframe->contacts)
			{
				Points.Add(PlanetSim::ToUnreal(Part.position + Part.rotation.Rotate(Point)));
			}
		}
		else
		{
			PartContactPoints.Add(Mesh.HullPoints);
		}
	}
	Hull->SetCollisionConvexMeshes(ConvexHulls);
	if (Airplane)
	{
		Airplane->Show(*Model);
	}
}

void AVessel::ApplyMassProperties()
{
	if (!Model)
	{
		return;
	}
	MassProps = Model->ComputeMassProperties();
	FBodyInstance* Body = Hull->GetBodyInstance();
	if (!Body || !Body->IsValidBodyInstance() || MassProps.mass <= 0.0)
	{
		return;
	}
	const FVector CentreOfMass = PlanetSim::ToUnreal(MassProps.centerOfMass);
	const FQuat RotationOfMass = PlanetSim::RotationToUnreal(MassProps.principalAxes);
	const FVector Inertia = FVector(MassProps.principalMoments.x, MassProps.principalMoments.y, MassProps.principalMoments.z) *
							VesselPrivate::KgM2ToUnreal;
	const float Mass = static_cast<float>(MassProps.mass);
	FPhysicsCommand::ExecuteWrite(Body->GetPhysicsActor(), [&](const FPhysicsActorHandle& Actor) {
		FPhysicsInterface::SetMass_AssumesLocked(Actor, Mass);
		FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Actor, Inertia);
		FPhysicsInterface::SetComLocalPose_AssumesLocked(Actor, FTransform(RotationOfMass, CentreOfMass));
		// Vessels never sleep. A body with no velocity (back from rails, coasting at
		// the frame origin) falls asleep, and a sleeping Chaos body ignores torque
		// (forces wake it, torques don't), so SAS and reaction wheels stop working.
		Chaos::FRigidBodyHandle_External& Handle = Actor->GetGameThreadAPI();
		if (Handle.SleepType() != Chaos::ESleepType::NeverSleep)
		{
			Handle.SetSleepType(Chaos::ESleepType::NeverSleep);
		}
		if (Handle.ObjectState() == Chaos::EObjectStateType::Sleeping)
		{
			Handle.SetObjectState(Chaos::EObjectStateType::Dynamic);
		}
	});
}

void AVessel::ResumePhysics()
{
	Hull->SetSimulatePhysics(true);
	ApplyMassProperties();
}

FString AVessel::DescribePhysicsBody() const
{
	FString Text;
	const FBodyInstance* Body = Hull->GetBodyInstance();
	if (!Body || !Body->IsValidBodyInstance())
	{
		return TEXT("no body");
	}
	FPhysicsCommand::ExecuteRead(Body->GetPhysicsActor(), [&](const FPhysicsActorHandle& Actor) {
		const Chaos::FRigidBodyHandle_External& Handle = Actor->GetGameThreadAPI();
		const Chaos::FVec3f InvI = Handle.InvI();
		const Chaos::FVec3f I = Handle.I();
		Text = FString::Printf(TEXT("state %d, M %.0f, InvM %.3g, I (%.3g %.3g %.3g), InvI (%.3g %.3g %.3g), conditioning %d, CoM %s, RoM %s, gravity %d"),
			static_cast<int32>(Handle.ObjectState()), Handle.M(), Handle.InvM(), I.X, I.Y, I.Z, InvI.X, InvI.Y, InvI.Z,
			Handle.InertiaConditioningEnabled() ? 1 : 0, *FVector(Handle.CenterOfMass()).ToString(), *FQuat(Handle.RotationOfMass()).ToString(),
			Handle.GravityEnabled() ? 1 : 0);
	});
	return Text;
}

// --- Staging ---------------------------------------------------------------------

void AVessel::ActivateNextStage()
{
	if (!Model || !Director)
	{
		return;
	}
	const vessel::StageEvents Events = Model->ActivateNextStage();
	if (Events.decoupled.empty())
	{
		return;
	}

	// Remember the motion of the whole vessel before it splits.
	const bool bSimulating = Hull->IsSimulatingPhysics();
	const FVector Velocity = bSimulating ? Hull->GetPhysicsLinearVelocity() : FVector::ZeroVector;
	const FVector AngularVelocity = bSimulating ? Hull->GetPhysicsAngularVelocityInRadians() : FVector::ZeroVector;
	const FVector CentreBefore = GetCenterOfMassWorld();
	const FTransform Transform = Hull->GetComponentTransform();

	TArray<int32> DecouplerIds;
	for (const int Index : Events.decoupled)
	{
		DecouplerIds.Add(Model->GetCraft().parts[Index].id);
	}
	TArray<vessel::Craft> Pieces;
	double Impulse = 0.0;
	for (const int32 Id : DecouplerIds)
	{
		const int32 Index = FindPartIndex(Id);
		if (Index == INDEX_NONE)
		{
			continue;  // already went away with an earlier piece
		}
		Impulse = FMath::Max(Impulse, Model->Definition(Index).decoupler->ejectionImpulse);
		for (vessel::Craft& Craft : Model->Decouple(Index))
		{
			Pieces.Add(MoveTemp(Craft));
		}
	}
	SpawnPieces(MoveTemp(Pieces), Velocity, AngularVelocity, CentreBefore, Transform, Impulse);
	Camera->DistanceMeters = static_cast<float>(FMath::Max(25.0, 1.4 * (Model->MaxZ() - Model->MinZ())));
	StageInfoTimer = 0.0f;
}

void AVessel::SpawnPieces(TArray<vessel::Craft> Pieces, const FVector& Velocity, const FVector& AngularVelocity, const FVector& CentreBefore,
	const FTransform& Transform, double Impulse)
{
	RebuildHull();
	ApplyMassProperties();
	const FVector CentreAfter = GetCenterOfMassWorld();
	FVector SelfVelocity = Velocity + FVector::CrossProduct(AngularVelocity, CentreAfter - CentreBefore);
	for (vessel::Craft& Piece : Pieces)
	{
		AVessel* Spawned = Director->SpawnVesselFromCraft(Model->Catalog(), MoveTemp(Piece), Transform);
		if (!Spawned)
		{
			continue;
		}
		const FVector PieceCentre = Spawned->GetCenterOfMassWorld();
		FVector PieceVelocity = Velocity + FVector::CrossProduct(AngularVelocity, PieceCentre - CentreBefore);
		if (Impulse > 0.0 && MassProps.mass > 0.0)
		{
			// Push the halves apart along the line between their centres of mass.
			const FVector Direction = (CentreAfter - PieceCentre).GetSafeNormal();
			const double ImpulseUnreal = Impulse * PlanetSim::UnrealUnitsPerMeter;  // N s -> kg cm/s
			if (Fx)
			{
				// Puff at the joint: between the two pieces' nearest ends, roughly the
				// point on the line between their centres weighted by their sizes.
				const double OwnLength = Model->MaxZ() - Model->MinZ();
				const double PieceLength = Spawned->GetModel().MaxZ() - Spawned->GetModel().MinZ();
				const FVector Joint = FMath::Lerp(CentreAfter, PieceCentre, static_cast<float>(OwnLength / FMath::Max(OwnLength + PieceLength, 0.1)));
				double Radius = 1.0;
				for (int32 Index = 0; Index < Model->PartCount(); ++Index)
				{
					Radius = FMath::Max(Radius, Model->Definition(Index).MaxRadius());
				}
				Fx->OnSeparation(Joint, Direction, Velocity, Radius);
			}
			SelfVelocity += Direction * (ImpulseUnreal / MassProps.mass);
			PieceVelocity -= Direction * (ImpulseUnreal / Spawned->GetMassProperties().mass);
		}
		Spawned->GetHull()->SetPhysicsLinearVelocity(PieceVelocity);
		Spawned->GetHull()->SetPhysicsAngularVelocityInRadians(AngularVelocity);
	}
	if (Hull->IsSimulatingPhysics() && Model->PartCount() > 0)
	{
		Hull->SetPhysicsLinearVelocity(SelfVelocity);
		Hull->SetPhysicsAngularVelocityInRadians(AngularVelocity);
	}
}

void AVessel::DestroyParts(const TArray<int32>& PartIds, const FString& Cause)
{
	if (!Model || !Director || PartIds.Num() == 0)
	{
		return;
	}
	const bool bSimulating = Hull->IsSimulatingPhysics();
	const FVector Velocity = bSimulating ? Hull->GetPhysicsLinearVelocity() : FVector::ZeroVector;
	const FVector AngularVelocity = bSimulating ? Hull->GetPhysicsAngularVelocityInRadians() : FVector::ZeroVector;
	const FVector CentreBefore = GetCenterOfMassWorld();
	const FTransform Transform = Hull->GetComponentTransform();
	TArray<FString> Names;
	TArray<vessel::Craft> Pieces;
	for (const int32 Id : PartIds)
	{
		const int32 Index = FindPartIndex(Id);
		if (Index == INDEX_NONE)
		{
			continue;
		}
		Names.AddUnique(UTF8_TO_TCHAR(Model->Definition(Index).name.c_str()));
		TouchingParts.Remove(Id);
		if (Fx)
		{
			const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
			const FVector Where = Transform.TransformPosition(PlanetSim::ToUnreal(Part.position + Part.rotation.Rotate(vessel::ProfileCentroid(Model->Definition(Index).profile))));
			Fx->OnPartDestroyed(Where, Velocity, vessel::TotalMass(Part.resources), Cause.Contains(TEXT("burned")));
		}
		if (TObjectPtr<UProceduralMeshComponent>* Canopy = Canopies.Find(Id))
		{
			if (*Canopy)
			{
				(*Canopy)->DestroyComponent();
			}
			Canopies.Remove(Id);
		}
		for (vessel::Craft& Piece : Model->RemovePart(Index))
		{
			Pieces.Add(MoveTemp(Piece));
		}
	}
	if (Names.Num() == 0)
	{
		return;
	}
	const FString Message = FString::Printf(TEXT("%s: %s %s."), *GetVesselName(), *FString::Join(Names, TEXT(", ")), *Cause);
	UE_LOG(LogTemp, Log, TEXT("%s"), *Message);
	if (Director->GetActiveVesselActor() == this)
	{
		Director->SetStatusMessage(Message);
	}
	if (Model->PartCount() == 0)
	{
		// Nothing left of this vessel; the pieces fly on (they keep this motion).
		for (vessel::Craft& Piece : Pieces)
		{
			if (AVessel* Spawned = Director->SpawnVesselFromCraft(Model->Catalog(), MoveTemp(Piece), Transform))
			{
				Spawned->GetHull()->SetPhysicsLinearVelocity(Velocity + FVector::CrossProduct(AngularVelocity, Spawned->GetCenterOfMassWorld() - CentreBefore));
				Spawned->GetHull()->SetPhysicsAngularVelocityInRadians(AngularVelocity);
			}
		}
		Director->OnVesselDestroyed(this, Message);
		return;
	}
	SpawnPieces(MoveTemp(Pieces), Velocity, AngularVelocity, CentreBefore, Transform, 0.0);
	StageInfoTimer = 0.0f;
}

// --- Per frame -------------------------------------------------------------------

void AVessel::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Model || !Director || Model->PartCount() == 0)
	{
		return;
	}
	const float RealDelta = GetWorld()->DeltaRealTimeSeconds;
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		HandleInput(PlayerController, RealDelta);
	}
	if (Autopilot && !Autopilot->IsComplete() && !Autopilot->Tick(*this, *Director, DeltaSeconds))
	{
		// Finished: keep the final status for the HUD but stop steering.
		bHasPointTarget = false;
		bHoldValid = false;
	}
	if ((!Autopilot || Autopilot->IsComplete()) && bSas && SasMode != ESasMode::Stability)
	{
		FVector Direction;
		if (Director->GetSasDirection(this, SasMode, Direction))
		{
			PointTarget = Direction;
			bHasPointTarget = true;
		}
		else
		{
			SetSasMode(ESasMode::Stability);
		}
	}

	StageInfoTimer -= RealDelta;
	if (StageInfoTimer <= 0.0f)
	{
		StageInfoTimer = 0.5f;
		const std::vector<vessel::StageInfo> Stages = Model->AnalyzeStages(0.0);
		StageInfo = TArray<vessel::StageInfo>(Stages.data(), static_cast<int32>(Stages.size()));
	}

	if (EngineTest)
	{
		// Held still by the director; only what is seen and heard goes on.
		const float Step = static_cast<float>(FMath::Min<double>(DeltaSeconds, VesselPrivate::MaxPhysicsStep));
		Throttle = static_cast<float>(FMath::Clamp(EngineTest->Fraction, 0.0, 1.0));
		LastThrust = 0.0;
		LastBurnDeltaV = FVector::ZeroVector;
		UpdateNozzles(Step);
		if (Fx)
		{
			Fx->UpdateFx(*this, Director->GetAtmosphereState(this), Step);
		}
		GlowTimer -= RealDelta;
		GlowGameSeconds += Step;
		if (GlowTimer <= 0.0f)
		{
			GlowTimer = 0.1f;
			UpdateHeatGlow(GlowGameSeconds);
			GlowGameSeconds = 0.0f;
		}
		return;
	}

	if (Director->IsOnRails() || Rails.bPacked || !Hull->IsSimulatingPhysics())
	{
		LastThrust = 0.0;
		LastBurnDeltaV = FVector::ZeroVector;
		if (Fx)
		{
			Fx->HideAll();
		}
		return;
	}

	const double Dt = FMath::Min<double>(DeltaSeconds, VesselPrivate::MaxPhysicsStep);
	astro::Vec3d GimbalCommand;
	FVector WheelTorqueWorld;
	UpdateControl(Dt, GimbalCommand, WheelTorqueWorld);

	const double Pressure = Director->GetAmbientPressure(this);
	const double StepDeltaV = Model->AvailableThrust(Pressure, Throttle) * Dt / FMath::Max(MassProps.mass, 1.0);
	const double BurnFraction = StepDeltaV > BurnLimit ? FMath::Max(BurnLimit, 0.0) / StepDeltaV : 1.0;
	BurnLimit = UE_DOUBLE_BIG_NUMBER;
	UpdateHoldDown(Dt, Pressure);
	vessel::EngineOutput Output = Model->UpdateEngines(Dt * BurnFraction, Throttle, Pressure, GimbalCommand, EngineStart);
	Output.force = Output.force * BurnFraction;  // the same impulse, spread over the step
	Output.torque = Output.torque * BurnFraction;
	const FQuat Rotation = Hull->GetComponentQuat();
	LastThrust = Output.force.Length();
	if (bHeldDown)
	{
		// The arms take it all, and stop what sets the vessel rocking: standing free it can roll round its rim for minutes.
		Output.force = Output.torque = astro::Vec3d();
		WheelTorqueWorld = FVector::ZeroVector;
		const double Grip = FMath::Max(VesselPrivate::SasRateSteps * Dt, VesselPrivate::SasMinRateTime);
		Hull->AddForce(Director->GetAtmosphereState(this).AirVelocityWorld * (-PlanetSim::UnrealUnitsPerMeter / Grip), NAME_None, /*bAccelChange=*/true);
		Hull->AddTorqueInRadians(Hull->GetPhysicsAngularVelocityInRadians() / -Grip, NAME_None, /*bAccelChange=*/true);
	}
	if (Output.force.LengthSquared() > 0.0)
	{
		Hull->AddForce(Rotation.RotateVector(PlanetSim::ToUnreal(Output.force)));
	}
	const FVector EngineTorque = Rotation.RotateVector(PlanetSim::AngularVelocityToUnreal(Output.torque) * VesselPrivate::KgM2ToUnreal);
	Hull->AddTorqueInRadians(EngineTorque + WheelTorqueWorld);
	const FVector ThrustWorld = Rotation.RotateVector(PlanetSim::DirectionToUnreal(Output.force));  // N
	LastBurnDeltaV = MassProps.mass > 0.0 ? ThrustWorld * (Dt / MassProps.mass) : FVector::ZeroVector;

	TArray<int32> Destroyed;
	TArray<FString> Causes;
	const FVector AeroForce = UpdateAerodynamics(Dt, Destroyed, Causes) + (Airplane ? UpdateAirplane(Dt) : FVector::ZeroVector);
	const FVector ContactForce = UpdateSurfaceContact(Dt, Destroyed, Causes);
	Conditions.bLanded |= Airplane && Airplane->IsOnWheels();
	if (MassProps.mass > 0.0)
	{
		Conditions.GForce = (ThrustWorld + AeroForce + ContactForce).Size() / (MassProps.mass * VesselPrivate::StandardGravity);
		Conditions.PeakGForce = FMath::Max(Conditions.PeakGForce, Conditions.GForce);
	}
	ApplyMassProperties();
	if (Fx)
	{
		Fx->UpdateFx(*this, Director->GetAtmosphereState(this), static_cast<float>(Dt));
	}
	UpdateLegs(Dt);
	UpdateNozzles(Dt);
	GlowTimer -= RealDelta;
	GlowGameSeconds += static_cast<float>(Dt);
	if (GlowTimer <= 0.0f)
	{
		GlowTimer = 0.1f;
		UpdateHeatGlow(GlowGameSeconds);
		GlowGameSeconds = 0.0f;
	}
	if (Destroyed.Num() > 0)
	{
		DestroyParts(Destroyed, Causes.Num() > 0 ? Causes[0] : FString(TEXT("destroyed")));
	}
}

void AVessel::UpdateHoldDown(double Dt, double Pressure)
{
	EngineStart = vessel::EngineStart();
	bHeldDown = Director->IsHeldByPad(*this);
	const double Thrust = bHeldDown ? Model->AvailableThrust(Pressure, Throttle) : 0.0;
	if (Thrust <= 0.0)
	{
		StartTime = 0.0;
		return;
	}
	if (StartTime <= 0.0)
	{
		Director->SetStatusMessage(TEXT("Engines starting: the arms let go at full thrust."));
	}
	bool bLiquid = false;
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		bLiquid |= Definition.engine && Definition.engine->throttleable && Part.activated && !Part.flamedOut && Throttle > 0.0f;
	}
	const double Before = StartTime;
	StartTime += Dt;
	if (StartTime >= (bLiquid ? EngineStartSeconds : 0.2))
	{
		if (Thrust > 1.01 * MassProps.mass * VesselPrivate::StandardGravity)
		{
			bHeldDown = false;
			Director->ReleaseFromPad();
			Director->SetStatusMessage(TEXT("Liftoff."));
			return;
		}
		if (Before < EngineStartSeconds)
		{
			Director->SetStatusMessage(TEXT("Held down: the thrust is less than the weight. Throttle up, or use bigger engines."));
		}
	}
	// Slow at first, while the turbopumps spin up.
	EngineStart.liquid = FMath::SmoothStep(0.15, 0.95, StartTime / EngineStartSeconds);
	EngineStart.solid = 0.0;
}

FVector AVessel::UpdateAerodynamics(double Dt, TArray<int32>& OutDestroyed, TArray<FString>& OutCauses)
{
	const FAtmosphereState Air = Director->GetAtmosphereState(this);
	if (bDragDirty || static_cast<int32>(DragCubes.size()) != Model->PartCount())
	{
		DragCubes = vessel::ComputeVesselDragCubes(*Model);
		bDragDirty = false;
	}
	const FQuat Rotation = Hull->GetComponentQuat();
	vessel::AeroEnvironment Environment;
	Environment.airVelocity = PlanetSim::DirectionToAstro(Rotation.UnrotateVector(Air.AirVelocityWorld));
	Environment.density = Air.Density;
	Environment.speedOfSound = Air.SpeedOfSound;
	Environment.ambientTemperature = Air.Temperature;
	Environment.altitude = Air.SurfaceAltitude;  // parachutes open by height above the ground
	Environment.suttonGraves = Air.SuttonGraves;
	const vessel::AeroResult Aero = vessel::UpdateAerothermal(*Model, DragCubes, Environment, Dt);

	Conditions.DynamicPressure = Aero.dynamicPressure;
	Conditions.MaxDynamicPressure = FMath::Max(Conditions.MaxDynamicPressure, Aero.dynamicPressure);
	Conditions.Mach = Aero.mach;
	Conditions.PeakHeatFlux = Aero.peakHeatFlux;
	if (Aero.peakHeatFlux > 2.0e4 && Air.AirVelocityWorld.SizeSquared() > 1.0)
	{
		// The side that meets the air gets hot; one that keeps turning heats all round.
		const FVector Ahead = Rotation.UnrotateVector(Air.AirVelocityWorld.GetUnsafeNormal());
		HeatFrom += (Ahead - HeatFrom) * (1.0 - FMath::Exp(-Dt / 5.0));
	}
	Conditions.HottestFraction = Aero.hottestFraction;
	Conditions.HottestPart = Aero.hottestPart;
	Conditions.AblatorUsed += Aero.ablatorUsed;

	// Drag can't take away more than half the air speed in one step (parachutes
	// opening, coarse steps at physics warp).
	astro::Vec3d Total;
	for (const vessel::AppliedForce& Force : Aero.forces)
	{
		Total += Force.force;
	}
	const double Limit = MassProps.mass * 0.5 * Air.AirVelocityWorld.Size() / FMath::Max(Dt, 1e-3);
	const double Scale = Total.Length() > Limit && Total.Length() > 0.0 ? Limit / Total.Length() : 1.0;
	const FTransform& Transform = Hull->GetComponentTransform();
	for (const vessel::AppliedForce& Force : Aero.forces)
	{
		const FVector World = Rotation.RotateVector(PlanetSim::ToUnreal(Force.force * Scale));
		Hull->AddForceAtLocation(World, Transform.TransformPosition(PlanetSim::ToUnreal(Force.point)));
	}
	for (const int Index : Aero.destroyed)
	{
		OutDestroyed.AddUnique(Model->GetCraft().parts[Index].id);
		OutCauses.Add(TEXT("burned up"));
	}
	if (!Aero.chutesTorn.empty() && Director->GetActiveVesselActor() == this)
	{
		Director->SetStatusMessage(TEXT("The parachute tore off: open it slower or lower."));
	}
	UpdateCanopies(Air);
	return Rotation.RotateVector(PlanetSim::DirectionToUnreal(Total * Scale));
}

FVector AVessel::UpdateSurfaceContact(double Dt, TArray<int32>& OutDestroyed, TArray<FString>& OutCauses)
{
	using namespace VesselPrivate;
	const FAtmosphereState Air = Director->GetAtmosphereState(this);
	const FTransform& Transform = Hull->GetComponentTransform();
	const FVector Centre = Air.BodyCentreWorld;
	const double Radius = Air.BodyRadius;
	const FVector Omega = Hull->GetPhysicsAngularVelocityInRadians();
	const FVector ComWorld = Hull->GetCenterOfMass();
	// Ground-relative velocity of a point of the hull, m/s.
	auto PointVelocity = [&](const FVector& Point) {
		return Air.AirVelocityWorld + FVector::CrossProduct(Omega, Point - ComWorld) / PlanetSim::UnrealUnitsPerMeter;
	};

	// Quick reject: nothing within 100 m of the surface.
	const double ComAltitude = Air.Terrain ? Air.SurfaceAltitude : (ComWorld - Centre).Size() / PlanetSim::UnrealUnitsPerMeter - Radius;
	const double Reach = (Model->MaxZ() - Model->MinZ()) + 100.0;
	if (ComAltitude > Reach)
	{
		TouchingParts.Reset();
		Conditions.bSplashed = Conditions.bLanded = false;
		return FVector::ZeroVector;
	}

	// Ground contact stiffness for the whole vessel, kept stable for this step.
	const double Mass = FMath::Max(MassProps.mass, 1.0);
	const double Omega0 = FMath::Min(2.0 * UE_DOUBLE_PI * 4.0, 0.5 / FMath::Max(Dt, 1e-3));
	const double TotalStiffness = Mass * Omega0 * Omega0;
	const double TotalDamping = 2.0 * 0.8 * FMath::Sqrt(TotalStiffness * Mass);

	// Each hull point against the terrain (or the water's level over water) below it.
	struct FContact
	{
		int32 Part;
		FVector Point;
		double Depth;
		bool bWater;
		FVector Up;  // surface normal, world
	};
	TArray<FContact> Contacts;
	TArray<int32> PointsBelow;
	TArray<int32> WetPoints;
	PointsBelow.SetNumZeroed(Model->PartCount());
	WetPoints.SetNumZeroed(Model->PartCount());
	const astro::Mat3d BodyFixedToLocal = Air.LocalToBodyFixed.Transposed();
	const double Feature = Air.Terrain ? Air.Terrain->Settings().finestFeature : 1.0;
	bool bAnyWater = false;
	bool bAnyGround = false;
	for (int32 Part = 0; Part < Model->PartCount() && Part < PartContactPoints.Num(); ++Part)
	{
		// A leg that is drawn in has its foot higher up.
		const vessel::CraftPart& LegPart = Model->GetCraft().parts[Part];
		const std::optional<vessel::LegModule>& Leg = Model->Definition(Part).leg;
		const FVector DrawnIn = Leg ? PlanetSim::ToUnreal(LegPart.rotation.Rotate({0.0, 0.0, Leg->travel * (1.0 - LegPart.legDeploy)})) : FVector::ZeroVector;
		FMovingPart* Foot = Moving.Find(Part);
		if (Foot)
		{
			Foot->Wanted = 0.0;
		}
		for (const FVector& Local : PartContactPoints[Part])
		{
			const FVector Point = Transform.TransformPosition(Local + DrawnIn);
			const FVector Outward = Point - Centre;
			bool bWater = Air.bOcean;
			double Surface = Radius;
			astro::Vec3d Direction;
			if (Air.Terrain)
			{
				Direction = (Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Outward)).Normalized();
				bWater = Air.Terrain->IsWater(Direction);
				// Over water: its level (the sea's, or a lake's).
				Surface = Radius + Air.Terrain->SurfaceHeight(Direction, Feature);
			}
			const double Depth = Surface - Outward.Size() / PlanetSim::UnrealUnitsPerMeter;
			if (Depth > 0.0)
			{
				FVector Up = Outward.GetSafeNormal();
				if (Air.Terrain && !bWater)
				{
					Up = PlanetSim::DirectionToUnreal(BodyFixedToLocal * Air.Terrain->Normal(Direction, 1.0, Feature)).GetSafeNormal();
				}
				Contacts.Add({Part, Point, Depth, bWater, Up});
				if (Foot && !bWater)
				{
					Foot->Wanted = FMath::Max(Foot->Wanted, Depth);
				}
				++PointsBelow[Part];
				WetPoints[Part] += bWater ? 1 : 0;
				bAnyWater |= bWater;
				bAnyGround |= !bWater;
			}
		}
	}

	FVector TotalForce = FVector::ZeroVector;  // N
	TSet<int32> TouchingNow;
	TMap<int32, double> ImpactSpeed;  // part id -> fastest point speed into the surface
	for (const FContact& Contact : Contacts)
	{
		const int32 Id = Model->GetCraft().parts[Contact.Part].id;
		TouchingNow.Add(Id);
		const FVector Up = Contact.Up;
		const FVector Velocity = PointVelocity(Contact.Point);
		const double Into = -FVector::DotProduct(Velocity, Up);
		double& Fastest = ImpactSpeed.FindOrAdd(Id);
		Fastest = FMath::Max(Fastest, Into);
		if (Contact.bWater)
		{
			continue;  // water forces are per part, below
		}
		const vessel::PartDefinition& Definition = Model->Definition(Contact.Part);
		const int32 Below = FMath::Max(PointsBelow[Contact.Part], 1);
		double Stiffness = TotalStiffness / FMath::Max(Contacts.Num(), 3);
		double Damping = TotalDamping / FMath::Max(Contacts.Num(), 3);
		if (Definition.leg)
		{
			Stiffness = FMath::Min(Stiffness, Definition.leg->stiffness / Below);
			Damping = FMath::Min(Damping, Definition.leg->damping / Below);
		}
		const double Normal = FMath::Max(0.0, Stiffness * Contact.Depth + Damping * Into);
		const FVector Tangential = Velocity + Up * Into;
		FVector Friction = FVector::ZeroVector;
		if (Tangential.SizeSquared() > 1e-8)
		{
			const double MaxFriction = Mass / FMath::Max(Contacts.Num(), 1) * Tangential.Size() / FMath::Max(Dt, 1e-3);
			Friction = -Tangential.GetSafeNormal() * FMath::Min(GroundFriction * Normal, MaxFriction);
		}
		const FVector Force = Up * Normal + Friction;
		Hull->AddForceAtLocation(Force * PlanetSim::UnrealUnitsPerMeter, Contact.Point);
		TotalForce += Force;
	}

	if (bAnyWater)
	{
		// Buoyancy and water drag on each wet part, by the share of its hull under water.
		const double Gravity = Air.SurfaceGravity;
		for (int32 Part = 0; Part < Model->PartCount() && Part < PartContactPoints.Num(); ++Part)
		{
			if (WetPoints[Part] == 0)
			{
				continue;
			}
			const double Submerged = static_cast<double>(WetPoints[Part]) / PartContactPoints[Part].Num();
			const vessel::CraftPart& CraftPart = Model->GetCraft().parts[Part];
			const vessel::PartDefinition& Definition = Model->Definition(Part);
			const FVector PartCentre = Transform.TransformPosition(PlanetSim::ToUnreal(CraftPart.position + CraftPart.rotation.Rotate(vessel::ProfileCentroid(Definition.profile))));
			const FVector Up = (PartCentre - Centre).GetSafeNormal();
			const double Buoyancy = WaterDensity * Gravity * vessel::ProfileVolume(Definition.profile) * Submerged;
			const FVector Velocity = PointVelocity(PartCentre);
			const double Speed = Velocity.Size();
			double DragArea = 0.0;
			if (Speed > 1e-3 && Part < static_cast<int32>(DragCubes.size()))
			{
				const astro::Vec3d Local = CraftPart.rotation.Conjugate().Rotate(PlanetSim::DirectionToAstro(Transform.InverseTransformVectorNoScale(Velocity / Speed)));
				DragArea = vessel::DragArea(DragCubes[Part], Local);
			}
			const double DragLimit = Mass * Speed / FMath::Max(Dt, 1e-3) * 0.5;
			const double Drag = FMath::Min(0.5 * WaterDensity * Speed * Speed * DragArea * Submerged + 4.0 * Mass * Speed * Submerged, DragLimit);
			const FVector Force = Up * Buoyancy - (Speed > 1e-3 ? Velocity / Speed * Drag : FVector::ZeroVector);
			Hull->AddForceAtLocation(Force * PlanetSim::UnrealUnitsPerMeter, PartCentre);
			TotalForce += Force;
		}
	}

	// A part that has just touched down breaks if it came in faster than it can take.
	for (const TPair<int32, double>& Impact : ImpactSpeed)
	{
		if (TouchingParts.Contains(Impact.Key))
		{
			continue;
		}
		const int32 Index = FindPartIndex(Impact.Key);
		if (Index != INDEX_NONE && Impact.Value > Model->Definition(Index).crashTolerance)
		{
			OutDestroyed.AddUnique(Impact.Key);
			OutCauses.Add(FString::Printf(TEXT("broke on impact at %.0f m/s"), Impact.Value));
		}
	}
	if (bAnyWater && Fx && TouchingParts.Num() == 0 && TouchingNow.Num() > 0)
	{
		double Fastest = 0.0;
		for (const TPair<int32, double>& Impact : ImpactSpeed)
		{
			Fastest = FMath::Max(Fastest, Impact.Value);
		}
		const FVector Up = (ComWorld - Centre).GetSafeNormal();
		const double Level = Air.Terrain ? Air.Terrain->SurfaceHeight((Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized(), Feature) : 0.0;
		Fx->OnSplash(Centre + Up * ((Radius + Level) * PlanetSim::UnrealUnitsPerMeter), Up, Fastest);
	}
	TouchingParts = MoveTemp(TouchingNow);
	Conditions.bSplashed = bAnyWater && TouchingParts.Num() > 0;
	Conditions.bLanded = bAnyGround && TouchingParts.Num() > 0;
	return TotalForce;
}

void AVessel::UpdateCanopies(const FAtmosphereState& Air)
{
	const FVector AirVelocityWorld = Air.AirVelocityWorld;
	const double AirSpeed = AirVelocityWorld.Size();
	const FTransform& Transform = Hull->GetComponentTransform();
	TSet<int32> Seen;
	int32 OpenChutes = 0, Order = 0;
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		OpenChutes += Model->Definition(Index).parachute && !Part.chuteCut && Part.chuteDeploy > 0.0 ? 1 : 0;
	}
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		if (!Definition.parachute || Part.chuteCut || Part.chuteDeploy <= 0.0)
		{
			continue;
		}
		Seen.Add(Part.id);
		TObjectPtr<UProceduralMeshComponent>& Canopy = Canopies.FindOrAdd(Part.id);
		if (!Canopy)
		{
			Canopy = NewObject<UProceduralMeshComponent>(this);
			CanopyInflation.Remove(Part.id);
			Canopy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Canopy->SetupAttachment(Hull);
			Canopy->SetUsingAbsoluteLocation(true);
			Canopy->SetUsingAbsoluteRotation(true);
			Canopy->SetUsingAbsoluteScale(true);
			Canopy->RegisterComponent();
			if (UMaterialInterface* Cloth = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/Parts/MI_Part_Fabric.MI_Part_Fabric")))
			{
				for (int32 Section = 0; Section < 3; ++Section)
				{
					UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Cloth, this);
					Material->SetVectorParameterValue(TEXT("Color"), VesselPrivate::CanopyColors[Section]);
					Canopy->SetMaterial(Section, Material);
				}
			}
		}
		// The canopy trails the motion. It is only built again while it fills.
		const bool bFlying = AirSpeed > 1.0 && !Conditions.bSplashed && !Conditions.bLanded;
		Canopy->SetVisibility(bFlying);
		if (!bFlying)
		{
			continue;
		}
		const double Diameter = Definition.parachute->diameter;
		float& Built = CanopyInflation.FindOrAdd(Part.id, -1.0f);
		if (FMath::Abs(Part.chuteDeploy - Built) > 0.03 || (Part.chuteDeploy >= 1.0 && Built < 1.0f))
		{
			Built = static_cast<float>(Part.chuteDeploy);
			PlanetSim::BuildCanopy(*Canopy, 0.5 * Diameter, 1.15 * Diameter, Built);
		}
		const FVector Top = Transform.TransformPosition(PlanetSim::ToUnreal(Part.position + Part.rotation.Rotate({0.0, 0.0, Definition.MaxZ()})));
		// Sunlight comes through the cloth.
		const double SunHeight = FVector::DotProduct((Hull->GetComponentLocation() - Air.BodyCentreWorld).GetSafeNormal(), Director->GetSunDirection());
		const float Through = static_cast<float>(0.5 * FMath::SmoothStep(-0.02, 0.2, SunHeight));
		for (int32 Section = 0; Section < 2; ++Section)
		{
			if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Canopy->GetMaterial(Section)))
			{
				Material->SetVectorParameterValue(TEXT("Emissive"), VesselPrivate::CanopyColors[Section] * Through);
			}
		}
		// It sways and breathes; several of them push each other aside.
		const double Time = GetWorld()->GetTimeSeconds() + 1.7 * Part.id;
		const FQuat Trailing = FRotationMatrix::MakeFromZX(-AirVelocityWorld / AirSpeed, Transform.GetUnitAxis(EAxis::X)).ToQuat();
		const double Aside = OpenChutes > 1 ? FMath::DegreesToRadians(17.0) * Part.chuteDeploy : 0.0;
		const double Round = UE_DOUBLE_TWO_PI * Order++ / FMath::Max(OpenChutes, 1);
		const FQuat Sway = FQuat(FVector(-FMath::Sin(Round), FMath::Cos(Round), 0.0), Aside + 0.02 * FMath::Sin(0.9 * Time)) * FQuat(FVector::ForwardVector, 0.025 * FMath::Sin(0.63 * Time));
		const double Breath = 1.0 + 0.012 * FMath::Sin(3.1 * Time);
		Canopy->SetWorldLocationAndRotation(Top, Trailing * Sway);
		Canopy->SetWorldScale3D(FVector(Breath, Breath, 2.0 - Breath));
	}
	for (auto It = Canopies.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (It.Value())
			{
				It.Value()->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}
}

bool AVessel::HasLegs() const
{
	for (int32 Index = 0; Model && Index < Model->PartCount(); ++Index)
	{
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		if (Definition.leg || (Definition.airframe && !Definition.airframe->wheels.empty()))
		{
			return true;
		}
	}
	return false;
}

bool AVessel::AreLegsDown() const
{
	for (int32 Index = 0; Model && Index < Model->PartCount(); ++Index)
	{
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		if ((Definition.leg || (Definition.airframe && !Definition.airframe->wheels.empty())) && !Model->GetCraft().parts[Index].legDown)
		{
			return false;
		}
	}
	return true;
}

void AVessel::SetLegs(bool bDown)
{
	if (Model)
	{
		Model->SetLegs(bDown);
	}
}

void AVessel::ToggleLegs()
{
	if (!HasLegs())
	{
		return;
	}
	if (Airplane)
	{
		if (Airplane->bGearBroken)
		{
			Director->SetStatusMessage(TEXT("The landing gear is broken."));
			return;
		}
		if (AreLegsDown() && Airplane->IsOnWheels())
		{
			Director->SetStatusMessage(TEXT("The wheels stay down while the plane stands on them."));
			return;
		}
	}
	SetLegs(!AreLegsDown());
	Director->SetStatusMessage(Airplane ? (AreLegsDown() ? TEXT("Wheels down.") : TEXT("Wheels up.")) : AreLegsDown() ? TEXT("Landing legs out.") : TEXT("Landing legs in."));
}

FVector AVessel::UpdateAirplane(double Dt)
{
	const FAtmosphereState Air = Director->GetAtmosphereState(this);
	const FTransform& Transform = Hull->GetComponentTransform();
	const bool bWereDown = Airplane->IsOnWheels();
	FVector Acceleration, Turning;
	Airplane->SetAssist(bSas);
	Airplane->SetKeys(-RotationInput.Y, -RotationInput.Z, -RotationInput.X);
	Airplane->Step(*Model, Air, Transform, Hull->GetPhysicsAngularVelocityInRadians(), Director->GetFreeAcceleration(*this),
		Director->GetVesselBody(this) == astro::BodyId::Earth, Throttle, Dt, Acceleration, Turning);
	Hull->AddForce(Acceleration * PlanetSim::UnrealUnitsPerMeter, NAME_None, /*bAccelChange=*/true);
	Hull->AddTorqueInRadians(Turning, NAME_None, /*bAccelChange=*/true);
	LastThrust += Airplane->GetReadings().thrust;
	if (Airplane->GetLastStep().legBroken && !Airplane->bGearBroken)
	{
		Airplane->bGearBroken = true;
		SetLegs(false);
		if (Director->GetActiveVesselActor() == this)
		{
			Director->SetStatusMessage(FString::Printf(TEXT("The landing gear broke: down at %.0f m/s."), Airplane->GetLastStep().touchdown));
		}
	}
	else if (!bWereDown && Airplane->GetLastStep().touchdown > 0.3 && Director->GetActiveVesselActor() == this && Air.AirVelocityWorld.SizeSquared() > 400.0)
	{
		Director->SetStatusMessage(FString::Printf(TEXT("Touchdown at %.1f m/s."), Airplane->GetLastStep().touchdown));
	}
	Airplane->Show(*Model);
	return Acceleration * MassProps.mass;
}

void AVessel::UpdateLegs(double Dt)
{
	if (!HasLegs())
	{
		return;
	}
	// On the way down to the ground they come out by themselves.
	const double Altitude = Director->GetAtmosphereState(this).SurfaceAltitude;
	const double Climb = LastLegAltitude >= 0.0 && Dt > 0.0 ? (Altitude - LastLegAltitude) / Dt : 0.0;
	LastLegAltitude = Altitude;
	if (!Airplane && Altitude < VesselPrivate::LegsOutAltitude && Climb < -1.0 && !AreLegsDown())
	{
		SetLegs(true);
		if (Director->GetActiveVesselActor() == this)
		{
			Director->SetStatusMessage(TEXT("Landing legs out."));
		}
	}
	Model->MoveLegs(Dt);
	for (TPair<int32, FMovingPart>& Each : Moving)
	{
		const vessel::PartDefinition& Definition = Model->Definition(Each.Key);
		const vessel::CraftPart& Part = Model->GetCraft().parts[Each.Key];
		FMovingPart& Foot = Each.Value;
		if (Foot.Pieces.Foot)
		{
			// The shock absorber gives by as much as the physics lets the foot sink in.
			Foot.Pushed = FMath::Lerp(FMath::Min(Foot.Wanted, 0.5), Foot.Pushed, FMath::Exp(-12.0 * Dt));
			const double In = Definition.leg->travel * (1.0 - Part.legDeploy) + Foot.Pushed;
			Foot.Pieces.Foot->SetRelativeLocation(PlanetSim::ToUnreal(astro::Vec3d(0.0, 0.0, In)));
		}
	}
}

FQuat AVessel::GetNozzleTurn(int32 PartIndex) const
{
	const FMovingPart* Part = Moving.Find(PartIndex);
	const astro::Vec3d Turn = Part ? Part->Turn : astro::Vec3d();
	return PlanetSim::AngularVelocityToUnreal(Turn).IsNearlyZero(1.0e-6) ? FQuat::Identity
		: FQuat::MakeFromRotationVector(PlanetSim::AngularVelocityToUnreal(Turn));
}

void AVessel::UpdateNozzles(double Dt)
{
	for (TPair<int32, FMovingPart>& Each : Moving)
	{
		const vessel::PartDefinition& Definition = Model->Definition(Each.Key);
		if (Definition.engine)
		{
			// The actuators need a moment; the model's thrust turns at once.
			const vessel::CraftPart& Part = Model->GetCraft().parts[Each.Key];
			const astro::Vec3d Wanted = EngineTest ? EngineTest->Gimbal : Part.rotation.Conjugate().Rotate(Part.gimbal);
			if ((Wanted - Each.Value.Turn).LengthSquared() < 1.0e-11)
			{
				continue;
			}
			Each.Value.Turn = Wanted + (Each.Value.Turn - Wanted) * FMath::Exp(-10.0 * Dt);
			PlanetSim::TurnNozzles(Each.Value.Pieces, *Definition.engine, GetNozzleTurn(Each.Key));
		}
	}
}

void AVessel::UpdateHeatGlow(float GameSeconds)
{
	// What is stacked on either end of each part passes on some of its heat and its soot.
	struct FEnds
	{
		float Heat[2] = {0.0f, 0.0f};  // K, below and above
		float Soot[2] = {0.0f, 0.0f};
	};
	const std::vector<vessel::CraftPart>& Parts = Model->GetCraft().parts;
	TArray<FEnds> Ends;
	Ends.SetNum(static_cast<int32>(Parts.size()));
	auto Pass = [this, &Ends, &Parts](int32 To, int32 From) {
		const int32 End = Parts[To].rotation.Conjugate().Rotate(Parts[From].position - Parts[To].position).z > 0.0 ? 1 : 0;
		Ends[To].Heat[End] = FMath::Max(Ends[To].Heat[End], static_cast<float>(Parts[From].skinTemperature));
		Ends[To].Soot[End] = FMath::Max(Ends[To].Soot[End], PartChar.FindRef(Parts[From].id));
	};
	for (int32 Index = 0; Index < Ends.Num(); ++Index)
	{
		if (Parts[Index].parent >= 0 && !Parts[Index].surfaceAttached)
		{
			Pass(Index, Parts[Index].parent);
			Pass(Parts[Index].parent, Index);
		}
	}
	const FVector HotSide = Hull->GetComponentQuat().RotateVector(HeatFrom);
	for (int32 First = 0; First < Materials.Num();)
	{
		const int32 Index = MaterialParts[First];
		int32 End = First + 1;
		while (End < Materials.Num() && MaterialParts[End] == Index)
		{
			++End;
		}
		if (Index >= Model->PartCount())
		{
			break;
		}
		const vessel::CraftPart& Part = Model->GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model->Definition(Index);
		// Hot skin glows with its black-body colour (dull red ~800 K to yellow-white), most on the side that meets the air.
		FLinearColor Heat(HotSide);
		Heat.A = static_cast<float>(Part.skinTemperature);
		FLinearColor HeatEnds = FLinearColor::Black, SootEnds(0.0f, 0.0f, 2.2f, 0.0f);
		HeatEnds.R = Ends[Index].Heat[0] > 0.0f ? Ends[Index].Heat[0] : Heat.A;
		HeatEnds.G = Ends[Index].Heat[1] > 0.0f ? Ends[Index].Heat[1] : Heat.A;
		SootEnds.R = Ends[Index].Soot[0];
		SootEnds.G = Ends[Index].Soot[1];

		// Char from heat (shields brown and blacken above ~650 K), soot from burning: a kerosene
		// engine is half black after a couple of minutes of running, others stay clean.
		float& Char = PartChar.FindOrAdd(Part.id);
		Char = FMath::Max(Char, static_cast<float>(FMath::Clamp((Part.skinTemperature - 650.0) / 1000.0, 0.0, 1.0)));
		const bool bBurning = Definition.engine && Part.activated && !Part.flamedOut && (!Definition.engine->throttleable || Throttle > 0.0f);
		if (bBurning)
		{
			const PlanetSimFx::EPropellantKind Kind = PlanetSimFx::PropellantKind(*Definition.engine);
			const bool bSooty = Kind == PlanetSimFx::EPropellantKind::Kerolox || Kind == PlanetSimFx::EPropellantKind::Solid;
			const float Most = bSooty ? 0.6f : 0.15f;
			Char = FMath::Max(Char, FMath::Min(Most, Char + GameSeconds * Most / 144.0f));
		}

		// Nozzles that radiate their heat away glow within seconds, and cool more slowly.
		FLinearColor Nozzle = FLinearColor::Black;
		if (Definition.engine && Definition.engine->nozzleTemperature > 0.0)
		{
			float& Warmth = NozzleHeat.FindOrAdd(Part.id);
			const float Power = bBurning ? (EngineTest ? Throttle : Definition.engine->throttleable ? FMath::Lerp(static_cast<float>(Definition.engine->minThrottle), 1.0f, Throttle) : 1.0f) : 0.0f;
			const float Target = FMath::Pow(Power, 0.2f) * (Power > 0.0f ? 1.0f : 0.0f);  // T goes with the 4th root of the heat
			Warmth = FMath::Lerp(Warmth, Target, 1.0f - FMath::Exp(-GameSeconds / (Target > Warmth ? 5.0f : 20.0f)));
			Nozzle = PlanetSimFx::HeatGlow(290.0 + Warmth * (Definition.engine->nozzleTemperature - 290.0));
		}
		for (; First < End; ++First)
		{
			if (UMaterialInstanceDynamic* Material = Materials[First])
			{
				Material->SetVectorParameterValue(TEXT("Heat"), Heat);
				Material->SetVectorParameterValue(TEXT("HeatEnds"), HeatEnds);
				Material->SetVectorParameterValue(TEXT("SootEnds"), SootEnds);
				Material->SetVectorParameterValue(TEXT("HotGlow"), Nozzle);
				if (Char > 0.0f)  // also restores it on materials rebuilt after staging
				{
					Material->SetScalarParameterValue(TEXT("Char"), Char);
				}
			}
		}
	}
}

void AVessel::UpdateControl(double Dt, astro::Vec3d& OutGimbalCommand, FVector& OutWheelTorqueWorld)
{
	using namespace VesselPrivate;
	const FQuat Rotation = Hull->GetComponentQuat();
	const FVector Omega = Hull->GetPhysicsAngularVelocityInRadians();
	FVector Command = RotationInput;

	if (!Command.IsNearlyZero())
	{
		bHoldValid = false;
	}
	else if (bSas)
	{
		FVector DesiredOmega = FVector::ZeroVector;
		if (bHasPointTarget)
		{
			const FVector Nose = Rotation.GetUpVector();
			const FVector Axis = FVector::CrossProduct(Nose, PointTarget);
			const double SinAngle = Axis.Size();
			const double Angle = FMath::Atan2(SinAngle, FVector::DotProduct(Nose, PointTarget));
			if (SinAngle > 1e-6)
			{
				DesiredOmega = Axis / SinAngle * FMath::Min(Angle * SasPointGain, SasMaxRate);
			}
			else if (Angle > 1.0)
			{
				DesiredOmega = Rotation.GetRightVector() * SasMaxRate;  // pointing exactly backwards
			}
			// Roll isn't constrained; the rate damping below stops any roll.
		}
		else
		{
			if (!bHoldValid)
			{
				HoldAttitude = Rotation;
				bHoldValid = true;
			}
			FQuat Error = HoldAttitude * Rotation.Inverse();
			Error.Normalize();
			if (Error.W < 0.0)
			{
				Error = FQuat(-Error.X, -Error.Y, -Error.Z, -Error.W);
			}
			FVector Axis;
			double Angle = 0.0;
			Error.ToAxisAndAngle(Axis, Angle);
			if (Angle > 1e-6)
			{
				DesiredOmega = Axis * FMath::Min(Angle * SasPointGain, SasMaxRate);
			}
		}

		// Angular acceleration wanted, then torque, then normalised command.
		const double RateTime = FMath::Max(SasRateSteps * Dt, SasMinRateTime);
		const FVector AlphaLocal = Rotation.UnrotateVector((DesiredOmega - Omega) / RateTime);
		const astro::Mat3d& I = MassProps.inertia;
		const FVector TorqueNeeded(AlphaLocal.X * I.m[0][0], AlphaLocal.Y * I.m[1][1], AlphaLocal.Z * I.m[2][2]);  // N m
		const double Wheels = FMath::Max(Model->ReactionTorque(), 1.0);
		const double Lever = FMath::Max(MassProps.centerOfMass.z - Model->MinZ(), 1.0);
		const double Gimbal = LastThrust * FMath::Sin(FMath::DegreesToRadians(5.0)) * Lever;
		const FVector Capacity(Wheels + Gimbal, Wheels + Gimbal, Wheels);
		Command = FVector(FMath::Clamp(TorqueNeeded.X / Capacity.X, -1.0, 1.0), FMath::Clamp(TorqueNeeded.Y / Capacity.Y, -1.0, 1.0),
			FMath::Clamp(TorqueNeeded.Z / Capacity.Z, -1.0, 1.0));
	}

	OutWheelTorqueWorld = Rotation.RotateVector(Command * (Model->ReactionTorque() * KgM2ToUnreal));
	OutGimbalCommand = PlanetSim::AngularVelocityToAstro(FVector(Command.X, Command.Y, 0.0));
}

void AVessel::HandleInput(APlayerController* PC, float RealDeltaSeconds)
{
	auto Pressed = [PC](const FKey& Key) { return PC->WasInputKeyJustPressed(Key); };
	// The test stand has its own controls; only the camera is the same.
	if (!EngineTest)
	{
		HandleFlightKeys(PC, RealDeltaSeconds);
		if (!IsValid(this) || PC->GetPawn() != this)
		{
			return;
		}
	}
	// The map view has its own camera controls.
	if (Director->IsMapActive())
	{
		return;
	}
	if (PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		float MouseX = 0.0f, MouseY = 0.0f;
		PC->GetInputMouseDelta(MouseX, MouseY);
		const FPlanetSimSettings& Settings = PlanetSimSettings::Get();
		Camera->AddYawPitch(MouseX * 3.0f * Settings.MouseSpeed, MouseY * (Settings.bInvertMouse ? 3.0f : -3.0f) * Settings.MouseSpeed);
	}
	if (Pressed(EKeys::MouseScrollUp))
	{
		Camera->Zoom(0.85f);
	}
	if (Pressed(EKeys::MouseScrollDown))
	{
		Camera->Zoom(1.0f / 0.85f);
	}
}

void AVessel::HandleFlightKeys(APlayerController* PC, float RealDeltaSeconds)
{
	using namespace VesselPrivate;
	auto Down = [PC](EPlanetSimKey Key) { return PlanetSimKeys::Down(PC, Key) ? 1.0f : 0.0f; };
	auto Pressed = [PC](EPlanetSimKey Key) { return PlanetSimKeys::Pressed(PC, Key); };

	const float ThrottleChange = Down(EPlanetSimKey::ThrottleUp) - Down(EPlanetSimKey::ThrottleDown);
	if (ThrottleChange != 0.0f)
	{
		Throttle = FMath::Clamp(Throttle + ThrottleChange * ThrottleRate * RealDeltaSeconds, 0.0f, 1.0f);
		StopAutopilot();
	}
	if (Pressed(EPlanetSimKey::ThrottleFull))
	{
		Throttle = 1.0f;
		StopAutopilot();
	}
	if (Pressed(EPlanetSimKey::ThrottleCut))
	{
		Throttle = 0.0f;
		StopAutopilot();
	}

	const double Sideways = Down(EPlanetSimKey::YawLeft) - Down(EPlanetSimKey::YawRight), Round = Down(EPlanetSimKey::RollLeft) - Down(EPlanetSimKey::RollRight);
	// Planes turn by banking: the two keys beside the pitch keys roll them.
	RotationInput = HeldInput + FVector(Airplane ? Round : Sideways, Down(EPlanetSimKey::PitchDown) - Down(EPlanetSimKey::PitchUp), Airplane ? Sideways : Round);
	HandleStick(RealDeltaSeconds);
	if (!RotationInput.IsNearlyZero())
	{
		StopAutopilot();
	}
	if (Pressed(EPlanetSimKey::Sas))
	{
		SetSasEnabled(!bSas);
	}
	if (Pressed(EPlanetSimKey::Stage) && GetNextStage() >= 0)
	{
		ActivateNextStage();
	}
	if (Pressed(EPlanetSimKey::Legs))
	{
		ToggleLegs();
	}
	if (Airplane)
	{
		HandlePlaneKeys(PC);
	}

	if (Pressed(EPlanetSimKey::WarpFaster))
	{
		Director->RequestWarpIndex(Director->GetWarpIndex() + 1);
	}
	if (Pressed(EPlanetSimKey::WarpSlower))
	{
		Director->RequestWarpIndex(Director->GetWarpIndex() - 1);
	}
	if (Pressed(EPlanetSimKey::WarpStop))
	{
		Director->RequestWarpIndex(0);
	}
	if (Pressed(EPlanetSimKey::PreviousVessel))
	{
		Director->SwitchToAdjacentVessel(-1);
		return;
	}
	if (Pressed(EPlanetSimKey::NextVessel))
	{
		Director->SwitchToAdjacentVessel(1);
		return;
	}
	if (Pressed(EPlanetSimKey::Relaunch) || Pressed(EPlanetSimKey::Hangar))
	{
		TFunction<void()> Leave = [Universe = TWeakObjectPtr<AUniverseDirector>(Director), bHangar = Pressed(EPlanetSimKey::Hangar)]() {
			if (!Universe.IsValid())
			{
				return;
			}
			if (bHangar)
			{
				APlanetSimGameMode::TravelToHangar(Universe.Get(), Universe->LaunchCraftName);
			}
			else
			{
				Universe->RelaunchCraft();
			}
		};
		if (UGameUiSubsystem* Ui = UGameUiSubsystem::Get(this))
		{
			Ui->Autosave(MoveTemp(Leave));
		}
		else
		{
			Leave();
		}
		return;
	}
	if (Pressed(EPlanetSimKey::Map))
	{
		Director->ToggleMap();
	}
	if (Pressed(EPlanetSimKey::QuickSave))
	{
		UGameUiSubsystem* Ui = UGameUiSubsystem::Get(this);  // takes a picture too
		Ui ? Ui->SaveFlight(PlanetSimSaves::Quicksave) : Director->SaveGame(PlanetSimSaves::Quicksave);
	}
	if (Pressed(EPlanetSimKey::QuickLoad))
	{
		Director->LoadGame(PlanetSimSaves::Quicksave);
		return;
	}
	if (Pressed(EPlanetSimKey::AscentPilot))
	{
		if (Autopilot && !Autopilot->IsComplete())
		{
			StopAutopilot();
		}
		else
		{
			StartAscentAutopilot(110e3);
		}
	}
	if (Pressed(EPlanetSimKey::ToOrbit))
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselInOrbit(150e3);
	}
	if (Pressed(EPlanetSimKey::ToMoon))
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselOnLunarTransfer();
	}
}

void AVessel::HandlePlaneKeys(APlayerController* PC)
{
	auto Pressed = [PC](EPlanetSimKey Key) { return PlanetSimKeys::Pressed(PC, Key); };
	if (Pressed(EPlanetSimKey::FlapsDown) || Pressed(EPlanetSimKey::FlapsUp))
	{
		StepFlaps(Pressed(EPlanetSimKey::FlapsDown) ? 1 : -1);
	}
	if (Pressed(EPlanetSimKey::View))
	{
		Camera->NextView();
	}
	if (Pressed(EPlanetSimKey::AirBrake))
	{
		ToggleAirBrake();
	}
	if (Pressed(EPlanetSimKey::ParkingBrake))
	{
		ToggleParkingBrake();
	}
	if (Airplane->IsParkingBrakeOn() && Throttle > 0.4f)
	{
		Airplane->SetParkingBrake(false);
		Director->SetStatusMessage(TEXT("Parking brake off."));
	}
	// The stage key is free on a plane without stages: held down, it brakes the wheels.
	Airplane->SetWheelBrake(FMath::Max(HeldWheelBrake, bStickBrake || (GetNextStage() < 0 && PlanetSimKeys::Down(PC, EPlanetSimKey::Stage)) ? 1.0f : 0.0f));
}

void AVessel::StepFlaps(int32 Stops)
{
	Airplane->SetFlaps(Airplane->GetFlaps() + Stops);
	static const TCHAR* const Names[] = {TEXT("Flaps up."), TEXT("Flaps half down, for take-off."), TEXT("Flaps down, for landing.")};
	Director->SetStatusMessage(Names[Airplane->GetFlaps()]);
}

void AVessel::ToggleAirBrake()
{
	Airplane->SetAirBrake(!Airplane->IsAirBrakeOut());
	Director->SetStatusMessage(Airplane->IsAirBrakeOut() ? TEXT("Air brake out.") : TEXT("Air brake in."));
}

void AVessel::ToggleParkingBrake()
{
	Airplane->SetParkingBrake(!Airplane->IsParkingBrakeOn());
	Director->SetStatusMessage(Airplane->IsParkingBrakeOn() ? TEXT("Parking brake on.") : TEXT("Parking brake off."));
}

void AVessel::HandleStick(float RealDeltaSeconds)
{
	const FPlanetSimSettings& Settings = PlanetSimSettings::Get();
	const PlanetSimStick::FReading Stick = PlanetSimStick::Read();
	const FVector Steering = PlanetSimStick::Steering(Stick, Settings);  // nose up, right wing down, nose right
	if (Airplane)
	{
		Airplane->SetStick(Steering.X, Steering.Y, Steering.Z);
	}
	else
	{
		// A rocket has no wings to bank with: the stick leans it over, the twist rolls it.
		RotationInput = (RotationInput + FVector(-Steering.Y, -Steering.X, -Steering.Z)).BoundToBox(FVector(-1.0), FVector(1.0));
	}
	// The hat looks round: from behind and the cockpit as long as it is held, else it turns the camera.
	if (Stick.Hat >= 0)
	{
		const float Way = FMath::UnwindDegrees(static_cast<float>(Stick.Hat));
		if (!Airplane || Camera->GetView() == EFlightView::Free)
		{
			Camera->AddYawPitch(FMath::Sin(FMath::DegreesToRadians(Way)) * 80.0f * RealDeltaSeconds, FMath::Cos(FMath::DegreesToRadians(Way)) * 60.0f * RealDeltaSeconds);
		}
		else
		{
			const bool bAhead = FMath::Abs(Way) < 10.0f;
			Camera->SetLook(bAhead ? 0.0f : FMath::Clamp(Way, -160.0f, 160.0f), bAhead ? 35.0f : 0.0f);
		}
		bStickLook = true;
	}
	else if (bStickLook)
	{
		Camera->SetLook(0.0f, 0.0f);
		bStickLook = false;
	}
	bStickBrake = false;
	if (!Stick.bConnected)
	{
		StickLever = -1.0f;
		StickButtons = ~0u;
		return;
	}
	if (const float Lever = PlanetSimStick::Throttle(Stick, Settings); Lever >= 0.0f)
	{
		if (StickLever < 0.0f)
		{
			StickLever = Lever;
		}
		else if (FMath::Abs(Lever - StickLever) > 0.008f || (Lever != StickLever && (Lever <= 0.0f || Lever >= 1.0f)))
		{
			StickLever = Lever;
			StopAutopilot();
			SetThrottle(Lever);
		}
	}
	const uint32 Pressed = Stick.Buttons & ~StickButtons;
	StickButtons = Stick.Buttons;
	for (int32 Button = 0; Button < PlanetSimStick::ButtonCount; ++Button)
	{
		const EStickAction Action = static_cast<EStickAction>(Settings.StickButtons[Button]);
		bStickBrake |= Action == EStickAction::WheelBrake && ((Stick.Buttons >> Button) & 1u);
		if (!((Pressed >> Button) & 1u))
		{
			continue;
		}
		switch (Action)
		{
		case EStickAction::AirBrake:
			if (Airplane)
			{
				ToggleAirBrake();
			}
			break;
		case EStickAction::FlapsDown:
		case EStickAction::FlapsUp:
			if (Airplane)
			{
				StepFlaps(Action == EStickAction::FlapsDown ? 1 : -1);
			}
			break;
		case EStickAction::ParkingBrake:
			if (Airplane)
			{
				ToggleParkingBrake();
			}
			break;
		case EStickAction::View:
			if (Airplane)
			{
				Camera->NextView();
			}
			break;
		case EStickAction::Gear:
			ToggleLegs();
			break;
		case EStickAction::Stability:
			SetSasEnabled(!bSas);
			Director->SetStatusMessage(Airplane ? (bSas ? TEXT("Stability help on.") : TEXT("Stability help off: careful.")) : bSas ? TEXT("SAS on.") : TEXT("SAS off."));
			break;
		case EStickAction::Stage:
			if (GetNextStage() >= 0)
			{
				ActivateNextStage();
			}
			break;
		case EStickAction::Map:
			Director->ToggleMap();
			break;
		default:
			break;
		}
	}
}

void AVessel::StartAscentAutopilot(double TargetAltitudeMeters)
{
	Autopilot = MakeUnique<FAscentAutopilot>(TargetAltitudeMeters);
	bManeuverAutopilot = false;
	bSas = true;
}

void AVessel::StartManeuverAutopilot()
{
	Autopilot = MakeUnique<FManeuverAutopilot>();
	bManeuverAutopilot = true;
	bSas = true;
}

const FManeuverAutopilot* AVessel::GetManeuverAutopilot() const
{
	return bManeuverAutopilot ? static_cast<const FManeuverAutopilot*>(Autopilot.Get()) : nullptr;
}

void AVessel::StopAutopilot()
{
	if (Autopilot)
	{
		if (!Autopilot->IsComplete())
		{
			Throttle = 0.0f;
		}
		Autopilot.Reset();
		bManeuverAutopilot = false;
		bHasPointTarget = false;
		bHoldValid = false;
	}
}

void AVessel::PsOrbit(float AltitudeKm)
{
	if (Director)
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselInOrbit(AltitudeKm * 1000.0);
	}
}

void AVessel::PsMoon()
{
	if (Director)
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselOnLunarTransfer();
	}
}

void AVessel::PsRelaunch()
{
	if (Director)
	{
		Director->RelaunchCraft();
	}
}

void AVessel::PsWarp(int32 Index)
{
	if (Director)
	{
		Director->RequestWarpIndex(Index);
	}
}

void AVessel::PsAscent(float TargetAltitudeKm)
{
	StartAscentAutopilot(TargetAltitudeKm * 1000.0);
}

void AVessel::PsSave(const FString& Name)
{
	if (Director)
	{
		Director->SaveGame(Name.IsEmpty() ? FString(TEXT("quicksave")) : Name);
	}
}

void AVessel::PsLoad(const FString& Name)
{
	if (Director)
	{
		Director->LoadGame(Name.IsEmpty() ? FString(TEXT("quicksave")) : Name);
	}
}

void AVessel::PsMoonTransfer(float PeriapsisKm)
{
	if (Director)
	{
		Director->PlanTransferToBody(astro::BodyId::Moon, (PeriapsisKm > 0.0f ? PeriapsisKm : 100.0f) * 1000.0);
	}
}

void AVessel::PsExecuteNode()
{
	StartManeuverAutopilot();
}

void AVessel::PsMap()
{
	if (Director)
	{
		Director->ToggleMap();
	}
}

void AVessel::PsWarpToNode()
{
	if (Director)
	{
		Director->WarpToNextNode();
	}
}

void AVessel::PsReentry(float Speed, float FlightPathDeg, float HeightKm, float NoseDeg)
{
	if (Director)
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselOnReentry(Speed > 0.0f ? Speed : 3415.0, FlightPathDeg != 0.0f ? FlightPathDeg : -2.2,
			HeightKm > 0.0f ? HeightKm * 1.0e3 : 78e3, NoseDeg != 0.0f ? NoseDeg : 180.0);
	}
}

void AVessel::PsStage()
{
	ActivateNextStage();
}

void AVessel::PsCamera(float Distance, float Pitch, float Yaw)
{
	Camera->SetView(EFlightView::Free);
	Camera->DistanceMeters = FMath::Max(Distance, 5.0f);
	Camera->PitchDeg = FMath::Clamp(Pitch, -85.0f, 85.0f);
	Camera->YawDeg = Yaw;
}

void AVessel::PsCameraFocus(float Meters)
{
	Camera->FocusOffsetMeters = Meters;
}

void AVessel::PsLand(float LatitudeDeg, float LongitudeDeg, float HeightMeters)
{
	if (Director)
	{
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselAboveSurface(astro::BodyId::Moon, LatitudeDeg, LongitudeDeg, HeightMeters > 0.0f ? HeightMeters : 500.0);
	}
}

void AVessel::PsLandOn(const FString& BodyName, float LatitudeDeg, float LongitudeDeg, float HeightMeters)
{
	if (!Director)
	{
		return;
	}
	for (int32 Index = 1; Index < astro::kBodyCount; ++Index)
	{
		if (BodyName.Equals(PlanetSim::BodyName(static_cast<astro::BodyId>(Index)), ESearchCase::IgnoreCase))
		{
			StopAutopilot();
			Throttle = 0.0f;
			Director->PlaceActiveVesselAboveSurface(static_cast<astro::BodyId>(Index), LatitudeDeg, LongitudeDeg, HeightMeters > 0.0f ? HeightMeters : 500.0);
			return;
		}
	}
}

void AVessel::PsLandLit(float LatitudeDeg, float LongitudeDeg, float SunElevationDeg, float HeightMeters, float MaxCover)
{
	if (!Director)
	{
		return;
	}
	Director->AdvanceToSunAt(LatitudeDeg, LongitudeDeg, SunElevationDeg, false, MaxCover);
	PsLandOn(PlanetSim::BodyName(astro::BodyId::Earth), LatitudeDeg, LongitudeDeg, HeightMeters);
}

void AVessel::PsLandSunlit(const FString& BodyName, float SunElevationDeg, float HeightMeters)
{
	if (!Director)
	{
		return;
	}
	for (int32 Index = 1; Index < astro::kBodyCount; ++Index)
	{
		const astro::BodyId Body = static_cast<astro::BodyId>(Index);
		if (!BodyName.Equals(PlanetSim::BodyName(Body), ESearchCase::IgnoreCase))
		{
			continue;
		}
		// The subsolar point, then east of it along its latitude (past noon there).
		const double Ut = Director->GetUniversalTime();
		const astro::Vec3d ToSun = astro::BodyStateRelativeTo(astro::BodyId::Sun, Body, Ut).position;
		const astro::Vec3d Fixed = astro::BodyFixedToEcliptic(Body, Ut).Transposed() * ToSun.Normalized();
		const astro::LatLonAlt Subsolar = astro::BodyFixedToLatLonAlt(Fixed, 1.0);
		const double Latitude = FMath::RadiansToDegrees(Subsolar.latitude);
		// sin(elevation) = sin^2(lat) + cos^2(lat) cos(hour angle), both points on that latitude.
		const double SinLat = FMath::Sin(Subsolar.latitude), CosLat = FMath::Cos(Subsolar.latitude);
		const double CosHour = (FMath::Sin(FMath::DegreesToRadians(SunElevationDeg)) - SinLat * SinLat) / FMath::Max(CosLat * CosLat, 1e-3);
		const double Longitude = FMath::RadiansToDegrees(Subsolar.longitude + FMath::Acos(FMath::Clamp(CosHour, -1.0, 1.0)));
		UE_LOG(LogPlanetSim, Log, TEXT("PsLandSunlit %s: subsolar %.1f, %.1f; landing at %.1f, %.1f"), *BodyName, Latitude,
			FMath::RadiansToDegrees(Subsolar.longitude), Latitude, FMath::UnwindDegrees(Longitude));
		PsLandOn(BodyName, static_cast<float>(Latitude), static_cast<float>(FMath::UnwindDegrees(Longitude)), HeightMeters);
		return;
	}
}

void AVessel::PsLook(const FString& BodyName, float OffsetDeg)
{
	if (!Director)
	{
		return;
	}
	for (int32 Index = 0; Index < astro::kBodyCount; ++Index)
	{
		const astro::BodyId Body = static_cast<astro::BodyId>(Index);
		if (!BodyName.Equals(PlanetSim::BodyName(Body), ESearchCase::IgnoreCase))
		{
			continue;
		}
		const double Ut = Director->GetUniversalTime();
		const astro::Vec3d From = Director->GetVesselState(this).position;
		const astro::Vec3d To = astro::BodyStateRelativeTo(Body, Director->GetVesselBody(this), Ut).position;
		const FVector Look = Director->BciDirectionToWorld((To - From).Normalized());
		// The camera sits on the far side of the vessel from the body (same axes as UOrbitCameraComponent).
		const FVector Up = Director->GetLocalUp(GetCenterOfMassWorld());
		const FVector Reference = FMath::Abs(FVector::DotProduct(FVector::ForwardVector, Up)) < 0.95 ? FVector::ForwardVector : FVector::RightVector;
		const FVector Forward = (Reference - Up * FVector::DotProduct(Reference, Up)).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(Up, Forward);
		const FVector Offset = -Look;
		Camera->PitchDeg = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Offset, Up), -1.0, 1.0)))), -85.0f, 85.0f);
		Camera->YawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Offset, Right), FVector::DotProduct(Offset, Forward)))) + OffsetDeg;
		UE_LOG(LogPlanetSim, Log, TEXT("PsLook %s %.1f: camera yaw %.1f, pitch %.1f"), *BodyName, OffsetDeg, Camera->YawDeg, Camera->PitchDeg);
		return;
	}
	UE_LOG(LogPlanetSim, Warning, TEXT("PsLook: no body called '%s'"), *BodyName);
}

void AVessel::CutParachutes()
{
	if (!Model)
	{
		return;
	}
	for (int32 Index = 0; Index < Model->PartCount(); ++Index)
	{
		vessel::CraftPart& Part = Model->MutableCraft().parts[Index];
		if (Model->Definition(Index).parachute && Part.activated && !Part.chuteCut)
		{
			Part.chuteCut = true;
		}
	}
}

void AVessel::PsLegs(int32 Out)
{
	SetLegs(Out != 0);
}

void AVessel::PsPlane(int32 Flaps, int32 AirBrake, float WheelBrake, int32 ParkingBrake, int32 Help)
{
	if (!Airplane)
	{
		return;
	}
	if (Flaps >= 0)
	{
		Airplane->SetFlaps(Flaps);
	}
	if (AirBrake >= 0)
	{
		Airplane->SetAirBrake(AirBrake != 0);
	}
	if (WheelBrake >= 0.0f)
	{
		HeldWheelBrake = FMath::Clamp(WheelBrake, 0.0f, 1.0f);
		Airplane->SetWheelBrake(HeldWheelBrake);
	}
	if (ParkingBrake >= 0)
	{
		Airplane->SetParkingBrake(ParkingBrake != 0);
	}
	if (Help >= 0)
	{
		SetSasEnabled(Help != 0);
	}
}

void AVessel::PsFly(float HeightMeters, float Speed)
{
	if (Director && Airplane)
	{
		Director->PlaceActivePlaneInFlight(HeightMeters, Speed);
	}
}

void AVessel::PsApproach(float DistanceMeters)
{
	if (Director && Airplane)
	{
		Director->PlaceActivePlaneOnApproach(FMath::Clamp(DistanceMeters, 300.0f, 30000.0f));
	}
}

void AVessel::PsView(int32 View)
{
	Camera->SetView(static_cast<EFlightView>(FMath::Clamp(View, 0, static_cast<int32>(EFlightView::Count) - 1)));
}

void AVessel::PsLookAround(float YawDeg, float PitchDeg)
{
	Camera->SetLook(YawDeg, PitchDeg);
}

void AVessel::PsCutChute()
{
	CutParachutes();
}

void AVessel::PsQuality(int32 Level)
{
	PlanetSimQuality::SetLevel(Level);
}

void AVessel::PsGoToWeather(const FString& Kind, float HeightMeters, float OffsetKm)
{
	double Latitude = 0.0, Longitude = 0.0, Bearing = 0.0;
	if (Kind.Equals(TEXT("storm"), ESearchCase::IgnoreCase))
	{
		// Out in clear air, looking at the towers with the Sun behind (the offset is unused).
		if (Director && Director->GetWeather() && Director->GetWeather()->FindStormVantage(Latitude, Longitude, Bearing))
		{
			UE_LOG(LogPlanetSim, Log, TEXT("PsGoToWeather storm: %.2f, %.2f looking %.0f deg"), Latitude, Longitude, Bearing);
			StopAutopilot();
			Throttle = 0.0f;
			Director->PlaceActiveVesselAboveSurface(astro::BodyId::Earth, Latitude, Longitude, FMath::Max(HeightMeters, 50.0f));
			PsCameraBearing(static_cast<float>(Bearing));
		}
		else
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("PsGoToWeather: no sunlit storm right now"));
		}
		return;
	}
	if (Kind.Equals(TEXT("aurora"), ESearchCase::IgnoreCase))
	{
		// A clear, dark place beside the oval, looking at the curtains (the offset is unused).
		const AAuroraActor* Aurora = Director ? Director->GetAurora() : nullptr;
		if (Aurora && Director->GetWeather() &&
			Director->GetWeather()->FindAuroraVantage(Aurora->ActivityOverride >= 0.0f ? Aurora->ActivityOverride : weather::AuroraActivity(astro::ClockSeconds(Director->GetUniversalTime())), Latitude, Longitude, Bearing))
		{
			UE_LOG(LogPlanetSim, Log, TEXT("PsGoToWeather aurora: %.2f, %.2f looking %.0f deg"), Latitude, Longitude, Bearing);
			StopAutopilot();
			Throttle = 0.0f;
			Director->PlaceActiveVesselAboveSurface(astro::BodyId::Earth, Latitude, Longitude, FMath::Max(HeightMeters, 50.0f));
			PsCameraBearing(static_cast<float>(Bearing));
		}
		else
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("PsGoToWeather: no clear, dark sky by the aurora right now"));
		}
		return;
	}
	UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (Kind.Equals(TEXT("hurricane"), ESearchCase::IgnoreCase) && Universe && Director && Director->GetWeather() &&
		Director->GetWeather()->FindWeather(Kind, Latitude, Longitude))
	{
		// Move the clock on until the Sun stands 35-60 degrees over the strongest cyclone
		// (it hardly moves in a day), then look for it again.
		for (int32 HalfHour = 0; HalfHour < 48; ++HalfHour)
		{
			const double Ahead = HalfHour * 1800.0 * astro::kTimeScale;
			double SunLat = 0.0, SunLon = 0.0;
			weather::WeatherModel::Subsolar(astro::ClockSeconds(Universe->GetUniversalTime() + Ahead), SunLat, SunLon);
			const double A = FMath::DegreesToRadians(Latitude), B = FMath::DegreesToRadians(SunLat), C = FMath::DegreesToRadians(Longitude - SunLon);
			const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Sin(A) * FMath::Sin(B) + FMath::Cos(A) * FMath::Cos(B) * FMath::Cos(C)));
			if (Elevation > 35.0 && Elevation < 60.0)
			{
				Universe->AdvanceTime(Ahead);
				Director->GetWeather()->Rebuild(Universe->GetUniversalTime());
				UE_LOG(LogPlanetSim, Log, TEXT("PsGoToWeather hurricane: %.1f h later, Sun %.0f deg up"), Ahead / 3600.0, Elevation);
				break;
			}
		}
	}
	if (Director && Director->GetWeather() && Director->GetWeather()->FindWeather(Kind, Latitude, Longitude))
	{
		Latitude -= FMath::RadiansToDegrees(OffsetKm * 1000.0 / astro::GetBody(astro::BodyId::Earth).meanRadius);
		UE_LOG(LogPlanetSim, Log, TEXT("PsGoToWeather %s: %.1f, %.1f"), *Kind, Latitude, Longitude);
		StopAutopilot();
		Throttle = 0.0f;
		Director->PlaceActiveVesselAboveSurface(astro::BodyId::Earth, Latitude, Longitude, FMath::Max(HeightMeters, 50.0f));
	}
	else
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("PsGoToWeather: no %s weather right now"), *Kind);
	}
}

void AVessel::PsCameraBearing(float BearingDeg)
{
	// Once the frame has settled (after a jump), turn the camera, which sits behind the
	// vessel opposite the view, to look along the bearing.
	FTimerHandle AimTimer;
	GetWorldTimerManager().SetTimer(AimTimer, FTimerDelegate::CreateWeakLambda(this, [this, BearingDeg]() {
		if (!Director || !Camera)
		{
			return;
		}
		const FNavVectors Nav = Director->GetNavVectors(this);
		const double B = FMath::DegreesToRadians(BearingDeg);
		const FVector View = Nav.North * FMath::Cos(B) + Nav.East * FMath::Sin(B);
		const FVector Up = Director->GetLocalUp(GetCenterOfMassWorld());
		// The same horizontal axes as UOrbitCameraComponent.
		const FVector Reference = FMath::Abs(FVector::DotProduct(FVector::ForwardVector, Up)) < 0.95 ? FVector::ForwardVector : FVector::RightVector;
		const FVector Forward = (Reference - Up * FVector::DotProduct(Reference, Up)).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(Up, Forward);
		Camera->YawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(-View, Right), FVector::DotProduct(-View, Forward))));
	}), 0.5f, false);
}

void AVessel::PsWorldParam(const FString& Name, float Value)
{
	if (Director)
	{
		Director->SetWorldParameter(FName(*Name), Value);
	}
}

void AVessel::PsCloudParam(const FString& Name, float Value)
{
	if (Director && Director->GetCloudMaterial())
	{
		UMaterialInstanceDynamic* Clouds = Director->GetCloudMaterial();
		FLinearColor Colour;
		if (Clouds->Parent && Clouds->Parent->GetVectorParameterValue(FName(*Name), Colour))
		{
			Clouds->SetVectorParameterValue(FName(*Name), Colour * Value);  // a colour: so many times its own
			return;
		}
		Clouds->SetScalarParameterValue(FName(*Name), Value);
	}
}

void AVessel::PsWeather(float DayOffset)
{
	if (Director && Director->GetWeather())
	{
		Director->GetWeather()->DayOffset = DayOffset;
		Director->GetWeather()->Rebuild(Director->GetUniversalTime());
	}
}

void AVessel::PsEclipse(const FString& Kind, float HeightMeters, float MinutesLater)
{
	UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!Universe || !Director)
	{
		return;
	}
	const bool bLunar = Kind.Equals(TEXT("lunar"), ESearchCase::IgnoreCase);
	const astro::BodyId Target = bLunar ? astro::BodyId::Moon : astro::BodyId::Earth;
	const bool bTotal = Kind.Equals(TEXT("total"), ESearchCase::IgnoreCase);
	std::optional<astro::EclipseEvent> Event;
	double From = Universe->GetUniversalTime();
	do
	{
		Event = astro::FindEclipse(bLunar ? astro::BodyId::Earth : astro::BodyId::Moon, Target, From, 4000.0);
		From = Event ? Event->time + astro::kSecondsPerDay : From;
	}
	while (bTotal && Event && Event->share > 0.0);
	if (!Event)
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("PsEclipse: none in the next ten years"));
		return;
	}
	const astro::LatLonAlt Place = astro::BodyFixedToLatLonAlt(astro::BodyFixedToEcliptic(Target, Event->time).Transposed() * Event->ground, astro::GetBody(Target).meanRadius);
	const double Latitude = FMath::RadiansToDegrees(Place.latitude), Longitude = FMath::RadiansToDegrees(Place.longitude);
	const astro::CalendarDate Date = astro::CalendarFromSecondsSinceJ2000(Event->time);
	UE_LOG(LogPlanetSim, Log, TEXT("PsEclipse: %04d-%02d-%02d %02d:%02d, greatest at %.1f, %.1f, %.1f%% of the Sun left"), Date.year, Date.month, Date.day, Date.hour,
		Date.minute, Latitude, Longitude, 100.0 * Event->share);
	StopAutopilot();
	Throttle = 0.0f;
	Universe->AdvanceTime(Event->time + 60.0 * MinutesLater - Universe->GetUniversalTime());
	if (Director->GetWeather())
	{
		Director->GetWeather()->Rebuild(Universe->GetUniversalTime());
	}
	Director->PlaceActiveVesselAboveSurface(Target, Latitude, Longitude, FMath::Max(HeightMeters, 50.0f));
}

void AVessel::PsPadTime(float SunElevationDeg, float Morning, float MaxCover)
{
	if (Director && Director->AdvanceToSun(SunElevationDeg, Morning > 0.0f, MaxCover))
	{
		StopAutopilot();
		Director->RelaunchCraft();
	}
}

void AVessel::PsSite(float East, float North, float Up)
{
	if (const ASiteActor* Site = Director ? Director->GetSite() : nullptr)
	{
		const astro::Vec3d Place = Site->GetBodyFixedPosition() + Site->GetBodyFixedAxes() * astro::Vec3d(East, North, 0.0);
		const astro::LatLonAlt At = astro::BodyFixedToLatLonAlt(Place, astro::GetBody(Site->GetBody()).meanRadius);
		PsLandOn(PlanetSim::BodyName(Site->GetBody()), static_cast<float>(FMath::RadiansToDegrees(At.latitude)), static_cast<float>(FMath::RadiansToDegrees(At.longitude)), Up);
	}
}

void AVessel::PsAurora(float Activity)
{
	if (Director && Director->GetAurora())
	{
		Director->GetAurora()->ActivityOverride = Activity;
	}
}

void AVessel::PsParking(const FString& BodyName)
{
	if (!Director)
	{
		return;
	}
	for (int32 Index = 0; Index < astro::kBodyCount; ++Index)
	{
		if (BodyName.Equals(PlanetSim::BodyName(static_cast<astro::BodyId>(Index)), ESearchCase::IgnoreCase))
		{
			StopAutopilot();
			Throttle = 0.0f;
			Director->PlaceActiveVesselInParkingOrbitFor(static_cast<astro::BodyId>(Index), 110e3);
			return;
		}
	}
}

void AVessel::PsTurn(float Pitch, float Yaw, float Roll)
{
	StopAutopilot();
	HeldInput = FVector(Yaw, Pitch, Roll).BoundToCube(1.0);
}

void AVessel::PsThrottle(float Value)
{
	StopAutopilot();
	SetThrottle(Value);
}

void AVessel::PsCraft(const FString& Name)
{
	if (Director && !Name.IsEmpty())
	{
		Director->LaunchCraftName = Name;
		Director->RelaunchCraft();
	}
}
