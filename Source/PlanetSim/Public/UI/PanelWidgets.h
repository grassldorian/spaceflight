#pragma once

#include "Brushes/SlateColorBrush.h"
#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class IToolTip;
struct FCheckBoxStyle;
struct FEditableTextBoxStyle;
struct FScrollBarStyle;
struct FSliderStyle;
struct FSpinBoxStyle;

// What the hangar's, the Engine Lab's and the test stand's panels are made of, in the look the menus
// and the flight HUD have (PlanetSimUi).
namespace PlanetSimPanel
{
	const FLinearColor TextColor(0.90f, 0.865f, 0.80f);
	const FLinearColor DimColor(0.42f, 0.45f, 0.49f);
	const FLinearColor WarningColor(1.0f, 0.50f, 0.12f);
	const FLinearColor ErrorColor(1.0f, 0.22f, 0.13f);
	const FLinearColor GoodColor(0.30f, 0.80f, 0.38f);
	constexpr float Margin = 16.0f;  // between panels and the screen's edge

	// A panel of that width, round what stands in it.
	PLANETSIM_API TSharedRef<SWidget> Frame(float Width, TSharedRef<SWidget> Content);
	PLANETSIM_API TSharedRef<SWidget> Title(const FString& Text);    // a panel's name
	// A part's, with a line over it and, at its right, something else.
	PLANETSIM_API TSharedRef<SWidget> Section(const FString& Text, TSharedPtr<SWidget> Right = nullptr);
	PLANETSIM_API TSharedRef<SWidget> Caption(const FString& Text);
	// Along the bottom of the screen: what the keys and the mouse do, and over it a message when there is one.
	struct FHint
	{
		FString Key;
		TFunction<FString()> Does;
	};
	constexpr float HintsHigh = 26.0f;
	PLANETSIM_API TSharedRef<SWidget> Hints(const TArray<FHint>& Keys, TFunction<FString()> Message);

	PLANETSIM_API const FEditableTextBoxStyle& TextBoxStyle();
	PLANETSIM_API const FSpinBoxStyle& SpinBoxStyle();
	PLANETSIM_API const FSliderStyle& SliderStyle();
	PLANETSIM_API const FCheckBoxStyle& CheckStyle();
	PLANETSIM_API const FScrollBarStyle& BarStyle();
	PLANETSIM_API TSharedPtr<IToolTip> Tip(const FString& Text);  // none for no text
	// One choice of several, or something to switch on: lit while it is picked.
	PLANETSIM_API TSharedRef<SWidget> Choice(const FString& Text, TFunction<bool()> Picked, TFunction<void()> Pick, const FString& Hint = FString());

	PLANETSIM_API FSlateFontInfo Font(int32 Size, bool bBold = false);
	PLANETSIM_API FSlateFontInfo FigureFont(float Size = 9.5f);
	PLANETSIM_API TSharedRef<SWidget> Label(const FString& Text, int32 Size = 10, const FLinearColor& Color = TextColor, bool bBold = false);
	PLANETSIM_API TSharedRef<SWidget> LiveText(TFunction<FString()> Text, int32 Size = 10, const FLinearColor& Color = TextColor, bool bBold = false);
	PLANETSIM_API TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Action, TFunction<bool()> Enabled = nullptr, const FString& Hint = FString(),
		bool bMain = false);  // bMain: the one to press
	// "Name ........ value", for tables of figures.
	PLANETSIM_API TSharedRef<SWidget> Figure(const FString& Name, TFunction<FString()> Value, const FString& Hint = FString());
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
