#include "Vessels/CustomEngines.h"

#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

#include "PlanetSim.h"
#include "Rocket/EngineMesh.h"
#include "Universe/AstroConversions.h"
#include "Vessels/VesselData.h"

namespace CustomEnginesPrivate
{
	const double LevelDetail[] = {1.0, 0.5, 0.25};
	const float LevelSize[] = {1.0f, 0.3f, 0.1f};  // share of the screen from which each is used

	FString& Folder()
	{
		static FString Path;
		return Path;
	}

	struct FModel
	{
		PlanetSim::FCustomEngine Engine;
		UStaticMesh* Fixed = nullptr;  // in the root set
		UStaticMesh* Moving = nullptr;
	};

	TMap<FString, TUniquePtr<FModel>>& Models()
	{
		static TMap<FString, TUniquePtr<FModel>> All;
		return All;
	}

	template <typename EnumType>
	bool FindName(const FString& Text, EnumType& Out)
	{
		for (int32 Index = 0; Index < static_cast<int32>(EnumType::Count); ++Index)
		{
			if (Text.Equals(UTF8_TO_TCHAR(rocket::Name(static_cast<EnumType>(Index))), ESearchCase::IgnoreCase))
			{
				Out = static_cast<EnumType>(Index);
				return true;
			}
		}
		return false;
	}

	FMeshDescription Describe(const rocket::EngineMesh& Mesh, bool bMoving)
	{
		FMeshDescription Out;
		FStaticMeshAttributes Attributes(Out);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();
		UVs.SetNumChannels(1);
		size_t Vertices = 0, Triangles = 0;
		for (const rocket::MeshSection& Section : Mesh.sections)
		{
			Vertices += Section.moving == bMoving ? Section.vertices.size() : 0;
			Triangles += Section.moving == bMoving ? Section.triangles.size() / 3 : 0;
		}
		Out.ReserveNewVertices(static_cast<int32>(Vertices));
		Out.ReserveNewVertexInstances(static_cast<int32>(Vertices));
		Out.ReserveNewTriangles(static_cast<int32>(Triangles));
		Out.ReserveNewEdges(static_cast<int32>(Triangles * 2));
		auto Flip = [](const float (&V)[3]) { return FVector3f(V[0], -V[1], V[2]); };
		TArray<FVertexInstanceID> Corners;
		for (const rocket::MeshSection& Section : Mesh.sections)
		{
			if (Section.moving != bMoving || Section.triangles.empty())
			{
				continue;
			}
			const FPolygonGroupID Group = Out.CreatePolygonGroup();
			Slots[Group] = FName(UTF8_TO_TCHAR(rocket::Name(Section.finish)));
			Corners.Reset(static_cast<int32>(Section.vertices.size()));
			for (const rocket::MeshVertex& V : Section.vertices)
			{
				const FVertexID Vertex = Out.CreateVertex();
				Positions[Vertex] = Flip(V.position) * static_cast<float>(PlanetSim::UnrealUnitsPerMeter);
				const FVertexInstanceID Corner = Out.CreateVertexInstance(Vertex);
				Normals[Corner] = Flip(V.normal);
				Tangents[Corner] = Flip(V.tangent);
				Signs[Corner] = 1.0f;
				Colors[Corner] = FVector4f(FLinearColor(FColor(V.open, V.wear, V.heat)));
				UVs.Set(Corner, 0, FVector2f(V.uv[0], V.uv[1]));
				Corners.Add(Corner);
			}
			for (size_t T = 0; T + 2 < Section.triangles.size(); T += 3)
			{
				const std::uint32_t A = Section.triangles[T], B = Section.triangles[T + 1], C = Section.triangles[T + 2];
				// Flipping y turns the triangles round by itself.
				if (A != B && B != C && C != A)
				{
					Out.CreateTriangle(Group, {Corners[A], Corners[B], Corners[C]});
				}
			}
		}
		return Out;
	}
}

FString PlanetSim::EngineDesignToJson(const rocket::EngineDesign& Design)
{
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("id"), UTF8_TO_TCHAR(Design.id.c_str()));
	Json->SetStringField(TEXT("name"), UTF8_TO_TCHAR(Design.name.c_str()));
	Json->SetStringField(TEXT("propellants"), UTF8_TO_TCHAR(rocket::Name(Design.propellants)));
	Json->SetStringField(TEXT("cycle"), UTF8_TO_TCHAR(rocket::Name(Design.cycle)));
	Json->SetNumberField(TEXT("thrustVacuum"), Design.thrustVacuum);
	Json->SetNumberField(TEXT("chamberPressure"), Design.chamberPressure);
	Json->SetNumberField(TEXT("mixtureRatio"), Design.mixtureRatio);
	Json->SetNumberField(TEXT("areaRatio"), Design.areaRatio);
	Json->SetNumberField(TEXT("bellLength"), Design.bellLength);
	Json->SetNumberField(TEXT("minThrottle"), Design.minThrottle);
	Json->SetNumberField(TEXT("gimbal"), Design.gimbalDeg);
	Json->SetNumberField(TEXT("restarts"), Design.restarts);
	Json->SetNumberField(TEXT("margin"), Design.margin);
	Json->SetBoolField(TEXT("tested"), Design.tested);
	FString Text;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Json, Writer);
	return Text;
}

bool PlanetSim::EngineDesignFromJson(const FString& Text, rocket::EngineDesign& OutDesign, FString& OutError)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		OutError = TEXT("invalid JSON");
		return false;
	}
	OutDesign = rocket::EngineDesign();
	FString Id, Name, Propellants, Cycle;
	Json->TryGetStringField(TEXT("id"), Id);
	Json->TryGetStringField(TEXT("name"), Name);
	Json->TryGetStringField(TEXT("propellants"), Propellants);
	Json->TryGetStringField(TEXT("cycle"), Cycle);
	if (Name.IsEmpty())
	{
		OutError = TEXT("an engine needs a name");
		return false;
	}
	if (!CustomEnginesPrivate::FindName(Propellants, OutDesign.propellants))
	{
		OutError = FString::Printf(TEXT("unknown propellants '%s'"), *Propellants);
		return false;
	}
	if (!CustomEnginesPrivate::FindName(Cycle, OutDesign.cycle))
	{
		OutError = FString::Printf(TEXT("unknown cycle '%s'"), *Cycle);
		return false;
	}
	OutDesign.name = TCHAR_TO_UTF8(*Name);
	Id.RemoveFromStart(TEXT("custom_"));
	OutDesign.id = rocket::MakeId(Id.IsEmpty() ? OutDesign.name : std::string(TCHAR_TO_UTF8(*Id)));
	Json->TryGetNumberField(TEXT("thrustVacuum"), OutDesign.thrustVacuum);
	Json->TryGetNumberField(TEXT("chamberPressure"), OutDesign.chamberPressure);
	Json->TryGetNumberField(TEXT("mixtureRatio"), OutDesign.mixtureRatio);
	Json->TryGetNumberField(TEXT("areaRatio"), OutDesign.areaRatio);
	Json->TryGetNumberField(TEXT("bellLength"), OutDesign.bellLength);
	Json->TryGetNumberField(TEXT("minThrottle"), OutDesign.minThrottle);
	Json->TryGetNumberField(TEXT("gimbal"), OutDesign.gimbalDeg);
	double Restarts = OutDesign.restarts;
	Json->TryGetNumberField(TEXT("restarts"), Restarts);
	OutDesign.restarts = FMath::RoundToInt32(Restarts);
	Json->TryGetNumberField(TEXT("margin"), OutDesign.margin);
	Json->TryGetBoolField(TEXT("tested"), OutDesign.tested);
	rocket::Clamp(OutDesign);
	return true;
}

FString PlanetSim::GetCustomEngineDirectory()
{
	const FString& Folder = CustomEnginesPrivate::Folder();
	return Folder.IsEmpty() ? FPaths::Combine(GetDataDirectory(), TEXT("Parts"), TEXT("custom")) : Folder;
}

void PlanetSim::SetCustomEngineDirectory(const FString& Directory)
{
	CustomEnginesPrivate::Folder() = Directory;
}

bool PlanetSim::SaveEngineDesign(const rocket::EngineDesign& Design, FString& OutError)
{
	const FString Path = FPaths::Combine(GetCustomEngineDirectory(), FString(UTF8_TO_TCHAR(Design.id.c_str())) + TEXT(".json"));
	if (!FFileHelper::SaveStringToFile(EngineDesignToJson(Design), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("cannot write %s"), *Path);
		return false;
	}
	return true;
}

bool PlanetSim::DeleteEngineDesign(const FString& Id)
{
	return IFileManager::Get().Delete(*FPaths::Combine(GetCustomEngineDirectory(), Id + TEXT(".json")), false, false, true);
}

TArray<rocket::EngineDesign> PlanetSim::LoadEngineDesigns()
{
	TArray<rocket::EngineDesign> Designs;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(GetCustomEngineDirectory(), TEXT("*.json")), true, false);
	for (const FString& File : Files)
	{
		FString Text, Error;
		rocket::EngineDesign Design;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(GetCustomEngineDirectory(), File)) && EngineDesignFromJson(Text, Design, Error))
		{
			Designs.Add(MoveTemp(Design));
		}
		else
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("Custom engine %s: %s"), *File, *Error);
		}
	}
	Designs.Sort([](const rocket::EngineDesign& A, const rocket::EngineDesign& B) { return A.name < B.name; });
	return Designs;
}

namespace CustomEnginesPrivate
{
	FString WorkingDesignPath()
	{
		// A folder of its own below a test's: the designs' folder is only searched at its top.
		return FPaths::Combine(Folder().IsEmpty() ? FPaths::ProjectSavedDir() : Folder(), TEXT("EngineLab"), TEXT("design.json"));
	}
}

bool PlanetSim::SaveWorkingDesign(const rocket::EngineDesign& Design)
{
	return FFileHelper::SaveStringToFile(EngineDesignToJson(Design), *CustomEnginesPrivate::WorkingDesignPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool PlanetSim::LoadWorkingDesign(rocket::EngineDesign& OutDesign)
{
	FString Text, Error;
	return FFileHelper::LoadFileToString(Text, *CustomEnginesPrivate::WorkingDesignPath()) && EngineDesignFromJson(Text, OutDesign, Error);
}

bool PlanetSim::IsSameEngine(const rocket::EngineDesign& A, const rocket::EngineDesign& B)
{
	rocket::EngineDesign Other = B;
	Other.id = A.id;
	Other.name = A.name;
	Other.tested = A.tested;
	return EngineDesignToJson(A) == EngineDesignToJson(Other);
}

const PlanetSim::FCustomEngine& PlanetSim::RegisterEngine(const rocket::EngineDesign& Design)
{
	using namespace CustomEnginesPrivate;
	TUniquePtr<FModel>& Model = Models().FindOrAdd(UTF8_TO_TCHAR(Design.id.c_str()));
	if (Model && EngineDesignToJson(Model->Engine.Design) == EngineDesignToJson(Design))
	{
		return Model->Engine;
	}
	if (!Model)
	{
		Model = MakeUnique<FModel>();
	}
	Model->Engine.Design = Design;
	Model->Engine.Performance = rocket::Evaluate(Design);
	for (UStaticMesh** Mesh : {&Model->Fixed, &Model->Moving})
	{
		if (*Mesh)
		{
			(*Mesh)->RemoveFromRoot();
			*Mesh = nullptr;
		}
	}
	return Model->Engine;
}

const PlanetSim::FCustomEngine* PlanetSim::FindEngine(const FString& Id)
{
	const TUniquePtr<CustomEnginesPrivate::FModel>* Model = CustomEnginesPrivate::Models().Find(Id);
	return Model ? &(*Model)->Engine : nullptr;
}

PlanetSim::FEngineGeometry PlanetSim::MakeEngineGeometry(const FCustomEngine& Engine, double Detail)
{
	FEngineGeometry Out;
	for (const double Level : CustomEnginesPrivate::LevelDetail)
	{
		const rocket::EngineMesh Mesh = rocket::BuildEngineMesh(Engine.Design, Engine.Performance, Level * Detail);
		if (Out.Fixed.IsEmpty())
		{
			Out.PivotZ = Mesh.pivotZ;
			Out.Triangles = static_cast<int32>(Mesh.TriangleCount());
		}
		Out.Fixed.Add(CustomEnginesPrivate::Describe(Mesh, false));
		Out.Moving.Add(CustomEnginesPrivate::Describe(Mesh, true));
	}
	return Out;
}

UStaticMesh* PlanetSim::MakeEngineMesh(const TArray<FMeshDescription>& Levels)
{
	using namespace CustomEnginesPrivate;
	if (Levels.IsEmpty() || Levels[0].Triangles().Num() == 0)
	{
		return nullptr;
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	Mesh->bSupportRayTracing = false;
	TArray<FStaticMaterial> Materials;
	for (int32 Index = 0; Index < static_cast<int32>(rocket::Finish::Count); ++Index)
	{
		const FString Name = UTF8_TO_TCHAR(rocket::Name(static_cast<rocket::Finish>(Index)));
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/PlanetSim/Materials/Parts/MI_Part_%s.MI_Part_%s"), *Name, *Name));
		Materials.Add(FStaticMaterial(Material, FName(*Name), FName(*Name)));
	}
	Mesh->SetStaticMaterials(Materials);
	TArray<const FMeshDescription*> Pointers;
	for (int32 Level = 0; Level < Levels.Num(); ++Level)
	{
		Pointers.Add(&Levels[Level]);
#if WITH_EDITOR
		// The editor takes a section's material from this map, not from its slot's name.
		const TPolygonGroupAttributesConstRef<FName> Slots = FStaticMeshConstAttributes(Levels[Level]).GetPolygonGroupMaterialSlotNames();
		int32 Section = 0;
		for (const FPolygonGroupID Group : Levels[Level].PolygonGroups().GetElementIDs())
		{
			if (Levels[Level].GetNumPolygonGroupTriangles(Group) > 0)
			{
				const int32 Slot = Materials.IndexOfByPredicate([&](const FStaticMaterial& Each) { return Each.MaterialSlotName == Slots[Group]; });
				Mesh->GetSectionInfoMap().Set(Level, Section, FMeshSectionInfo(Slot));
				Mesh->GetOriginalSectionInfoMap().Set(Level, Section, FMeshSectionInfo(Slot));
				++Section;
			}
		}
#endif
	}
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	Params.bBuildSimpleCollision = false;
	Mesh->BuildFromMeshDescriptions(Pointers, Params);
	if (FStaticMeshRenderData* Data = Mesh->GetRenderData())
	{
		for (int32 Level = 0; Level < Levels.Num() && Level < UE_ARRAY_COUNT(LevelSize); ++Level)
		{
			Data->ScreenSize[Level].Default = LevelSize[Level];
		}
	}
	return Mesh;
}

UStaticMesh* PlanetSim::GetEngineModel(const FString& Id, const FString& Piece)
{
	using namespace CustomEnginesPrivate;
	TUniquePtr<FModel>* Found = Models().Find(Id);
	if (!Found || !(Piece.IsEmpty() || Piece == TEXT("_gimbal")))
	{
		return nullptr;
	}
	FModel& Model = **Found;
	if (!Model.Fixed && !Model.Moving)
	{
		const double Start = FPlatformTime::Seconds();
		const FEngineGeometry Geometry = MakeEngineGeometry(Model.Engine);
		Model.Fixed = MakeEngineMesh(Geometry.Fixed);
		Model.Moving = MakeEngineMesh(Geometry.Moving);
		for (UStaticMesh* Mesh : {Model.Fixed, Model.Moving})
		{
			if (Mesh)
			{
				Mesh->AddToRoot();
			}
		}
		UE_LOG(LogPlanetSim, Log, TEXT("Engine model %s: %d triangles, made in %.0f ms"), *Id, Geometry.Triangles, (FPlatformTime::Seconds() - Start) * 1000.0);
	}
	return Piece.IsEmpty() ? Model.Fixed : Model.Moving;
}
