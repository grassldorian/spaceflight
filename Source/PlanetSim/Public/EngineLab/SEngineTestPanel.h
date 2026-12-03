#pragma once

#include "Brushes/SlateColorBrush.h"
#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class AEngineTestDirector;
class SLineChart;

// The test stand's UI: controls on the left, read-outs and what was measured on the right.
class PLANETSIM_API SEngineTestPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEngineTestPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AEngineTestDirector>, Director)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> MakeControls();
	TSharedRef<SWidget> MakeReadings();

	TWeakObjectPtr<AEngineTestDirector> Director;
	TSharedPtr<SLineChart> ThrustChart;
	TSharedPtr<SLineChart> PressureChart;
	TSharedPtr<SLineChart> VibrationChart;
	int32 SeenHistory = -1;
	double NextCharts = 0.0;
	FSlateColorBrush Background = FSlateColorBrush(FLinearColor(0.01f, 0.015f, 0.03f, 0.82f));
};
