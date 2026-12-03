#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "Rocket/EngineDesign.h"
#include "Vessel/Craft.h"
#include "Vessel/PartDefinition.h"

#include "VesselData.generated.h"

namespace PlanetSim
{
	// Project data folder (Data/), holding part catalogs and craft files.
	PLANETSIM_API FString GetDataDirectory();

	// Parses one part-catalog JSON file ({"parts": [...]}) and adds its parts.
	PLANETSIM_API bool LoadPartCatalogFile(const FString& Path, vessel::PartCatalog& Catalog, FString& OutError);

	// Parses a craft JSON file, places parts from their attach nodes and fills tanks.
	// Part ids are assigned 0..N-1 in file order.
	PLANETSIM_API bool LoadCraftFile(const FString& Path, const vessel::PartCatalog& Catalog, vessel::Craft& OutCraft, FString& OutError);

	// Writes a craft in the same JSON format (attachments, stages, symmetry and
	// procedural sizes; tanks always load full).
	PLANETSIM_API FString CraftToJson(const vessel::Craft& Craft);

	// The craft as a JSON object. bWithState adds what a saved game needs: part
	// ids, resources left, fired stages, flamed-out engines and part placement.
	PLANETSIM_API TSharedRef<FJsonObject> CraftToJsonObject(const vessel::Craft& Craft, bool bWithState);
	// Reads a craft object. Without state, tanks are filled; with state, the saved
	// part state and placement are restored.
	PLANETSIM_API bool CraftFromJsonObject(const TSharedPtr<FJsonObject>& Root, const vessel::PartCatalog& Catalog, vessel::Craft& OutCraft,
		FString& OutError, bool bWithState);
	PLANETSIM_API bool SaveCraftFile(const FString& Path, const vessel::Craft& Craft, FString& OutError);

	// Data/Crafts/<Name>.craft.json, and the names of every saved craft.
	PLANETSIM_API FString GetCraftPath(const FString& Name);
	PLANETSIM_API TArray<FString> ListSavedCrafts();
}

// Holds the part catalog for the whole game (loaded from Data/Parts/*.json).
UCLASS()
class PLANETSIM_API UPartCatalogSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const vessel::PartCatalog& GetCatalog() const { return Catalog; }

	// An engine from the Engine Lab becomes a part (or changes the one it was).
	void SetEngine(const rocket::EngineDesign& Design);

	// Loads Data/Crafts/<Name>.craft.json.
	bool LoadCraft(const FString& Name, vessel::Craft& OutCraft, FString& OutError) const;

private:
	vessel::PartCatalog Catalog;
};
