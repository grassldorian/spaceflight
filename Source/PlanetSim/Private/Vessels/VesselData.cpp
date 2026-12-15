#include "Vessels/VesselData.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "PlanetSim.h"
#include "Vessels/CustomEngines.h"

namespace VesselDataPrivate
{
	bool ReadJsonFile(const FString& Path, TSharedPtr<FJsonObject>& OutObject, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, OutObject) || !OutObject.IsValid())
		{
			OutError = FString::Printf(TEXT("%s: invalid JSON (%s)"), *Path, *Reader->GetErrorMessage());
			return false;
		}
		return true;
	}

	astro::Vec3d ReadVec3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const astro::Vec3d& Default = astro::Vec3d())
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || Values->Num() != 3)
		{
			return Default;
		}
		return astro::Vec3d((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
	}

	double ReadNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double Default = 0.0)
	{
		double Value = Default;
		Object->TryGetNumberField(Field, Value);
		return Value;
	}

	bool ReadResourceMap(const TSharedPtr<FJsonObject>& Object, vessel::ResourceAmounts& Out, FString& OutError)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Object->Values)
		{
			const std::optional<vessel::Resource> Resource = vessel::FindResource(TCHAR_TO_UTF8(*Entry.Key));
			if (!Resource)
			{
				OutError = FString::Printf(TEXT("unknown resource '%s'"), *Entry.Key);
				return false;
			}
			Out[static_cast<int>(*Resource)] = Entry.Value->AsNumber();
		}
		return true;
	}

	FString ReadName(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		FString Text;
		Json->TryGetStringField(Field, Text);
		return Text;
	}

	// Calls Read for every object in an array, if it is there.
	void ForEachObject(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Read)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Json->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (Value->TryGetObject(Object))
				{
					Read(*Object);
				}
			}
		}
	}

	vessel::MassLump ReadLump(const TSharedPtr<FJsonObject>& Json)
	{
		return {ReadNumber(Json, TEXT("mass")), ReadVec3(Json, TEXT("position")), ReadVec3(Json, TEXT("size"))};
	}

	// Wings, wheels and jet of a plane (Vessel/Airframe.h); lengths in part space.
	bool ParseAirframe(const TSharedPtr<FJsonObject>& Json, vessel::AirframeModule& Frame, FString& OutError)
	{
		static const TMap<FString, vessel::ControlKind> Kinds = {{TEXT("elevator"), vessel::ControlKind::Elevator}, {TEXT("aileron"), vessel::ControlKind::Aileron},
			{TEXT("flap"), vessel::ControlKind::Flap}, {TEXT("slat"), vessel::ControlKind::Slat}, {TEXT("rudder"), vessel::ControlKind::Rudder}};
		bool bKnown = true;
		ForEachObject(Json, TEXT("wings"), [&](const TSharedPtr<FJsonObject>& Each) {
			vessel::WingModule Wing;
			Wing.name = TCHAR_TO_UTF8(*ReadName(Each, TEXT("name")));
			Wing.root = ReadVec3(Each, TEXT("root"));
			Wing.tip = ReadVec3(Each, TEXT("tip"));
			Wing.rootChord = ReadNumber(Each, TEXT("rootChord"), Wing.rootChord);
			Wing.tipChord = ReadNumber(Each, TEXT("tipChord"), Wing.tipChord);
			Wing.strips = FMath::Clamp(static_cast<int>(ReadNumber(Each, TEXT("strips"), Wing.strips)), 1, 24);
			Each->TryGetBoolField(TEXT("mirrored"), Wing.mirrored);
			Wing.maxLift = ReadNumber(Each, TEXT("maxLift"), Wing.maxLift);
			Wing.friction = ReadNumber(Each, TEXT("friction"), Wing.friction);
			ForEachObject(Each, TEXT("controls"), [&](const TSharedPtr<FJsonObject>& Control) {
				const FString Kind = ReadName(Control, TEXT("kind"));
				const vessel::ControlKind* Found = Kinds.Find(Kind);
				if (!Found)
				{
					OutError = FString::Printf(TEXT("unknown control surface '%s'"), *Kind);
					bKnown = false;
					return;
				}
				vessel::ControlSurface Surface;
				Surface.kind = *Found;
				Surface.from = ReadNumber(Control, TEXT("from"), Surface.from);
				Surface.to = ReadNumber(Control, TEXT("to"), Surface.to);
				Surface.chord = ReadNumber(Control, TEXT("chord"), Surface.chord);
				Surface.up = ReadNumber(Control, TEXT("up"), Surface.up);
				Surface.down = ReadNumber(Control, TEXT("down"), Surface.down);
				Surface.rate = ReadNumber(Control, TEXT("rate"), Surface.rate);
				Surface.rollShare = ReadNumber(Control, TEXT("rollShare"));
				Surface.flapShare = ReadNumber(Control, TEXT("flapShare"));
				Wing.controls.push_back(Surface);
			});
			Frame.wings.push_back(Wing);
		});
		ForEachObject(Json, TEXT("wheels"), [&](const TSharedPtr<FJsonObject>& Each) {
			vessel::WheelModule Wheel;
			Wheel.name = TCHAR_TO_UTF8(*ReadName(Each, TEXT("name")));
			Wheel.contact = ReadVec3(Each, TEXT("contact"));
			Each->TryGetBoolField(TEXT("mirrored"), Wheel.mirrored);
			Wheel.load = ReadNumber(Each, TEXT("load"), Wheel.load);
			Wheel.give = ReadNumber(Each, TEXT("give"), Wheel.give);
			Wheel.travel = ReadNumber(Each, TEXT("travel"), Wheel.travel);
			Wheel.damping = ReadNumber(Each, TEXT("damping"), Wheel.damping);
			Wheel.radius = ReadNumber(Each, TEXT("radius"), Wheel.radius);
			Wheel.steer = ReadNumber(Each, TEXT("steer"));
			Wheel.brake = ReadNumber(Each, TEXT("brake"));
			Wheel.breakSpeed = ReadNumber(Each, TEXT("breakSpeed"), Wheel.breakSpeed);
			Wheel.foldPoint = ReadVec3(Each, TEXT("foldPoint"));
			Wheel.foldAxis = ReadVec3(Each, TEXT("foldAxis"));
			Wheel.foldAngle = ReadNumber(Each, TEXT("foldAngle"));
			Wheel.slide = ReadVec3(Each, TEXT("slide"), Wheel.slide);
			Frame.wheels.push_back(Wheel);
		});
		ForEachObject(Json, TEXT("doors"), [&](const TSharedPtr<FJsonObject>& Each) {
			vessel::GearDoor Door;
			Door.name = TCHAR_TO_UTF8(*ReadName(Each, TEXT("name")));
			Door.point = ReadVec3(Each, TEXT("point"));
			Door.axis = ReadVec3(Each, TEXT("axis"));
			Door.angle = ReadNumber(Each, TEXT("angle"), Door.angle);
			Each->TryGetBoolField(TEXT("mirrored"), Door.mirrored);
			Frame.doors.push_back(Door);
		});
		ForEachObject(Json, TEXT("masses"), [&](const TSharedPtr<FJsonObject>& Each) { Frame.masses.push_back(ReadLump(Each)); });
		const TSharedPtr<FJsonObject>* Fuel = nullptr;
		if (Json->TryGetObjectField(TEXT("fuel"), Fuel))
		{
			Frame.fuel = ReadLump(*Fuel);
		}
		const TSharedPtr<FJsonObject>* Jet = nullptr;
		if (Json->TryGetObjectField(TEXT("jet"), Jet))
		{
			vessel::JetModule Module;
			Module.dryThrust = ReadNumber(*Jet, TEXT("dryThrust"));
			Module.reheatThrust = ReadNumber(*Jet, TEXT("reheatThrust"), Module.dryThrust);
			Module.idle = ReadNumber(*Jet, TEXT("idle"), Module.idle);
			Module.dryUse = ReadNumber(*Jet, TEXT("dryUse"), Module.dryUse);
			Module.reheatUse = ReadNumber(*Jet, TEXT("reheatUse"), Module.reheatUse);
			Module.spoolTime = ReadNumber(*Jet, TEXT("spoolTime"), Module.spoolTime);
			Module.bestRatio = ReadNumber(*Jet, TEXT("bestRatio"), Module.bestRatio);
			Module.point = ReadVec3(*Jet, TEXT("point"));
			Module.nozzleRadius = ReadNumber(*Jet, TEXT("nozzleRadius"), Module.nozzleRadius);
			Frame.jet = Module;
		}
		if (Json->HasField(TEXT("eye")))
		{
			Frame.eye = ReadVec3(Json, TEXT("eye"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Hud = nullptr;
		if (Json->TryGetArrayField(TEXT("hud"), Hud) && Hud->Num() == 4)
		{
			for (const TSharedPtr<FJsonValue>& Corner : *Hud)
			{
				const TArray<TSharedPtr<FJsonValue>>* Xyz = nullptr;
				if (Corner->TryGetArray(Xyz) && Xyz->Num() == 3)
				{
					Frame.hud.emplace_back((*Xyz)[0]->AsNumber(), (*Xyz)[1]->AsNumber(), (*Xyz)[2]->AsNumber());
				}
			}
			if (Frame.hud.size() != 4)
			{
				Frame.hud.clear();
			}
		}
		Frame.dragArea = ReadNumber(Json, TEXT("dragArea"), Frame.dragArea);
		Frame.sideArea = ReadNumber(Json, TEXT("sideArea"), Frame.sideArea);
		Frame.topArea = ReadNumber(Json, TEXT("topArea"), Frame.topArea);
		Frame.pitchVolume = ReadNumber(Json, TEXT("pitchVolume"), Frame.pitchVolume);
		Frame.yawVolume = ReadNumber(Json, TEXT("yawVolume"), Frame.yawVolume);
		Frame.gearDragArea = ReadNumber(Json, TEXT("gearDragArea"), Frame.gearDragArea);
		Frame.brakeDragArea = ReadNumber(Json, TEXT("brakeDragArea"), Frame.brakeDragArea);
		Frame.gearTime = ReadNumber(Json, TEXT("gearTime"), Frame.gearTime);
		Frame.maxLoad = ReadNumber(Json, TEXT("maxLoad"), Frame.maxLoad);
		Frame.minLoad = ReadNumber(Json, TEXT("minLoad"), Frame.minLoad);
		Frame.maxAngle = ReadNumber(Json, TEXT("maxAngle"), Frame.maxAngle);
		Frame.rollRate = ReadNumber(Json, TEXT("rollRate"), Frame.rollRate);
		const TArray<TSharedPtr<FJsonValue>>* Contacts = nullptr;
		if (Json->TryGetArrayField(TEXT("contacts"), Contacts))
		{
			for (const TSharedPtr<FJsonValue>& Contact : *Contacts)
			{
				const TArray<TSharedPtr<FJsonValue>>& At = Contact->AsArray();
				if (At.Num() == 3)
				{
					Frame.contacts.push_back({At[0]->AsNumber(), At[1]->AsNumber(), At[2]->AsNumber()});
				}
			}
		}
		return bKnown;
	}

	bool ParsePart(const TSharedPtr<FJsonObject>& Json, vessel::PartDefinition& Part, FString& OutError)
	{
		Part.id = TCHAR_TO_UTF8(*Json->GetStringField(TEXT("id")));
		Part.name = TCHAR_TO_UTF8(*Json->GetStringField(TEXT("name")));
		Part.category = TCHAR_TO_UTF8(*Json->GetStringField(TEXT("category")));
		FString Description;
		if (Json->TryGetStringField(TEXT("description"), Description))
		{
			Part.description = TCHAR_TO_UTF8(*Description);
		}
		Part.dryMass = ReadNumber(Json, TEXT("dryMass"));
		const astro::Vec3d Color = ReadVec3(Json, TEXT("color"), astro::Vec3d(0.8, 0.8, 0.8));
		Part.color[0] = static_cast<float>(Color.x);
		Part.color[1] = static_cast<float>(Color.y);
		Part.color[2] = static_cast<float>(Color.z);
		FString Finish;
		if (Json->TryGetStringField(TEXT("finish"), Finish))
		{
			Part.finish = TCHAR_TO_UTF8(*Finish.ToLower());
		}

		const TArray<TSharedPtr<FJsonValue>>* Profile = nullptr;
		if (Json->TryGetArrayField(TEXT("profile"), Profile))
		{
			for (const TSharedPtr<FJsonValue>& Point : *Profile)
			{
				const TArray<TSharedPtr<FJsonValue>>& Pair = Point->AsArray();
				if (Pair.Num() == 2)
				{
					Part.profile.push_back({Pair[0]->AsNumber(), Pair[1]->AsNumber()});
				}
			}
		}
		if (Part.profile.size() < 2)
		{
			OutError = FString::Printf(TEXT("part '%hs' needs at least two profile points"), Part.id.c_str());
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (Json->TryGetArrayField(TEXT("nodes"), Nodes))
		{
			for (const TSharedPtr<FJsonValue>& NodeValue : *Nodes)
			{
				const TSharedPtr<FJsonObject> NodeJson = NodeValue->AsObject();
				vessel::AttachNode Node;
				Node.id = TCHAR_TO_UTF8(*NodeJson->GetStringField(TEXT("id")));
				Node.position = ReadVec3(NodeJson, TEXT("position"));
				Node.direction = ReadVec3(NodeJson, TEXT("direction"), astro::Vec3d(0.0, 0.0, 1.0));
				Node.size = ReadNumber(NodeJson, TEXT("size"), 1.0);
				Part.nodes.push_back(Node);
			}
		}

		const TSharedPtr<FJsonObject>* Tank = nullptr;
		if (Json->TryGetObjectField(TEXT("tank"), Tank))
		{
			vessel::TankModule Module;
			if (!ReadResourceMap(*Tank, Module.capacity, OutError))
			{
				return false;
			}
			Part.tank = Module;
		}

		const TSharedPtr<FJsonObject>* Engine = nullptr;
		if (Json->TryGetObjectField(TEXT("engine"), Engine))
		{
			vessel::EngineModule Module;
			Module.thrustVacuum = ReadNumber(*Engine, TEXT("thrustVacuum"));
			Module.ispVacuum = ReadNumber(*Engine, TEXT("ispVacuum"));
			Module.ispSeaLevel = ReadNumber(*Engine, TEXT("ispSeaLevel"), Module.ispVacuum);
			Module.minThrottle = ReadNumber(*Engine, TEXT("minThrottle"));
			Module.gimbalDeg = ReadNumber(*Engine, TEXT("gimbal"));
			(*Engine)->TryGetBoolField(TEXT("throttleable"), Module.throttleable);
			Module.nozzleRadius = ReadNumber(*Engine, TEXT("nozzleRadius"));
			Module.nozzleRing = static_cast<int>(ReadNumber(*Engine, TEXT("nozzleRing")));
			Module.nozzleRingRadius = ReadNumber(*Engine, TEXT("nozzleRingRadius"));
			Module.nozzleTemperature = ReadNumber(*Engine, TEXT("nozzleTemperature"));
			Module.gimbalZ = ReadNumber(*Engine, TEXT("gimbalZ"));
			Module.thrustPoint = ReadVec3(*Engine, TEXT("thrustPoint"), astro::Vec3d(0.0, 0.0, Part.profile.front().z));
			Module.thrustDirection = ReadVec3(*Engine, TEXT("thrustDirection"), astro::Vec3d(0.0, 0.0, 1.0));
			const TSharedPtr<FJsonObject>* Propellants = nullptr;
			if ((*Engine)->TryGetObjectField(TEXT("propellants"), Propellants))
			{
				vessel::ResourceAmounts Fractions{};
				if (!ReadResourceMap(*Propellants, Fractions, OutError))
				{
					return false;
				}
				for (int Index = 0; Index < vessel::kResourceCount; ++Index)
				{
					if (Fractions[Index] > 0.0)
					{
						Module.propellants.push_back({static_cast<vessel::Resource>(Index), Fractions[Index]});
					}
				}
			}
			Part.engine = Module;
		}

		const TSharedPtr<FJsonObject>* Decoupler = nullptr;
		if (Json->TryGetObjectField(TEXT("decoupler"), Decoupler))
		{
			vessel::DecouplerModule Module;
			FString DetachNode;
			if ((*Decoupler)->TryGetStringField(TEXT("detachNode"), DetachNode))
			{
				Module.detachNode = TCHAR_TO_UTF8(*DetachNode);
			}
			Module.ejectionImpulse = ReadNumber(*Decoupler, TEXT("ejectionImpulse"));
			Part.decoupler = Module;
		}

		const TSharedPtr<FJsonObject>* Command = nullptr;
		if (Json->TryGetObjectField(TEXT("command"), Command))
		{
			Part.command = vessel::CommandModule{ReadNumber(*Command, TEXT("reactionTorque"))};
		}

		// Heat and damage (defaults suit metal tanks and engines).
		Part.maxTemperature = ReadNumber(Json, TEXT("maxTemperature"), Part.maxTemperature);
		Part.crashTolerance = ReadNumber(Json, TEXT("crashTolerance"), Part.crashTolerance);
		Part.skinMassPerArea = ReadNumber(Json, TEXT("skinMassPerArea"), Part.skinMassPerArea);
		Part.emissivity = ReadNumber(Json, TEXT("emissivity"), Part.emissivity);
		Part.specificHeat = ReadNumber(Json, TEXT("specificHeat"), Part.specificHeat);

		const TSharedPtr<FJsonObject>* HeatShield = nullptr;
		if (Json->TryGetObjectField(TEXT("heatShield"), HeatShield))
		{
			vessel::HeatShieldModule Module;
			Module.ablationStart = ReadNumber(*HeatShield, TEXT("ablationStart"), Module.ablationStart);
			Module.heatOfAblation = ReadNumber(*HeatShield, TEXT("heatOfAblation"), Module.heatOfAblation);
			Module.ablationConductance = ReadNumber(*HeatShield, TEXT("ablationConductance"), Module.ablationConductance);
			Part.heatShield = Module;
		}

		const TSharedPtr<FJsonObject>* Parachute = nullptr;
		if (Json->TryGetObjectField(TEXT("parachute"), Parachute))
		{
			vessel::ParachuteModule Module;
			Module.diameter = ReadNumber(*Parachute, TEXT("diameter"), Module.diameter);
			Module.dragCoefficient = ReadNumber(*Parachute, TEXT("dragCoefficient"), Module.dragCoefficient);
			Module.deployAltitude = ReadNumber(*Parachute, TEXT("deployAltitude"), Module.deployAltitude);
			Module.maxDeploySpeed = ReadNumber(*Parachute, TEXT("maxDeploySpeed"), Module.maxDeploySpeed);
			Module.deployTime = ReadNumber(*Parachute, TEXT("deployTime"), Module.deployTime);
			Module.maxDynamicPressure = ReadNumber(*Parachute, TEXT("maxDynamicPressure"), Module.maxDynamicPressure);
			Part.parachute = Module;
		}

		const TSharedPtr<FJsonObject>* Leg = nullptr;
		if (Json->TryGetObjectField(TEXT("leg"), Leg))
		{
			vessel::LegModule Module;
			Module.stiffness = ReadNumber(*Leg, TEXT("stiffness"), Module.stiffness);
			Module.damping = ReadNumber(*Leg, TEXT("damping"), Module.damping);
			Module.travel = ReadNumber(*Leg, TEXT("travel"), Module.travel);
			Module.moveTime = ReadNumber(*Leg, TEXT("moveTime"), Module.moveTime);
			Part.leg = Module;
		}

		const TSharedPtr<FJsonObject>* Airframe = nullptr;
		if (Json->TryGetObjectField(TEXT("airframe"), Airframe))
		{
			vessel::AirframeModule Module;
			if (!ParseAirframe(*Airframe, Module, OutError))
			{
				return false;
			}
			Part.airframe = Module;
		}

		// "procedural": {"kind": "tank"|"adapter"|"nose", "diameter": [min, max, default],
		//  "length": [min, max, default], "topDiameter": default, "mixture": {...}, "fill": f,
		//  "dryMassPerVolume": kg/m^3, "dryMassPerArea": kg/m^2}
		const TSharedPtr<FJsonObject>* Procedural = nullptr;
		if (Json->TryGetObjectField(TEXT("procedural"), Procedural))
		{
			vessel::ProceduralShape Shape;
			const FString Kind = (*Procedural)->GetStringField(TEXT("kind"));
			Shape.kind = Kind == TEXT("adapter") ? vessel::ProceduralKind::Adapter
					   : Kind == TEXT("nose")    ? vessel::ProceduralKind::NoseCone
												 : vessel::ProceduralKind::Tank;
			const astro::Vec3d Diameter = ReadVec3(*Procedural, TEXT("diameter"), astro::Vec3d(0.5, 10.0, 3.7));
			const astro::Vec3d Length = ReadVec3(*Procedural, TEXT("length"), astro::Vec3d(0.5, 60.0, 10.0));
			Shape.minDiameter = Diameter.x;
			Shape.maxDiameter = Diameter.y;
			Shape.defaultDiameter = Diameter.z;
			Shape.minLength = Length.x;
			Shape.maxLength = Length.y;
			Shape.defaultLength = Length.z;
			Shape.defaultTopDiameter = ReadNumber(*Procedural, TEXT("topDiameter"), Shape.defaultDiameter);
			Shape.fillFraction = ReadNumber(*Procedural, TEXT("fill"), 0.95);
			Shape.dryMassPerVolume = ReadNumber(*Procedural, TEXT("dryMassPerVolume"));
			Shape.dryMassPerArea = ReadNumber(*Procedural, TEXT("dryMassPerArea"));
			const TSharedPtr<FJsonObject>* Mixture = nullptr;
			if ((*Procedural)->TryGetObjectField(TEXT("mixture"), Mixture) && !ReadResourceMap(*Mixture, Shape.mixture, OutError))
			{
				return false;
			}
			Part.procedural = Shape;
		}
		return true;
	}

	astro::Quatd ReadQuat(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || Values->Num() != 4)
		{
			return astro::Quatd();
		}
		return astro::Quatd((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber(), (*Values)[3]->AsNumber()).Normalized();
	}

	TArray<TSharedPtr<FJsonValue>> NumberArray(std::initializer_list<double> Values)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		for (const double Value : Values)
		{
			Array.Add(MakeShared<FJsonValueNumber>(Value));
		}
		return Array;
	}
}

FString PlanetSim::GetDataDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Data")));
}

bool PlanetSim::LoadPartCatalogFile(const FString& Path, vessel::PartCatalog& Catalog, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!VesselDataPrivate::ReadJsonFile(Path, Root, OutError))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
	if (!Root->TryGetArrayField(TEXT("parts"), Parts))
	{
		OutError = FString::Printf(TEXT("%s: missing \"parts\" array"), *Path);
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Parts)
	{
		vessel::PartDefinition Part;
		if (!VesselDataPrivate::ParsePart(Value->AsObject(), Part, OutError))
		{
			OutError = Path + TEXT(": ") + OutError;
			return false;
		}
		Catalog.Add(MoveTemp(Part));
	}
	return true;
}

bool PlanetSim::LoadCraftFile(const FString& Path, const vessel::PartCatalog& Catalog, vessel::Craft& OutCraft, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!VesselDataPrivate::ReadJsonFile(Path, Root, OutError))
	{
		return false;
	}
	if (!CraftFromJsonObject(Root, Catalog, OutCraft, OutError, false))
	{
		OutError = Path + TEXT(": ") + OutError;
		return false;
	}
	return true;
}

bool PlanetSim::CraftFromJsonObject(const TSharedPtr<FJsonObject>& Root, const vessel::PartCatalog& Catalog, vessel::Craft& OutCraft,
	FString& OutError, bool bWithState)
{
	OutCraft = vessel::Craft();
	if (!Root.IsValid())
	{
		OutError = TEXT("missing craft");
		return false;
	}
	OutCraft.name = TCHAR_TO_UTF8(*Root->GetStringField(TEXT("name")));
	const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
	if (!Root->TryGetArrayField(TEXT("parts"), Parts))
	{
		OutError = TEXT("missing \"parts\" array");
		return false;
	}
	struct FPlacement
	{
		bool bValid = false;
		astro::Vec3d Position;
		astro::Quatd Rotation;
	};
	TArray<FPlacement> Placements;
	for (const TSharedPtr<FJsonValue>& Value : *Parts)
	{
		const TSharedPtr<FJsonObject> Json = Value->AsObject();
		vessel::CraftPart Part;
		Part.id = static_cast<int>(OutCraft.parts.size());
		Part.definition = TCHAR_TO_UTF8(*Json->GetStringField(TEXT("part")));
		Part.parent = static_cast<int>(VesselDataPrivate::ReadNumber(Json, TEXT("parent"), -1.0));
		FString Node;
		if (Json->TryGetStringField(TEXT("parentNode"), Node))
		{
			Part.parentNode = TCHAR_TO_UTF8(*Node);
		}
		if (Json->TryGetStringField(TEXT("node"), Node))
		{
			Part.node = TCHAR_TO_UTF8(*Node);
		}
		Part.stage = static_cast<int>(VesselDataPrivate::ReadNumber(Json, TEXT("stage"), -1.0));
		Json->TryGetBoolField(TEXT("surface"), Part.surfaceAttached);
		Part.attachOffset = VesselDataPrivate::ReadVec3(Json, TEXT("offset"));
		Part.attachRotation = VesselDataPrivate::ReadQuat(Json, TEXT("rotation"));
		Part.symmetryGroup = static_cast<int>(VesselDataPrivate::ReadNumber(Json, TEXT("symmetry"), -1.0));
		Part.diameter = VesselDataPrivate::ReadNumber(Json, TEXT("diameter"));
		Part.length = VesselDataPrivate::ReadNumber(Json, TEXT("length"));
		Part.topDiameter = VesselDataPrivate::ReadNumber(Json, TEXT("topDiameter"));
		FPlacement Placement;
		if (bWithState)
		{
			Part.id = static_cast<int>(VesselDataPrivate::ReadNumber(Json, TEXT("id"), Part.id));
			Json->TryGetBoolField(TEXT("activated"), Part.activated);
			Json->TryGetBoolField(TEXT("flamedOut"), Part.flamedOut);
			Json->TryGetBoolField(TEXT("chuteCut"), Part.chuteCut);
			Part.skinTemperature = VesselDataPrivate::ReadNumber(Json, TEXT("skinTemperature"));
			Part.temperature = VesselDataPrivate::ReadNumber(Json, TEXT("temperature"));
			Part.chuteDeploy = VesselDataPrivate::ReadNumber(Json, TEXT("chuteDeploy"));
			Json->TryGetBoolField(TEXT("legDown"), Part.legDown);
			Part.legDeploy = VesselDataPrivate::ReadNumber(Json, TEXT("legDeploy"), 1.0);
			FString ShroudNode;
			if (Json->TryGetStringField(TEXT("shroudNode"), ShroudNode))
			{
				Part.shroudNode = TCHAR_TO_UTF8(*ShroudNode);
				Part.shroudLength = VesselDataPrivate::ReadNumber(Json, TEXT("shroudLength"));
				Part.shroudRadius = VesselDataPrivate::ReadNumber(Json, TEXT("shroudRadius"));
				Part.shroudTopRadius = VesselDataPrivate::ReadNumber(Json, TEXT("shroudTopRadius"));
			}
			const TSharedPtr<FJsonObject>* Resources = nullptr;
			if (Json->TryGetObjectField(TEXT("resources"), Resources) && !VesselDataPrivate::ReadResourceMap(*Resources, Part.resources, OutError))
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (Json->TryGetArrayField(TEXT("pos"), Values) && Values->Num() == 3)
			{
				Placement.bValid = true;
				Placement.Position = VesselDataPrivate::ReadVec3(Json, TEXT("pos"));
				Placement.Rotation = VesselDataPrivate::ReadQuat(Json, TEXT("rot"));
			}
		}
		OutCraft.parts.push_back(Part);
		Placements.Add(Placement);
	}
	std::string Error;
	if (!vessel::ResolveAttachments(OutCraft, Catalog, &Error))
	{
		OutError = UTF8_TO_TCHAR(Error.c_str());
		return false;
	}
	if (!bWithState)
	{
		vessel::FillTanks(OutCraft, Catalog);
		return true;
	}
	// Pieces split off a craft keep their original placement, which the attachment
	// rules alone may not reproduce (the root of a piece needn't sit at the origin).
	for (int32 Index = 0; Index < Placements.Num(); ++Index)
	{
		if (Placements[Index].bValid)
		{
			OutCraft.parts[Index].position = Placements[Index].Position;
			OutCraft.parts[Index].rotation = Placements[Index].Rotation;
		}
	}
	return true;
}

TSharedRef<FJsonObject> PlanetSim::CraftToJsonObject(const vessel::Craft& Craft, bool bWithState)
{
	using namespace VesselDataPrivate;
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("name"), UTF8_TO_TCHAR(Craft.name.c_str()));
	Root->SetNumberField(TEXT("version"), 1);
	TArray<TSharedPtr<FJsonValue>> Parts;
	for (const vessel::CraftPart& Part : Craft.parts)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("part"), UTF8_TO_TCHAR(Part.definition.c_str()));
		if (Part.parent >= 0)
		{
			Json->SetNumberField(TEXT("parent"), Part.parent);
			if (Part.surfaceAttached)
			{
				Json->SetBoolField(TEXT("surface"), true);
				Json->SetArrayField(TEXT("offset"), NumberArray({Part.attachOffset.x, Part.attachOffset.y, Part.attachOffset.z}));
			}
			else
			{
				Json->SetStringField(TEXT("parentNode"), UTF8_TO_TCHAR(Part.parentNode.c_str()));
			}
			if (!Part.node.empty())
			{
				Json->SetStringField(TEXT("node"), UTF8_TO_TCHAR(Part.node.c_str()));
			}
		}
		const astro::Quatd& Q = Part.attachRotation;
		if (FMath::Abs(Q.w - 1.0) > 1e-12)
		{
			Json->SetArrayField(TEXT("rotation"), NumberArray({Q.w, Q.x, Q.y, Q.z}));
		}
		if (Part.stage >= 0)
		{
			Json->SetNumberField(TEXT("stage"), Part.stage);
		}
		if (Part.symmetryGroup >= 0)
		{
			Json->SetNumberField(TEXT("symmetry"), Part.symmetryGroup);
		}
		if (Part.diameter > 0.0)
		{
			Json->SetNumberField(TEXT("diameter"), Part.diameter);
		}
		if (Part.length > 0.0)
		{
			Json->SetNumberField(TEXT("length"), Part.length);
		}
		if (Part.topDiameter > 0.0)
		{
			Json->SetNumberField(TEXT("topDiameter"), Part.topDiameter);
		}
		if (bWithState)
		{
			Json->SetNumberField(TEXT("id"), Part.id);
			if (Part.activated)
			{
				Json->SetBoolField(TEXT("activated"), true);
			}
			if (Part.flamedOut)
			{
				Json->SetBoolField(TEXT("flamedOut"), true);
			}
			if (Part.chuteCut)
			{
				Json->SetBoolField(TEXT("chuteCut"), true);
			}
			if (Part.chuteDeploy > 0.0)
			{
				Json->SetNumberField(TEXT("chuteDeploy"), Part.chuteDeploy);
			}
			if (!Part.legDown || Part.legDeploy < 1.0)
			{
				Json->SetBoolField(TEXT("legDown"), Part.legDown);
				Json->SetNumberField(TEXT("legDeploy"), Part.legDeploy);
			}
			if (Part.shroudLength > 0.0)
			{
				Json->SetStringField(TEXT("shroudNode"), UTF8_TO_TCHAR(Part.shroudNode.c_str()));
				Json->SetNumberField(TEXT("shroudLength"), Part.shroudLength);
				Json->SetNumberField(TEXT("shroudRadius"), Part.shroudRadius);
				Json->SetNumberField(TEXT("shroudTopRadius"), Part.shroudTopRadius);
			}
			Json->SetNumberField(TEXT("skinTemperature"), Part.skinTemperature);
			Json->SetNumberField(TEXT("temperature"), Part.temperature);
			const TSharedRef<FJsonObject> Resources = MakeShared<FJsonObject>();
			for (int32 Resource = 0; Resource < vessel::kResourceCount; ++Resource)
			{
				if (Part.resources[Resource] > 0.0)
				{
					Resources->SetNumberField(UTF8_TO_TCHAR(vessel::GetResource(static_cast<vessel::Resource>(Resource)).id), Part.resources[Resource]);
				}
			}
			if (Resources->Values.Num() > 0)
			{
				Json->SetObjectField(TEXT("resources"), Resources);
			}
			Json->SetArrayField(TEXT("pos"), NumberArray({Part.position.x, Part.position.y, Part.position.z}));
			Json->SetArrayField(TEXT("rot"), NumberArray({Part.rotation.w, Part.rotation.x, Part.rotation.y, Part.rotation.z}));
		}
		Parts.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("parts"), Parts);
	return Root;
}

FString PlanetSim::CraftToJson(const vessel::Craft& Craft)
{
	FString Text;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(CraftToJsonObject(Craft, false), Writer);
	return Text;
}

bool PlanetSim::SaveCraftFile(const FString& Path, const vessel::Craft& Craft, FString& OutError)
{
	if (!FFileHelper::SaveStringToFile(CraftToJson(Craft), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("cannot write %s"), *Path);
		return false;
	}
	return true;
}

FString PlanetSim::GetCraftPath(const FString& Name)
{
	return FPaths::Combine(GetDataDirectory(), TEXT("Crafts"), Name + TEXT(".craft.json"));
}

TArray<FString> PlanetSim::ListSavedCrafts()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(GetDataDirectory(), TEXT("Crafts"), TEXT("*.craft.json")), true, false);
	TArray<FString> Names;
	for (const FString& File : Files)
	{
		Names.Add(File.LeftChop(FString(TEXT(".craft.json")).Len()));
	}
	Names.Sort();
	return Names;
}

void UPartCatalogSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TArray<FString> Files;
	const FString PartsDir = FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"));
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(PartsDir, TEXT("*.json")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		FString Error;
		if (!PlanetSim::LoadPartCatalogFile(FPaths::Combine(PartsDir, File), Catalog, Error))
		{
			UE_LOG(LogPlanetSim, Error, TEXT("Part catalog: %s"), *Error);
		}
	}
	const TArray<rocket::EngineDesign> Engines = PlanetSim::LoadEngineDesigns();
	for (const rocket::EngineDesign& Design : Engines)
	{
		SetEngine(Design);
	}
	UE_LOG(LogPlanetSim, Log, TEXT("Part catalog: %d parts from %d files, %d of them from the Engine Lab"), static_cast<int32>(Catalog.Parts().size()), Files.Num(),
		Engines.Num());
}

void UPartCatalogSubsystem::SetEngine(const rocket::EngineDesign& Design)
{
	const PlanetSim::FCustomEngine& Engine = PlanetSim::RegisterEngine(Design);
	if (!Engine.Performance.HasImpossible())
	{
		Catalog.Set(rocket::MakePart(Engine.Design, Engine.Performance));
	}
}

bool UPartCatalogSubsystem::LoadCraft(const FString& Name, vessel::Craft& OutCraft, FString& OutError) const
{
	return PlanetSim::LoadCraftFile(PlanetSim::GetCraftPath(Name), Catalog, OutCraft, OutError);
}
