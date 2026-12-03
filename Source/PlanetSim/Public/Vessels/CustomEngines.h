#pragma once

#include "CoreMinimal.h"
#include "MeshDescription.h"

#include "Rocket/EngineDesign.h"

class UStaticMesh;

// Engines designed in the Engine Lab. Data/Parts/custom/<id>.json holds the design; the part and
// its model are made from it whenever they are needed.
namespace PlanetSim
{
	struct FCustomEngine
	{
		rocket::EngineDesign Design;
		rocket::EnginePerformance Performance;
	};

	PLANETSIM_API FString EngineDesignToJson(const rocket::EngineDesign& Design);
	PLANETSIM_API bool EngineDesignFromJson(const FString& Text, rocket::EngineDesign& OutDesign, FString& OutError);

	// The folder can be moved, for tests.
	PLANETSIM_API FString GetCustomEngineDirectory();
	PLANETSIM_API void SetCustomEngineDirectory(const FString& Directory);
	PLANETSIM_API bool SaveEngineDesign(const rocket::EngineDesign& Design, FString& OutError);
	PLANETSIM_API bool DeleteEngineDesign(const FString& Id);
	// Every design in the folder, by name.
	PLANETSIM_API TArray<rocket::EngineDesign> LoadEngineDesigns();

	// The design being worked on, saved or not: the Engine Lab and the test stand hand it to each other.
	PLANETSIM_API bool SaveWorkingDesign(const rocket::EngineDesign& Design);
	PLANETSIM_API bool LoadWorkingDesign(rocket::EngineDesign& OutDesign);
	// Whether two designs are the same engine (whatever their names, and whether it was tested).
	PLANETSIM_API bool IsSameEngine(const rocket::EngineDesign& A, const rocket::EngineDesign& B);

	// Makes a design known, so that FindPartModel can build its model (a changed one is built again).
	PLANETSIM_API const FCustomEngine& RegisterEngine(const rocket::EngineDesign& Design);
	// Null if there is none by that id.
	PLANETSIM_API const FCustomEngine* FindEngine(const FString& Id);

	// An engine's model as Unreal wants it: what stays with the vessel and what swings with the gimbal,
	// each in several levels of detail. May be made on any thread.
	struct FEngineGeometry
	{
		TArray<FMeshDescription> Fixed, Moving;
		double PivotZ = 0.0;  // m, part space
		int32 Triangles = 0;  // at the best level
	};
	PLANETSIM_API FEngineGeometry MakeEngineGeometry(const FCustomEngine& Engine, double Detail = 1.0);
	// On the game thread.
	PLANETSIM_API UStaticMesh* MakeEngineMesh(const TArray<FMeshDescription>& Levels);
	// The registered engine's model (kept once made). Piece: "" what stays, "_gimbal" what swings.
	PLANETSIM_API UStaticMesh* GetEngineModel(const FString& Id, const FString& Piece);
}
