// Saving and loading the flight: universal time, every vessel (craft with its
// part state, orbit state, attitude, controls and maneuver nodes), the active
// vessel and the target. Files are JSON in Saved/Saves/<name>.json.
#include "Universe/UniverseDirector.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "Flight/SavedFlights.h"
#include "PlanetSim.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselData.h"

namespace UniverseDirectorSavePrivate
{
	constexpr int32 SaveVersion = 1;

	TArray<TSharedPtr<FJsonValue>> Numbers(std::initializer_list<double> Values)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		for (const double Value : Values)
		{
			Array.Add(MakeShared<FJsonValueNumber>(Value));
		}
		return Array;
	}

	bool ReadNumbers(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, int32 Count, double* Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || Values->Num() != Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out[Index] = (*Values)[Index]->AsNumber();
		}
		return true;
	}

	bool BodyFromName(const FString& Name, astro::BodyId& OutBody)
	{
		for (int32 Index = 0; Index < astro::kBodyCount; ++Index)
		{
			const astro::BodyId Body = static_cast<astro::BodyId>(Index);
			if (Name.Equals(PlanetSim::BodyName(Body), ESearchCase::IgnoreCase))
			{
				OutBody = Body;
				return true;
			}
		}
		return false;
	}

	struct FSavedVessel
	{
		vessel::Craft Craft;
		astro::BodyId Body = astro::BodyId::Earth;
		astro::StateVector State;
		astro::Quatd Attitude;
		float Throttle = 0.0f;
		bool bSas = true;
		int32 SasMode = 0;
		TArray<astro::ManeuverNode> Nodes;
		TOptional<FVesselAirplane::FSaved> Plane;
	};
}

namespace UniverseSavePrivate
{
	FString& Folder()
	{
		static FString Path;
		return Path;
	}
}

FString AUniverseDirector::GetSavePath(const FString& Name)
{
	const FString& Folder = UniverseSavePrivate::Folder();
	return FPaths::Combine(Folder.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves")) : Folder, Name + TEXT(".json"));
}

void AUniverseDirector::SetSaveDirectory(const FString& Directory)
{
	UniverseSavePrivate::Folder() = Directory;
}

bool AUniverseDirector::SaveGame(const FString& Name)
{
	using namespace UniverseDirectorSavePrivate;
	const double Ut = GetUniversalTime();
	const TSharedRef<FJsonObject> SaveRoot = MakeShared<FJsonObject>();
	SaveRoot->SetNumberField(TEXT("version"), SaveVersion);
	SaveRoot->SetNumberField(TEXT("ut"), Ut);
	SaveRoot->SetStringField(TEXT("launchCraft"), LaunchCraftName);
	SaveRoot->SetStringField(TEXT("situation"), PlanetSimSaves::DescribeSituation(*this));
	SaveRoot->SetNumberField(TEXT("active"), Vessels.IndexOfByKey(ActiveVesselActor));
	SaveRoot->SetNumberField(TEXT("navMode"), static_cast<int32>(NavSpeedMode));
	if (Target.bValid)
	{
		const TSharedRef<FJsonObject> TargetJson = MakeShared<FJsonObject>();
		if (Target.bIsBody)
		{
			TargetJson->SetStringField(TEXT("body"), PlanetSim::BodyName(Target.Body));
		}
		else
		{
			TargetJson->SetNumberField(TEXT("vessel"), Vessels.IndexOfByKey(Target.Vessel.Get()));
		}
		SaveRoot->SetObjectField(TEXT("target"), TargetJson);
	}

	TArray<TSharedPtr<FJsonValue>> VesselArray;
	for (const AVessel* Vessel : Vessels)
	{
		if (!Vessel)
		{
			continue;
		}
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetObjectField(TEXT("craft"), PlanetSim::CraftToJsonObject(Vessel->GetModel().GetCraft(), true));
		const astro::StateVector State = GetVesselState(Vessel);
		Json->SetStringField(TEXT("body"), PlanetSim::BodyName(GetVesselBody(Vessel)));
		Json->SetArrayField(TEXT("position"), Numbers({State.position.x, State.position.y, State.position.z}));
		Json->SetArrayField(TEXT("velocity"), Numbers({State.velocity.x, State.velocity.y, State.velocity.z}));
		const astro::Quatd Attitude = Vessel->Rails.bPacked
			? Vessel->Rails.AttitudeBci
			: astro::Quatd::FromMatrix(Frame.Axes(Ut) * PlanetSim::ToAstro(Vessel->GetHull()->GetComponentQuat()).ToMatrix());
		Json->SetArrayField(TEXT("attitude"), Numbers({Attitude.w, Attitude.x, Attitude.y, Attitude.z}));
		Json->SetNumberField(TEXT("throttle"), Vessel->GetThrottle());
		Json->SetBoolField(TEXT("sas"), Vessel->IsSasEnabled());
		Json->SetNumberField(TEXT("sasMode"), static_cast<int32>(Vessel->GetSasMode()));
		if (const FVesselAirplane* Plane = Vessel->GetAirplane())
		{
			const FVesselAirplane::FSaved Now = Plane->Save();
			const TSharedRef<FJsonObject> PlaneJson = MakeShared<FJsonObject>();
			PlaneJson->SetNumberField(TEXT("flaps"), Now.Flaps);
			PlaneJson->SetBoolField(TEXT("airBrake"), Now.bAirBrake);
			PlaneJson->SetBoolField(TEXT("parkingBrake"), Now.bParkingBrake);
			PlaneJson->SetBoolField(TEXT("gearBroken"), Now.bGearBroken);
			PlaneJson->SetNumberField(TEXT("flap"), Now.Flap);
			PlaneJson->SetNumberField(TEXT("spool"), Now.Spool);
			PlaneJson->SetNumberField(TEXT("reheat"), Now.Reheat);
			Json->SetObjectField(TEXT("plane"), PlaneJson);
		}
		TArray<TSharedPtr<FJsonValue>> NodeArray;
		for (const astro::ManeuverNode& Node : Vessel->GetManeuverNodes())
		{
			const TSharedRef<FJsonObject> NodeJson = MakeShared<FJsonObject>();
			NodeJson->SetNumberField(TEXT("ut"), Node.ut);
			NodeJson->SetArrayField(TEXT("dv"), Numbers({Node.deltaV.x, Node.deltaV.y, Node.deltaV.z}));
			NodeArray.Add(MakeShared<FJsonValueObject>(NodeJson));
		}
		Json->SetArrayField(TEXT("nodes"), NodeArray);
		VesselArray.Add(MakeShared<FJsonValueObject>(Json));
	}
	SaveRoot->SetArrayField(TEXT("vessels"), VesselArray);

	FString Text;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(SaveRoot, Writer);
	const FString Path = GetSavePath(Name);
	if (!FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		StatusMessage = FString::Printf(TEXT("Could not write %s."), *Path);
		return false;
	}
	StatusMessage = FString::Printf(TEXT("Saved '%s'."), *Name);
	UE_LOG(LogPlanetSim, Log, TEXT("Saved %s"), *Path);
	return true;
}

bool AUniverseDirector::LoadGame(const FString& Name)
{
	using namespace UniverseDirectorSavePrivate;
	UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	const UPartCatalogSubsystem* Parts = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>() : nullptr;
	if (!Universe || !Parts)
	{
		return false;
	}

	// Parse everything before touching the current flight.
	const FString Path = GetSavePath(Name);
	FString Text;
	TSharedPtr<FJsonObject> SaveRoot;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), SaveRoot) || !SaveRoot.IsValid())
	{
		StatusMessage = FString::Printf(TEXT("No save named '%s'."), *Name);
		return false;
	}
	double Ut = 0.0;
	const TArray<TSharedPtr<FJsonValue>>* VesselArray = nullptr;
	if (!SaveRoot->TryGetNumberField(TEXT("ut"), Ut) || !SaveRoot->TryGetArrayField(TEXT("vessels"), VesselArray) || VesselArray->Num() == 0)
	{
		StatusMessage = FString::Printf(TEXT("Save '%s' is incomplete."), *Name);
		return false;
	}
	TArray<FSavedVessel> Saved;
	for (const TSharedPtr<FJsonValue>& Value : *VesselArray)
	{
		const TSharedPtr<FJsonObject> Json = Value->AsObject();
		FSavedVessel Entry;
		FString Error;
		const TSharedPtr<FJsonObject>* CraftJson = nullptr;
		double Position[3], Velocity[3], Attitude[4];
		if (!Json.IsValid() || !Json->TryGetObjectField(TEXT("craft"), CraftJson) ||
			!PlanetSim::CraftFromJsonObject(*CraftJson, Parts->GetCatalog(), Entry.Craft, Error, true) ||
			!BodyFromName(Json->GetStringField(TEXT("body")), Entry.Body) || !ReadNumbers(Json, TEXT("position"), 3, Position) ||
			!ReadNumbers(Json, TEXT("velocity"), 3, Velocity) || !ReadNumbers(Json, TEXT("attitude"), 4, Attitude))
		{
			StatusMessage = FString::Printf(TEXT("Save '%s' has a broken vessel%s%s."), *Name, Error.IsEmpty() ? TEXT("") : TEXT(": "), *Error);
			return false;
		}
		Entry.State = {astro::Vec3d(Position[0], Position[1], Position[2]), astro::Vec3d(Velocity[0], Velocity[1], Velocity[2])};
		Entry.Attitude = astro::Quatd(Attitude[0], Attitude[1], Attitude[2], Attitude[3]).Normalized();
		double Number = 0.0;
		Entry.Throttle = Json->TryGetNumberField(TEXT("throttle"), Number) ? static_cast<float>(Number) : 0.0f;
		Json->TryGetBoolField(TEXT("sas"), Entry.bSas);
		Entry.SasMode = Json->TryGetNumberField(TEXT("sasMode"), Number) ? static_cast<int32>(Number) : 0;
		const TSharedPtr<FJsonObject>* PlaneJson = nullptr;
		if (Json->TryGetObjectField(TEXT("plane"), PlaneJson))
		{
			FVesselAirplane::FSaved& Plane = Entry.Plane.Emplace();
			(*PlaneJson)->TryGetNumberField(TEXT("flaps"), Plane.Flaps);
			(*PlaneJson)->TryGetBoolField(TEXT("airBrake"), Plane.bAirBrake);
			(*PlaneJson)->TryGetBoolField(TEXT("parkingBrake"), Plane.bParkingBrake);
			(*PlaneJson)->TryGetBoolField(TEXT("gearBroken"), Plane.bGearBroken);
			(*PlaneJson)->TryGetNumberField(TEXT("flap"), Plane.Flap);
			(*PlaneJson)->TryGetNumberField(TEXT("spool"), Plane.Spool);
			(*PlaneJson)->TryGetNumberField(TEXT("reheat"), Plane.Reheat);
		}
		const TArray<TSharedPtr<FJsonValue>>* NodeArray = nullptr;
		if (Json->TryGetArrayField(TEXT("nodes"), NodeArray))
		{
			for (const TSharedPtr<FJsonValue>& NodeValue : *NodeArray)
			{
				const TSharedPtr<FJsonObject> NodeJson = NodeValue->AsObject();
				double DeltaV[3];
				if (NodeJson.IsValid() && NodeJson->TryGetNumberField(TEXT("ut"), Number) && ReadNumbers(NodeJson, TEXT("dv"), 3, DeltaV))
				{
					Entry.Nodes.Add({Number, astro::Vec3d(DeltaV[0], DeltaV[1], DeltaV[2])});
				}
			}
		}
		Saved.Add(MoveTemp(Entry));
	}
	int32 ActiveIndex = static_cast<int32>(SaveRoot->GetNumberField(TEXT("active")));
	if (!Saved.IsValidIndex(ActiveIndex))
	{
		ActiveIndex = 0;
	}

	// Clear the current flight.
	RequestWarpIndex(0);
	ExitRails();
	for (AVessel* Vessel : TArray<TObjectPtr<AVessel>>(Vessels))
	{
		DestroyVessel(Vessel);
	}
	ActiveVesselActor = nullptr;
	bCrashed = false;
	WarpTargetUt = -1.0;
	Target = FNavTarget();
	Universe->SetUniversalTime(Ut);

	// Every vessel starts on rails; switching to the active one builds the frame around it.
	TArray<AVessel*> Spawned;
	for (FSavedVessel& Entry : Saved)
	{
		AVessel* Vessel = SpawnPackedVessel(Parts->GetCatalog(), MoveTemp(Entry.Craft), Entry.Body, Entry.State, Entry.Attitude);
		if (Vessel)
		{
			Vessel->SetThrottle(Entry.Throttle);
			Vessel->SetSasEnabled(Entry.bSas);
			if (Entry.Plane && Vessel->GetAirplane())
			{
				Vessel->GetAirplane()->Restore(*Entry.Plane);
			}
			if (Entry.bSas && Entry.SasMode > 0 && Entry.SasMode < static_cast<int32>(ESasMode::Count))
			{
				Vessel->SetSasMode(static_cast<ESasMode>(Entry.SasMode));
			}
			for (const astro::ManeuverNode& Node : Entry.Nodes)
			{
				Vessel->AddManeuverNode(Node);
			}
		}
		Spawned.Add(Vessel);
	}
	AVessel* Active = Spawned.IsValidIndex(ActiveIndex) && Spawned[ActiveIndex] ? Spawned[ActiveIndex] : nullptr;
	for (int32 Index = 0; !Active && Index < Spawned.Num(); ++Index)
	{
		Active = Spawned[Index];
	}
	if (!Active)
	{
		StatusMessage = FString::Printf(TEXT("Save '%s' could not be loaded."), *Name);
		return false;
	}
	SwitchToVessel(Active);

	FString LaunchCraft;
	if (SaveRoot->TryGetStringField(TEXT("launchCraft"), LaunchCraft) && !LaunchCraft.IsEmpty())
	{
		LaunchCraftName = LaunchCraft;
	}
	double NavMode = 0.0;
	if (SaveRoot->TryGetNumberField(TEXT("navMode"), NavMode))
	{
		NavSpeedMode = static_cast<ENavSpeedMode>(FMath::Clamp(static_cast<int32>(NavMode), 0, static_cast<int32>(ENavSpeedMode::Target)));
	}
	const TSharedPtr<FJsonObject>* TargetJson = nullptr;
	if (SaveRoot->TryGetObjectField(TEXT("target"), TargetJson))
	{
		FString BodyName;
		double VesselIndex = -1.0;
		astro::BodyId Body;
		if ((*TargetJson)->TryGetStringField(TEXT("body"), BodyName) && BodyFromName(BodyName, Body))
		{
			SetTargetBody(Body);
		}
		else if ((*TargetJson)->TryGetNumberField(TEXT("vessel"), VesselIndex) && Spawned.IsValidIndex(static_cast<int32>(VesselIndex)))
		{
			SetTargetVessel(Spawned[static_cast<int32>(VesselIndex)]);
		}
	}
	InvalidateTrajectory();
	StatusMessage = FString::Printf(TEXT("Loaded '%s'."), *Name);
	UE_LOG(LogPlanetSim, Log, TEXT("Loaded %s"), *Path);
	return true;
}

AVessel* AUniverseDirector::SpawnPackedVessel(const vessel::PartCatalog& Catalog, vessel::Craft Craft, astro::BodyId Body,
	const astro::StateVector& State, const astro::Quatd& AttitudeBci)
{
	// Spawn far from anything that collides, then take it straight off physics.
	const FTransform Parking(FQuat::Identity, FVector(0.0, 0.0, 1.0e9));
	AVessel* Vessel = SpawnVesselFromCraft(Catalog, MoveTemp(Craft), Parking);
	if (!Vessel)
	{
		return nullptr;
	}
	const double Ut = GetUniversalTime();
	Vessel->Rails.bPacked = true;
	Vessel->Rails.Body = Body;
	Vessel->Rails.Orbit = astro::Orbit::FromStateVector(State, astro::GetBody(Body).mu, Ut);
	Vessel->Rails.AttitudeBci = AttitudeBci;
	UPrimitiveComponent* Hull = Vessel->GetHull();
	Hull->SetSimulatePhysics(false);
	Vessel->SetActorHiddenInGame(true);
	Vessel->SetActorEnableCollision(false);
	UnregisterPhysicsBody(Hull);
	return Vessel;
}
