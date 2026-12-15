#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Vessel/Craft.h"
#include "Vessel/PartDefinition.h"
#include "Vessel/VesselModel.h"

#include "HangarDirector.generated.h"

class APlayerController;
class SHangarPanel;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UProceduralMeshComponent;

// The vehicle editor. Owns the craft being built and everything the hangar UI
// and pawn do to it. Placement is previewed by trial-attaching the held part on
// a copy of the craft, so the ghost shows exactly what a click will produce
// (flips, symmetry copies and all).
UCLASS()
class PLANETSIM_API AHangarDirector : public AActor
{
	GENERATED_BODY()

public:
	AHangarDirector();

	// Builds the assembly yard and loads a craft (empty if the name is empty or missing).
	void InitializeHangar(const FString& CraftName);

	// --- Holding and placing parts
	void HoldNewPart(const FString& DefinitionId);
	bool IsHolding() const { return Held.IsSet(); }
	void CancelHeld();
	// Updates the placement preview from the mouse (world ray and screen position).
	void UpdateHover(const FVector& RayOrigin, const FVector& RayDirection, const FVector2D& MouseScreen, APlayerController* Controller);
	// Left click: places the held part, or picks up the part under the cursor.
	void Click();
	// Right click: selects the part under the cursor for the properties panel.
	void SelectUnderCursor();
	void CycleSymmetry(int32 Direction);
	int32 GetSymmetry() const { return Symmetry; }
	void RotateHeld(double Degrees);

	// --- Direct editing (also used by tests)
	// Attaches the held part to a stack node of a craft part (or as root if the craft is empty).
	bool AttachHeldToNode(int32 PartIndex, const FString& PartNode, const FString& HeldNode);
	bool AttachHeldToSurface(int32 PartIndex, const FVector& WorldPoint, const FVector& WorldNormal);
	void DeleteSelected();
	void Undo();
	void Redo();

	// --- Selection and properties
	int32 GetSelectedPart() const { return SelectedPart; }
	void SelectPart(int32 PartIndex);
	void SetSelectedSize(double Diameter, double Length, double TopDiameter, bool bCommit);
	// True between the first live size change and its commit.
	bool IsEditingSize() const { return SizeEditBase.IsSet(); }
	void MovePartStage(int32 PartIndex, int32 Delta);
	void AutoStage();

	// --- Files
	void NewCraft();
	bool SaveCraft(FString& OutError);
	bool HasUnsavedChanges() const { return bUnsaved && !Craft.parts.empty(); }
	bool LoadCraft(const FString& Name, FString& OutError);
	void Launch();
	// To the Engine Lab; the craft, saved or not, is open again on the way back.
	void VisitEngineLab();
	static void ForgetWaitingCraft();
	void SetCraftName(const FString& Name);
	FString GetCraftName() const;
	// File name used for saving: the craft name with unsafe characters replaced.
	FString GetCraftFileName() const;

	// --- Queries for the UI
	const vessel::Craft& GetCraft() const { return Craft; }
	const vessel::PartCatalog& GetCatalog() const;
	vessel::PartDefinition GetPartDefinition(int32 PartIndex) const;
	// Increments whenever the craft changes (the UI rebuilds dynamic lists).
	int32 GetRevision() const { return Revision; }
	const TArray<FString>& GetWarnings() const { return Warnings; }
	const TArray<vessel::StageInfo>& GetStagesVacuum() const { return StagesVacuum; }
	const TArray<vessel::StageInfo>& GetStagesSeaLevel() const { return StagesSeaLevel; }
	double GetTotalMass() const { return TotalMass; }
	double GetHeight() const { return CraftHeight; }
	const FString& GetStatusMessage() const { return StatusMessage; }
	FVector GetCameraPivot() const;
	FString DescribeHover() const;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EPlacement : uint8 { None, Root, Node, Surface };

	void BuildScene();
	bool BuildBay();
	void UpdateBay();
	void PushUndo();
	void OnCraftChanged();
	void RebuildPartMeshes();
	void UpdateGhost();
	void ClearHover();
	void ClearGhosts();
	UMaterialInstanceDynamic* MakeMaterial(const FLinearColor& Color);
	FVector CraftToWorld(const astro::Vec3d& CraftPosition) const;
	astro::Vec3d WorldToCraft(const FVector& World) const;
	int32 PartUnderCursor() const;

	UPROPERTY(VisibleAnywhere, Category = "Hangar")
	TObjectPtr<USceneComponent> Root;

	// The high bay's walls: those between the camera and the craft aren't drawn.
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> BayWalls;

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> PartMeshes;

	UPROPERTY()
	TArray<TObjectPtr<UMeshComponent>> GhostMeshes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMeshComponent>> GhostPieces;  // attached to those

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PartMaterials;
	// Each material's part and its own colour (a modelled part has several).
	TArray<int32> MaterialParts;
	TArray<FLinearColor> MaterialColors;
	// The models of fixed parts and the interstages: only looked at.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMeshComponent>> Dressing;
	struct FShroud
	{
		UMeshComponent* Mesh = nullptr;
		int32 Carrier = INDEX_NONE;
		int32 Engine = INDEX_NONE;
	};
	TArray<FShroud> Shrouds;  // meshes are kept alive by Dressing

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BaseMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GhostMaterial;

	FString GhostSignature;
	// Stages follow the structure automatically until the player moves one by hand.
	bool bManualStaging = false;
	bool bUnsaved = false;
	// Craft before a live size edit started (pushed to undo when the edit is committed).
	TOptional<vessel::Craft> SizeEditBase;
	astro::Vec3d CentreOfMass;
	astro::Vec3d ThrustPoint;
	astro::Vec3d ThrustDirection;
	double FirstStageThrust = 0.0;
	double MidZ = 0.0;

	vessel::Craft Craft;
	TArray<vessel::Craft> UndoStack;
	TArray<vessel::Craft> RedoStack;
	int32 Revision = 0;

	TOptional<vessel::Craft> Held;
	double HeldRoll = 0.0;
	int32 Symmetry = 1;

	// Current placement candidate (the craft as it would be after a click).
	EPlacement Placement = EPlacement::None;
	vessel::Craft Trial;
	int32 TrialFirstNewPart = -1;
	int32 HoverPart = -1;
	FHitResult HoverHit;
	bool bHoverHit = false;
	FVector GhostFloatLocation = FVector::ZeroVector;

	int32 SelectedPart = -1;

	TArray<FString> Warnings;
	TArray<vessel::StageInfo> StagesVacuum;
	TArray<vessel::StageInfo> StagesSeaLevel;
	double TotalMass = 0.0;
	double CraftHeight = 0.0;
	double OriginHeight = 5.0;  // m, world height of the craft origin
	FString StatusMessage;

	TSharedPtr<SHangarPanel> Panel;
	TMap<TObjectPtr<UPrimitiveComponent>, int32> ComponentToPart;
};
