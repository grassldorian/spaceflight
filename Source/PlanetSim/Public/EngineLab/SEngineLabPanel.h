#pragma once

#include "Brushes/SlateColorBrush.h"
#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class AEngineLabDirector;
class SLineChart;
class SVerticalBox;

// The Engine Lab's UI: on the left what the designer picks, on the right what comes of it.
class PLANETSIM_API SEngineLabPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEngineLabPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AEngineLabDirector>, Director)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> MakeInputs();
	TSharedRef<SWidget> MakeResults();
	void Rebuild();
	void RebuildOpenList();
	void UpdateCharts();

	TWeakObjectPtr<AEngineLabDirector> Director;
	TSharedPtr<SVerticalBox> OpenList;
	TSharedPtr<SVerticalBox> Problems;
	TSharedPtr<SLineChart> IspChart;
	TSharedPtr<SLineChart> ThrustChart;
	int32 SeenRevision = -1;
	bool bShowOpenList = false;
	bool bSaved = false;
	FSlateColorBrush Background = FSlateColorBrush(FLinearColor(0.01f, 0.015f, 0.03f, 0.82f));
};
