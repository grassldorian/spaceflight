#pragma once

#include "Brushes/SlateColorBrush.h"
#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

// What the Engine Lab's and the test stand's panels are made of.
namespace PlanetSimPanel
{
	const FLinearColor TextColor(0.88f, 0.94f, 1.0f);
	const FLinearColor DimColor(0.6f, 0.65f, 0.7f);
	const FLinearColor WarningColor(1.0f, 0.62f, 0.3f);
	const FLinearColor ErrorColor(1.0f, 0.36f, 0.3f);
	const FLinearColor GoodColor(0.45f, 0.85f, 0.5f);
	const FLinearColor PickedColor(0.4f, 0.72f, 1.0f);
	const FLinearColor Backdrop(0.01f, 0.015f, 0.03f, 0.82f);

	PLANETSIM_API FSlateFontInfo Font(int32 Size, bool bBold = false);
	PLANETSIM_API TSharedRef<SWidget> Label(const FString& Text, int32 Size = 10, const FLinearColor& Color = TextColor, bool bBold = false);
	PLANETSIM_API TSharedRef<SWidget> LiveText(TFunction<FString()> Text, int32 Size = 10, const FLinearColor& Color = TextColor, bool bBold = false);
	PLANETSIM_API TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Action, TFunction<bool()> Enabled = nullptr, const FString& Tip = FString());
	// "Name ........ value", for tables of figures.
	PLANETSIM_API TSharedRef<SWidget> Figure(const FString& Name, TFunction<FString()> Value, const FString& Tip = FString());
}

// One line over one axis, with its name as the title. The value under the mouse is shown.
struct FLineChartData
{
	FString Title;
	FString Unit;
	FString AxisUnit;
	TArray<FVector2D> Points;  // by rising x
	double AxisLow = 0.0, AxisHigh = 1.0;
	double Low = 0.0, High = 1.0;
	double Reference = 0.0;    // a thin line across at this value (0: none)
	FString ReferenceName;
	int32 Decimals = 0;
};

class PLANETSIM_API SLineChart : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SLineChart) : _Height(120.0f) {}
		SLATE_ARGUMENT(float, Height)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetData(const FLineChartData& InData);

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200.0, Height); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;

	// A round number at or above Value, for the top of an axis.
	static double RoundUp(double Value);

private:
	FLineChartData Data;
	float Height = 120.0f;
	double MouseShare = -1.0;  // across the plot; below 0: not over it
	FSlateColorBrush White = FSlateColorBrush(FLinearColor::White);
};
