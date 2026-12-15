#include "Planets/SiteActor.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "Astro/ReferenceFrame.h"
#include "PlanetSim.h"
#include "Planets/LaunchPadActor.h"
#include "Planets/Runway.h"
#include "Universe/AstroConversions.h"
#include "Vessel/VesselModel.h"

namespace SitePrivate
{
	constexpr double TowerHalf = 5.0;       // half the service tower's width
	constexpr double HoldDownReach = 1.2;   // from a hold-down arm's hinge to its tip
	constexpr double DelugeSquare = 6.6;    // half the square its nozzles stand on
	constexpr double RetractSeconds = 5.0;  // the arms' way back
	constexpr double LampGlow = 40.0, WindowGlow = 0.35, BeaconGlow = 60.0;
	constexpr double FloodCandelas = 90000.0, StandCandelas = 12000.0, FacadeCandelas = 60000.0, TowerCandelas = 900.0;

	// Things too small to see from further off aren't drawn (m).
	double CullDistance(const FString& Model)
	{
		static const TMap<FString, double> Distances = {{TEXT("Fence"), 2500.0}, {TEXT("StreetLamp"), 3500.0}, {TEXT("PipeRack"), 5000.0},
			{TEXT("HoldDown"), 1200.0}, {TEXT("HoldDownBase"), 1200.0}, {TEXT("PadFurniture"), 5000.0}, {TEXT("Wires"), 5000.0},
			{TEXT("Palmetto"), 900.0}, {TEXT("ScrubOak"), 1800.0}, {TEXT("CabbagePalm"), 3500.0}, {TEXT("SlashPine"), 4500.0}, {TEXT("UmbilicalEnd"), 4000.0}, {TEXT("Floodlights"), 8000.0}, {TEXT("FuelTank"), 10000.0}};
		const double* Distance = Distances.Find(Model);
		return Distance ? *Distance : 0.0;
	}

	FVector2D ReadPoint(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double* OutZ = nullptr)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || Values->Num() < 2)
		{
			return FVector2D::ZeroVector;
		}
		if (OutZ && Values->Num() > 2)
		{
			*OutZ = (*Values)[2]->AsNumber();
		}
		return FVector2D((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber());
	}
}

namespace SitePrivate
{
	bool IsOnRunway(const TSharedPtr<FJsonObject>& Item)
	{
		FString On;
		return Item->TryGetStringField(TEXT("on"), On) && On == TEXT("runway");
	}
}

bool FSiteLayout::Parse(const FString& Json, FSiteLayout& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		Error = FString::Printf(TEXT("invalid JSON (%s)"), *Reader->GetErrorMessage());
		return false;
	}
	Out = FSiteLayout();
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!Object->TryGetArrayField(TEXT("models"), List) || List->IsEmpty())
	{
		Error = TEXT("no models");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const TSharedPtr<FJsonObject> Item = Value->AsObject();
		FSitePiece Piece;
		if (!Item.IsValid() || !Item->TryGetStringField(TEXT("model"), Piece.Model))
		{
			Error = TEXT("a model without a name");
			return false;
		}
		double Z = 0.0;
		const FVector2D At = SitePrivate::ReadPoint(Item, TEXT("at"), &Z);
		Piece.Place = FVector(At, Z);
		Item->TryGetNumberField(TEXT("yaw"), Piece.Yaw);
		Piece.bOnRunway = SitePrivate::IsOnRunway(Item);
		Out.Pieces.Add(Piece);
	}
	if (Object->TryGetArrayField(TEXT("rows"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> Item = Value->AsObject();
			FSitePiece Piece;
			double Spacing = 0.0;
			if (!Item.IsValid() || !Item->TryGetStringField(TEXT("model"), Piece.Model) || !Item->TryGetNumberField(TEXT("spacing"), Spacing) || Spacing < 0.5)
			{
				Error = TEXT("a row without a model or a spacing");
				return false;
			}
			const FVector2D From = SitePrivate::ReadPoint(Item, TEXT("from"));
			const FVector2D Way = SitePrivate::ReadPoint(Item, TEXT("to")) - From;
			const double Length = Way.Size();
			Piece.Yaw = FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X));
			Item->TryGetNumberField(TEXT("yaw"), Piece.Yaw);
			Piece.bOnRunway = SitePrivate::IsOnRunway(Item);
			for (int32 Index = 0; Index < FMath::FloorToInt32(Length / Spacing + 1e-6); ++Index)
			{
				Piece.Place = FVector(From + Way * (Index * Spacing / Length), 0.0);
				Out.Pieces.Add(Piece);
			}
		}
	}
	const TSharedPtr<FJsonObject>* Part = nullptr;
	if (Object->TryGetObjectField(TEXT("tower"), Part))
	{
		double Z = Out.Tower.Z;
		const FVector2D At = SitePrivate::ReadPoint(*Part, TEXT("at"), &Z);
		Out.Tower = FVector(At, Z);
		(*Part)->TryGetNumberField(TEXT("storey"), Out.Storey);
		(*Part)->TryGetNumberField(TEXT("clearance"), Out.TowerClearance);
		(*Part)->TryGetNumberField(TEXT("armLength"), Out.ArmLength);
	}
	if (Object->TryGetObjectField(TEXT("ground"), Part))
	{
		Out.GroundCentre = SitePrivate::ReadPoint(*Part, TEXT("centre"));
		(*Part)->TryGetNumberField(TEXT("size"), Out.GroundSize);
	}
	if (Object->TryGetObjectField(TEXT("trench"), Part))
	{
		(*Part)->TryGetNumberField(TEXT("end"), Out.TrenchEnd);
		(*Part)->TryGetNumberField(TEXT("floor"), Out.TrenchFloor);
	}
	if (Object->TryGetObjectField(TEXT("holdDowns"), Part))
	{
		(*Part)->TryGetNumberField(TEXT("count"), Out.HoldDowns);
	}
	return true;
}

bool FSiteLayout::Load(const FString& Name, FSiteLayout& Out, FString& Error)
{
	const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Sites"), Name + TEXT(".json"));
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		Error = FString::Printf(TEXT("cannot read %s"), *Path);
		return false;
	}
	if (!Parse(Text, Out, Error))
	{
		return false;
	}
	// Plants (Tools/Content/make_site_ground.py): a list of [east, north, yaw, scale] for each model.
	TSharedPtr<FJsonObject> Object;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Sites"), Name + TEXT("_plants.json"))) &&
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object) && Object.IsValid())
	{
		for (const auto& Pair : Object->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* Places = nullptr;
			if (!Pair.Value->TryGetArray(Places))
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Places)
			{
				const TArray<TSharedPtr<FJsonValue>>& Numbers = Value->AsArray();
				if (Numbers.Num() == 4)
				{
					FSitePiece& Plant = Out.Plants.AddDefaulted_GetRef();
					Plant.Model = FString(Pair.Key);
					Plant.Place = FVector(Numbers[0]->AsNumber(), Numbers[1]->AsNumber(), 0.0);
					Plant.Yaw = Numbers[2]->AsNumber();
					Plant.Scale = Numbers[3]->AsNumber();
				}
			}
		}
	}
	return true;
}

ASiteActor::ASiteActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
}

FTransform ASiteActor::PieceTransform(const FVector& Place, double YawDegrees, double PitchDegrees)
{
	return FTransform(FRotator(PitchDegrees, -YawDegrees, 0.0), PlanetSim::ToUnreal(astro::Vec3d(Place.X, Place.Y, Place.Z)));
}

bool ASiteActor::FindPiece(const FString& Model, FTransform& OutWorld) const
{
	const TObjectPtr<UInstancedStaticMeshComponent>* Found = Fixed.Find(Model);
	return Found && *Found && (*Found)->GetInstanceTransform(0, OutWorld, true);
}

UStaticMesh* ASiteActor::FindModel(const FString& Model) const
{
	const FString Path = FString::Printf(TEXT("/Game/PlanetSim/Site/SM_Site_%s.SM_Site_%s"), *Model, *Model);
	return LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
}

UInstancedStaticMeshComponent* ASiteActor::NewInstances(UStaticMesh* Mesh, const FString& Model)
{
	// Thousands of plants: these pick their detail level bush by bush.
	const bool bPlant = Layout.Plants.ContainsByPredicate([&Model](const FSitePiece& Plant) { return Plant.Model == Model; });
	UInstancedStaticMeshComponent* Component = bPlant ? NewObject<UHierarchicalInstancedStaticMeshComponent>(this) : NewObject<UInstancedStaticMeshComponent>(this);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->SetStaticMesh(Mesh);
	if (const double Distance = SitePrivate::CullDistance(Model); Distance > 0.0)
	{
		Component->SetCullDistances(static_cast<int32>(0.9 * Distance * PlanetSim::UnrealUnitsPerMeter), static_cast<int32>(Distance * PlanetSim::UnrealUnitsPerMeter));
	}
	Component->SetupAttachment(Root);
	Component->RegisterComponent();
	for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
	{
		const UMaterialInterface* Look = Component->GetMaterial(Slot);
		const FString Name = Look ? Look->GetName() : FString();
		TArray<TObjectPtr<UMaterialInstanceDynamic>>* Kind = Name == TEXT("MI_Site_Lamp") ? &Lamps : Name == TEXT("MI_Site_Beacon") ? &Beacons
			: Name == TEXT("MI_Site_Windows") ? &Windows : nullptr;
		if (Kind)
		{
			Kind->Add(Component->CreateDynamicMaterialInstance(Slot));
		}
	}
	NightLevel = BeaconLevel = -1.0;  // show the new ones
	return Component;
}

UInstancedStaticMeshComponent* ASiteActor::GetInstances(const FString& Model)
{
	if (const TObjectPtr<UInstancedStaticMeshComponent>* Found = Fixed.Find(Model))
	{
		return *Found;
	}
	UStaticMesh* Mesh = FindModel(Model);
	if (!Mesh)
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("No model for the site: %s"), *Model);
	}
	return Fixed.Add(Model, Mesh ? NewInstances(Mesh, Model) : nullptr);
}

UInstancedStaticMeshComponent* ASiteActor::AddMoving(const FString& Model)
{
	if (const TObjectPtr<UInstancedStaticMeshComponent>* Found = Moving.Find(Model))
	{
		return *Found;
	}
	UStaticMesh* Mesh = FindModel(Model);
	return Moving.Add(Model, Mesh ? NewInstances(Mesh, Model) : nullptr);
}

void ASiteActor::Setup(astro::BodyId InBody, double LatitudeRad, double LongitudeRad, const FString& LayoutName)
{
	Body = InBody;
	const double Radius = astro::GetBody(Body).meanRadius;
	BodyFixedPosition = astro::LatLonAltToBodyFixed(LatitudeRad, LongitudeRad, 0.0, Radius);
	BodyFixedAxes = astro::EastNorthUp(LatitudeRad, LongitudeRad);
	FString Error;
	if (!FSiteLayout::Load(LayoutName, Layout, Error))
	{
		UE_LOG(LogPlanetSim, Error, TEXT("Launch site %s: %s"), *LayoutName, *Error);
		return;
	}
	TMap<FString, TArray<FTransform>> Places;
	for (const TArray<FSitePiece>* Pieces : {&Layout.Pieces, &Layout.Plants})
	{
		for (const FSitePiece& Piece : *Pieces)
		{
			// The site is flat at sea level, so the ground drops away as the sphere does.
			FVector Place = Piece.Place;
			Place.Z -= (Place.X * Place.X + Place.Y * Place.Y) / (2.0 * Radius);
			FTransform Transform = PieceTransform(Place, Piece.Yaw);
			if (Piece.bOnRunway)
			{
				// A kilometre off, level is no longer level here: it stands on the sphere where it is.
				namespace Runway = PlanetSim::Runway;
				const astro::Vec3d Up = Runway::Place(Piece.Place.X, Piece.Place.Y);
				const astro::Vec3d Along = (Runway::AlongIt() - Up * astro::Dot(Runway::AlongIt(), Up)).Normalized();
				const astro::Mat3d ToSite = BodyFixedAxes.Transposed();
				const astro::Vec3d At = ToSite * (Up * (Radius + Runway::Height + Runway::Lift + Piece.Place.Z) - BodyFixedPosition);
				const astro::Mat3d Axes = astro::Mat3d::FromColumns(ToSite * Along, ToSite * astro::Cross(Up, Along), ToSite * Up);
				Transform = FTransform(PlanetSim::RotationToUnreal(Axes) * FRotator(0.0, -Piece.Yaw, 0.0).Quaternion(), PlanetSim::ToUnreal(At));
			}
			Transform.SetScale3D(FVector(Piece.Scale));
			Places.FindOrAdd(Piece.Model).Add(Transform);
		}
	}
	for (const TPair<FString, TArray<FTransform>>& Pair : Places)
	{
		if (UInstancedStaticMeshComponent* Instances = GetInstances(Pair.Key))
		{
			Instances->AddInstances(Pair.Value, false);
		}
	}
}

void ASiteActor::GetTrenchMouths(FVector (&OutPlace)[2], FVector (&OutWay)[2]) const
{
	for (int32 End = 0; End < 2; ++End)
	{
		const double Side = End == 0 ? 1.0 : -1.0;
		OutPlace[End] = GetActorTransform().TransformPosition(PlanetSim::ToUnreal(astro::Vec3d(0.0, Side * Layout.TrenchEnd, Layout.TrenchFloor + 4.0)));
		OutWay[End] = GetActorTransform().TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(0.0, Side, 0.0)));
	}
}

void ASiteActor::GetDelugeNozzle(int32 Index, FVector& OutPlace, FVector& OutWay) const
{
	// As in Tools/Blender/launch_site.py, launch_table().
	const double Angle = 2.0 * UE_DOUBLE_PI * (Index + 0.5) / DelugeNozzles;
	const double Cos = FMath::Cos(Angle), Sin = FMath::Sin(Angle);
	const double Reach = SitePrivate::DelugeSquare / FMath::Max(FMath::Abs(Cos), FMath::Abs(Sin)) - 0.95;
	OutPlace = GetActorTransform().TransformPosition(PlanetSim::ToUnreal(astro::Vec3d(Reach * Cos, Reach * Sin, ALaunchPadActor::TopHeight + 1.6)));
	OutWay = GetActorTransform().TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(-Cos, -Sin, 0.0)));
}

void ASiteActor::FitTo(const vessel::VesselModel* Craft)
{
	for (const TPair<FString, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : Moving)
	{
		if (Pair.Value)
		{
			Pair.Value->ClearInstances();
		}
	}
	Retraction = 0.0;
	bReleased = false;
	ShownRetraction = -1.0;
	Umbilicals.Reset();
	bCrewArm = false;
	const double Foot = ALaunchPadActor::TopHeight - (Craft ? Craft->MinZ() : 0.0);  // the craft's z = 0, above sea level
	const double Top = Foot + (Craft ? Craft->MaxZ() : 60.0);

	// The stack's tanks from the top down, and what it carries people in.
	struct FTankPlace
	{
		double Top, Radius, Height;
	};
	TArray<FTankPlace> Tanks;
	BaseRadius = 0.6;
	for (int32 Index = 0; Craft && Index < Craft->PartCount(); ++Index)
	{
		const vessel::VesselModel& Model = *Craft;
		const vessel::CraftPart& Part = Model.GetCraft().parts[Index];
		const vessel::PartDefinition& Definition = Model.Definition(Index);
		const double Off = FMath::Sqrt(FMath::Square(Part.position.x) + FMath::Square(Part.position.y));
		const double Low = Part.position.z + Definition.MinZ();
		if (Low < Model.MinZ() + 3.0)
		{
			BaseRadius = FMath::Max(BaseRadius, Off + Definition.MaxRadius());
		}
		if (Off > 0.1)
		{
			continue;
		}
		if (Definition.tank && Definition.Height() > 2.0)
		{
			Tanks.Add({Foot + Part.position.z + Definition.MaxZ(), Definition.MaxRadius(), Definition.Height()});
		}
		if (Definition.command && Definition.Height() > 1.5 && !bCrewArm)
		{
			bCrewArm = true;
			CrewArm = {Foot + Part.position.z + Definition.MinZ() + 0.1 * Definition.Height(), Definition.MaxRadius() * 0.96};
		}
	}
	Tanks.Sort([](const FTankPlace& A, const FTankPlace& B) { return A.Top > B.Top; });
	for (const FTankPlace& Tank : Tanks)
	{
		// Near the tank's top, but 4 m below the arm over it.
		double Height = Tank.Top - FMath::Min(2.5, 0.4 * Tank.Height);
		if (bCrewArm && FMath::Abs(Height - CrewArm.Height) < 4.0)
		{
			Height = CrewArm.Height - 4.0;
		}
		if (!Umbilicals.IsEmpty())
		{
			Height = FMath::Min(Height, Umbilicals.Last().Height - 4.0);
		}
		const bool bClear = Height > Tank.Top - 0.9 * Tank.Height && Height > Layout.Tower.Z + 5.0;
		if (bClear && Umbilicals.Num() < 4)
		{
			Umbilicals.Add({Height, Tank.Radius});
		}
	}

	const int32 Storeys = FMath::Clamp(FMath::CeilToInt32((Top + Layout.TowerClearance - Layout.Tower.Z) / Layout.Storey), 3, 14);
	TowerTop = Layout.Tower.Z + Storeys * Layout.Storey;
	auto Put = [this](const TCHAR* Name, const FVector& Place, double Yaw) {
		if (UInstancedStaticMeshComponent* Instances = AddMoving(Name))
		{
			Instances->AddInstance(PieceTransform(Place, Yaw));
		}
	};
	Put(TEXT("TowerBase"), Layout.Tower, 0.0);
	for (int32 Storey = 0; Storey < Storeys; ++Storey)
	{
		Put(TEXT("TowerStorey"), Layout.Tower + FVector(0.0, 0.0, Storey * Layout.Storey), 0.0);
	}
	Put(TEXT("TowerTop"), FVector(Layout.Tower.X, Layout.Tower.Y, TowerTop), 180.0);  // the crane turned away
	PlaceTowerLamps();
	PlaceArms();
}

void ASiteActor::PlaceArms()
{
	if (FMath::Abs(Retraction - ShownRetraction) < 1e-4)
	{
		return;
	}
	ShownRetraction = Retraction;
	// Instances in the order they are placed, made the first time round.
	TMap<FString, TArray<FTransform>> Places;
	const double Hinge = Layout.Tower.X + SitePrivate::TowerHalf;
	const double Swing = FMath::SmoothStep(0.15, 1.0, Retraction);
	const double Back = FMath::SmoothStep(0.0, 0.2, Retraction);
	auto Arm = [&](const FArm& Place, const TCHAR* Fixed_, const TCHAR* End, double Turn) {
		// The end draws back along the arm, then the arm swings round against the tower.
		const double Yaw = Turn * Swing;
		const FRotator Rotation(0.0, Yaw, 0.0);
		const double Out = FMath::Max(-Hinge - Place.Reach - 1.6 * Back, Layout.ArmLength * 0.6);
		const FVector Tip = FVector(Hinge, Layout.Tower.Y, Place.Height) + Rotation.RotateVector(FVector(Out, 0.0, 0.0));
		Places.FindOrAdd(Fixed_).Add(PieceTransform(FVector(Hinge, Layout.Tower.Y, Place.Height), Yaw));
		Places.FindOrAdd(End).Add(PieceTransform(Tip, Yaw));
	};
	if (bCrewArm)
	{
		Arm(CrewArm, TEXT("CrewArm"), TEXT("CrewArmEnd"), 96.0);
	}
	for (const FArm& Umbilical : Umbilicals)
	{
		Arm(Umbilical, TEXT("UmbilicalArm"), TEXT("UmbilicalEnd"), -96.0);
	}
	for (int32 Index = 0; Index < Layout.HoldDowns; ++Index)
	{
		const double Angle = (Index + 0.5) * 360.0 / Layout.HoldDowns;
		const double Distance = BaseRadius + SitePrivate::HoldDownReach + 0.05;
		const FVector Place(Distance * FMath::Cos(FMath::DegreesToRadians(Angle)), Distance * FMath::Sin(FMath::DegreesToRadians(Angle)), ALaunchPadActor::TopHeight + 0.1);
		Places.FindOrAdd(TEXT("HoldDown")).Add(PieceTransform(Place, Angle + 180.0, 42.0 * Back));
		Places.FindOrAdd(TEXT("HoldDownBase")).Add(PieceTransform(Place, Angle + 180.0));
	}
	for (const TPair<FString, TArray<FTransform>>& Pair : Places)
	{
		UInstancedStaticMeshComponent* Instances = AddMoving(Pair.Key);
		if (!Instances)
		{
			continue;
		}
		if (Instances->GetInstanceCount() == Pair.Value.Num())
		{
			Instances->BatchUpdateInstancesTransforms(0, Pair.Value, false, true, true);
		}
		else
		{
			Instances->ClearInstances();
			Instances->AddInstances(Pair.Value, false);
		}
	}
}

double ASiteActor::SunElevation(double Ut) const
{
	const astro::Vec3d ToSun = astro::BodyStateRelativeTo(astro::BodyId::Sun, Body, Ut).position.Normalized();
	const astro::Vec3d Up = (astro::BodyFixedToEcliptic(Body, Ut) * BodyFixedPosition).Normalized();
	return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(astro::Dot(ToSun, Up), -1.0, 1.0)));
}

void ASiteActor::HideModel(const FString& Model)
{
	if (const TObjectPtr<UInstancedStaticMeshComponent>* Found = Fixed.Find(Model); Found && *Found)
	{
		(*Found)->SetVisibility(false);
		(*Found)->SetCastShadow(false);
	}
}

USpotLightComponent* ASiteActor::AddFlood(const FVector& From, const FVector& To, double Candelas, double Cone, double Reach, bool bShadows)
{
	USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
	Light->SetupAttachment(Root);
	Light->SetMobility(EComponentMobility::Movable);
	const FVector Place = PlanetSim::ToUnreal(astro::Vec3d(From.X, From.Y, From.Z)), Target = PlanetSim::ToUnreal(astro::Vec3d(To.X, To.Y, To.Z));
	Light->SetRelativeLocation(Place + (Target - Place).GetSafeNormal() * 250.0);
	Light->SetRelativeRotation((Target - Place).Rotation());
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetLightColor(FLinearColor(1.0f, 0.93f, 0.82f));
	Light->SetAttenuationRadius(static_cast<float>(100.0 * Reach));
	Light->SetInnerConeAngle(static_cast<float>(0.3 * Cone));
	Light->SetOuterConeAngle(static_cast<float>(Cone));
	Light->SetSourceRadius(120.0f);
	Light->SetCastShadows(bShadows);
	Light->RegisterComponent();
	Floods.Add(Light);
	FloodCandelas.Add(Candelas);
	return Light;
}

void ASiteActor::PlaceTowerLamps()
{
	for (int32 Index = 0; Index < TowerLamps.Num(); ++Index)
	{
		const double Height = FMath::Lerp(Layout.Tower.Z, TowerTop, (Index + 0.5) / TowerLamps.Num());
		TowerLamps[Index]->SetRelativeLocation(PlanetSim::ToUnreal(astro::Vec3d(Layout.Tower.X + 1.5, Layout.Tower.Y + 1.0, Height)));
	}
}

void ASiteActor::UpdateLights(double SunElevationDeg, double Seconds)
{
	const double Level = 1.0 - FMath::SmoothStep(-1.0, 6.0, SunElevationDeg);
	if (FMath::Abs(Level - NightLevel) > 0.004)
	{
		NightLevel = Level;
		for (UMaterialInstanceDynamic* Lamp : Lamps)
		{
			Lamp->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(1.0f, 0.86f, 0.66f) * static_cast<float>(SitePrivate::LampGlow * Level * FMath::Sqrt(LightShare)));
		}
		for (UMaterialInstanceDynamic* Window : Windows)
		{
			Window->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(1.0f, 0.82f, 0.55f) * static_cast<float>(SitePrivate::WindowGlow * Level * LightShare));
		}
		// The floodlight masts light the pad and what stands on it.
		if (Level > 0.0 && Floods.IsEmpty())
		{
			const FSitePiece* Stand = Layout.Pieces.FindByPredicate([](const FSitePiece& Piece) { return Piece.Model == TEXT("TestStand"); });
			for (const FSitePiece& Piece : Layout.Pieces)
			{
				if (Piece.Model == TEXT("Floodlights") && Stand && FVector::Dist2D(Piece.Place, Stand->Place) < 300.0)
				{
					AddFlood(Piece.Place + FVector(0.0, 0.0, 31.5), Stand->Place + FVector(0.0, 0.0, 18.0), SitePrivate::StandCandelas, 50.0, 200.0, false);
				}
				else if (Piece.Model == TEXT("Floodlights"))
				{
					AddFlood(Piece.Place + FVector(0.0, 0.0, 31.5), FVector(0.0, 0.0, ALaunchPadActor::TopHeight + 24.0), SitePrivate::FloodCandelas, 46.0, 320.0, Floods.Num() < 2);
				}
				else if (Piece.Model == TEXT("Vab"))
				{
					// Up its door side, towards the pad.
					for (const double North : {-32.0, 32.0})
					{
						AddFlood(Piece.Place + FVector(125.0, North, 2.0), Piece.Place + FVector(45.0, 0.6 * North, 70.0), SitePrivate::FacadeCandelas, 55.0, 300.0, false);
					}
				}
			}
			for (int32 Index = 0; Index < 4; ++Index)
			{
				UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this);
				Lamp->SetupAttachment(Root);
				Lamp->SetMobility(EComponentMobility::Movable);
				Lamp->SetIntensityUnits(ELightUnits::Candelas);
				Lamp->SetLightColor(FLinearColor(1.0f, 0.8f, 0.56f));
				Lamp->SetAttenuationRadius(2600.0f);
				Lamp->SetSourceRadius(100.0f);
				Lamp->SetCastShadows(false);
				Lamp->RegisterComponent();
				TowerLamps.Add(Lamp);
			}
			PlaceTowerLamps();
		}
		for (int32 Index = 0; Index < Floods.Num(); ++Index)
		{
			Floods[Index]->SetVisibility(Level > 0.0);
			Floods[Index]->SetIntensity(static_cast<float>(FloodCandelas[Index] * Level * LightShare));
		}
		for (UPointLightComponent* Lamp : TowerLamps)
		{
			Lamp->SetVisibility(Level > 0.0);
			Lamp->SetIntensity(static_cast<float>(SitePrivate::TowerCandelas * Level * LightShare));
		}
	}
	// Aircraft warning lights: on one second in two, and steady by day they can hardly be seen.
	const double Blink = FMath::SmoothStep(0.0, 0.25, FMath::Abs(FMath::Frac(0.5 * Seconds) - 0.5) - 0.2) * (0.25 + 0.75 * Level);
	if (FMath::Abs(Blink - BeaconLevel) > 0.02)
	{
		BeaconLevel = Blink;
		for (UMaterialInstanceDynamic* Beacon : Beacons)
		{
			Beacon->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(1.0f, 0.03f, 0.015f) * static_cast<float>(SitePrivate::BeaconGlow * Blink * FMath::Sqrt(LightShare)));
		}
	}
}

void ASiteActor::DimLights(double Share)
{
	if (LightShare != Share)
	{
		LightShare = Share;
		NightLevel = BeaconLevel = -1.0;
	}
}

void ASiteActor::UpdateArms(double Clearance, double Dt)
{
	if (Clearance > 0.15 || bReleased)
	{
		Retraction = FMath::Min(1.0, Retraction + FMath::Max(Dt, 0.0) / SitePrivate::RetractSeconds);
	}
	PlaceArms();
}
