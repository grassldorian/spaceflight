#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class AHangarDirector;
class SVerticalBox;

// Hangar UI (code-built Slate, no assets): part palette on the left; craft file
// actions, stats, warnings, the selected part's properties and staging on the
// right; the keys and a message at the bottom. Dynamic sections rebuild whenever the
// director's revision changes.
class PLANETSIM_API SHangarPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHangarPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHangarDirector>, Director)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	void RebuildPartList();
	void RebuildDynamic();
	// Which: 0 diameter, 1 length, 2 top diameter. Reads the other sizes fresh.
	void ApplySize(int32 Which, float Value, bool bCommit);
	void RebuildStats();
	FString Message() const;

	TWeakObjectPtr<AHangarDirector> Director;
	TSharedPtr<SVerticalBox> PartList;
	TSharedPtr<SVerticalBox> Stats;  // the craft's figures and warnings
	TSharedPtr<SVerticalBox> StageList;
	TSharedPtr<SVerticalBox> SelectedBox;
	TSharedPtr<SVerticalBox> LoadList;
	FString Filter;
	FString Category = TEXT("All");
	int32 SeenRevision = -1;
	int32 BuiltSelectedPart = -2;
	bool bShowLoadList = false;
};
