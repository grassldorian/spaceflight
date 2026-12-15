#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "InputCoreTypes.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

struct FButtonStyle;
struct FTextBlockStyle;

// The look of the menus and panels: fonts (Data/UI/Fonts), colours and the controls.
// Sizes are for a screen 1080 high; the viewport scales them.
namespace PlanetSimUi
{
	enum class EFace : uint8
	{
		Title,       // Barlow Condensed
		TitleLight,
		TitleStrong,
		Text,        // Barlow
		TextMedium,
		TextStrong,
		Figures,     // B612 Mono with narrow points (Tools/figure_font.py): digits of one width
		FiguresStrong,
	};

	const FLinearColor Ink(0.90f, 0.865f, 0.80f);       // text: warm white
	const FLinearColor Dim(0.42f, 0.45f, 0.49f);
	const FLinearColor Faint(0.16f, 0.18f, 0.20f);
	const FLinearColor Accent(1.0f, 0.43f, 0.10f);      // a kerosene flame's edge
	const FLinearColor Warning(1.0f, 0.27f, 0.12f);
	const FLinearColor Good(0.22f, 0.62f, 0.30f);
	const FLinearColor Night(0.0035f, 0.0055f, 0.009f);  // behind text
	const FLinearColor PanelColor(0.0035f, 0.0055f, 0.009f, 0.84f);
	const FLinearColor PanelEdge(1.0f, 1.0f, 1.0f, 0.13f);
	const FLinearColor Hairline(1.0f, 1.0f, 1.0f, 0.10f);  // between the parts of a panel

	// Tracking: extra space between letters, in thousandths of the font's size.
	PLANETSIM_API FSlateFontInfo Font(EFace Face, float Size, int32 Tracking = 0);
	PLANETSIM_API const FSlateBrush* White();
	// For the panels' plain SButtons.
	PLANETSIM_API const FButtonStyle& ButtonStyle();
	PLANETSIM_API const FTextBlockStyle& ButtonText();
	// What the flight HUD and the scenes' panels share.
	PLANETSIM_API const FSlateBrush* PanelBrush();
	PLANETSIM_API const FSlateBrush* PlateBrush();   // denser, for a line of text on its own
	PLANETSIM_API const FSlateBrush* ActiveBrush();  // a button that is switched on
	PLANETSIM_API const FSlateBrush* KeyBrush();     // a key's cap
	PLANETSIM_API FSlateFontInfo HeadingFont();      // capitals, over a panel or a part of it
	PLANETSIM_API FSlateFontInfo CaptionFont();      // capitals, over a figure or before it
	PLANETSIM_API FSlateFontInfo ButtonFont();
	PLANETSIM_API FSlateFontInfo KeyFont();
	// A craft file's name with spaces in it: Orbiter2 -> Orbiter 2, MarsLander -> Mars Lander.
	PLANETSIM_API FString CraftTitle(const FString& File);
	PLANETSIM_API FLinearColor Fade(const FLinearColor& Color, float Opacity);

	enum class ESound : uint8
	{
		Hover,
		Click,
		Back,
		Start,
	};
	PLANETSIM_API void Play(ESound Sound);

	PLANETSIM_API TSharedRef<SWidget> Text(const FString& String, EFace Face, float Size, const FLinearColor& Color = Ink, int32 Tracking = 0);
	PLANETSIM_API TSharedRef<SWidget> Text(TFunction<FString()> String, EFace Face, float Size, const FLinearColor& Color = Ink, int32 Tracking = 0);
	PLANETSIM_API TSharedRef<SWidget> Wrapped(const FString& String, float Width, float Size = 12.0f, const FLinearColor& Color = Dim);
}

// What all the menu's controls share: they light up under the mouse or with the keyboard's focus,
// sound, and act on a click, Enter or Space.
class PLANETSIM_API SMenuControl : public SCompoundWidget
{
public:
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }  // they light up themselves
	virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;
	virtual void Tick(const FGeometry& Geometry, double Time, float DeltaTime) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;

	bool IsLit() const { return IsEnabled() && (bByKeys ? HasKeyboardFocus() : IsHovered()); }
	// Whether the keyboard chose last, or the mouse: only one of them lights a control.
	static bool bByKeys;
	float GetLight() const { return Light; }
	// Does what a click does.
	virtual void Activate() {}

protected:
	SMenuControl() { SetCanTick(true); }
	virtual void OnLit() {}
	float Light = 0.0f;  // 0..1, follows IsLit
	bool bPressed = false;
};

// A line of a menu: large letters, a bar of accent colour beside the lit one.
class PLANETSIM_API SMenuItem : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuItem) : _Size(25.0f), _Selected(false) {}
		SLATE_ARGUMENT(FString, Text)
		SLATE_ARGUMENT(FString, Note)      // smaller, behind the text
		SLATE_ARGUMENT(float, Size)
		SLATE_ATTRIBUTE(bool, Selected)
		SLATE_ARGUMENT(TFunction<void()>, Action)
		SLATE_ARGUMENT(TFunction<void()>, Lit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	const FString& GetText() const { return Label; }

protected:
	virtual void OnLit() override;

private:
	FString Label;
	TAttribute<bool> Selected;
	TFunction<void()> Action, Lit;
};

// A framed button.
class PLANETSIM_API SMenuButton : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuButton) : _Size(15.0f), _Strong(false) {}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(float, Size)
		SLATE_ARGUMENT(bool, Strong)  // the one to press
		SLATE_ARGUMENT(TFunction<void()>, Action)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	TFunction<void()> Action;
	bool bStrong = false;
};

// A picture with a title on it, or any content.
class PLANETSIM_API SMenuCard : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuCard) : _Picture(nullptr), _Size(FVector2D(400.0, 225.0)), _Selected(false) {}
		SLATE_ARGUMENT(const FSlateBrush*, Picture)  // null: a plain field
		SLATE_ARGUMENT(FVector2D, Size)
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, Line)                // over the title
		SLATE_ATTRIBUTE(bool, Selected)
		SLATE_ARGUMENT(TFunction<void()>, Action)
		SLATE_ARGUMENT(TFunction<void()>, Lit)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override;
	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

protected:
	virtual void OnLit() override;

private:
	const FSlateBrush* Picture = nullptr;
	FVector2D Size;
	FString Title, Line;
	TAttribute<bool> Selected;
	TFunction<void()> Action, Lit;
};

// One of a few values, with arrows to the sides of it and a mark for each below.
class PLANETSIM_API SMenuChoice : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuChoice) {}
		SLATE_ARGUMENT(TArray<FString>, Options)
		SLATE_ARGUMENT(TFunction<int32()>, Get)
		SLATE_ARGUMENT(TFunction<void(int32)>, Set)
		SLATE_ARGUMENT(TFunction<void()>, Lit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void Step(int32 Direction);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(300.0, 38.0); }
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

protected:
	virtual void OnLit() override;

private:
	TArray<FString> Options;
	TFunction<int32()> Get;
	TFunction<void(int32)> Set;
	TFunction<void()> Lit;
};

class PLANETSIM_API SMenuSlider : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuSlider) : _Low(0.0f), _High(1.0f), _Step(0.05f) {}
		SLATE_ARGUMENT(float, Low)
		SLATE_ARGUMENT(float, High)
		SLATE_ARGUMENT(float, Step)
		SLATE_ARGUMENT(TFunction<FString(float)>, Show)
		SLATE_ARGUMENT(TFunction<float()>, Get)
		SLATE_ARGUMENT(TFunction<void(float)>, Set)
		SLATE_ARGUMENT(TFunction<void()>, Lit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(300.0, 38.0); }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

protected:
	virtual void OnLit() override;

private:
	void Put(float Value);
	void PutFrom(const FGeometry& Geometry, const FPointerEvent& Event);
	float Low = 0.0f, High = 1.0f, StepSize = 0.05f;
	TFunction<FString(float)> Show;
	TFunction<float()> Get;
	TFunction<void(float)> Set;
	TFunction<void()> Lit;
};

// Shows a key; after a click it takes the next one pressed.
class PLANETSIM_API SMenuKey : public SMenuControl
{
public:
	SLATE_BEGIN_ARGS(SMenuKey) {}
		SLATE_ARGUMENT(TFunction<FString()>, Get)
		SLATE_ARGUMENT(TFunction<void(const FKey&)>, Set)
		SLATE_ARGUMENT(TFunction<void()>, Lit)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override { bListening = true; }
	bool IsListening() const { return bListening; }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(150.0, 32.0); }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual void OnFocusLost(const FFocusEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

protected:
	virtual void OnLit() override;

private:
	TFunction<FString()> Get;
	TFunction<void(const FKey&)> Set;
	TFunction<void()> Lit;
	bool bListening = false;
};

// The game's mark and name: a planet's limb with an orbit leaving it.
class PLANETSIM_API SGameLogo : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SGameLogo) : _Scale(1.0f) {}
		SLATE_ARGUMENT(float, Scale)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) { Scale = InArgs._Scale; }
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	float Scale = 1.0f;
};
