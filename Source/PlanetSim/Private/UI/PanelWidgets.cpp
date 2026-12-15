#include "UI/PanelWidgets.h"

#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

#include "UI/MenuWidgets.h"

FSlateFontInfo PlanetSimPanel::Font(int32 Size, bool bBold)
{
	return PlanetSimUi::Font(bBold ? PlanetSimUi::EFace::TextStrong : PlanetSimUi::EFace::Text, static_cast<float>(Size) + 0.5f);
}

FSlateFontInfo PlanetSimPanel::FigureFont(float Size)
{
	return PlanetSimUi::Font(PlanetSimUi::EFace::Figures, Size);
}

TSharedRef<SWidget> PlanetSimPanel::Frame(float Width, TSharedRef<SWidget> Content)
{
	return SNew(SBorder).BorderImage(PlanetSimUi::PanelBrush()).Padding(FMargin(14.0f, 12.0f))[SNew(SBox).WidthOverride(Width)[Content]];
}

TSharedRef<SWidget> PlanetSimPanel::Title(const FString& Text)
{
	return SNew(STextBlock).Text(FText::FromString(Text.ToUpper())).Font(PlanetSimUi::Font(PlanetSimUi::EFace::TitleStrong, 15.0f, 30)).ColorAndOpacity(TextColor);
}

TSharedRef<SWidget> PlanetSimPanel::Section(const FString& Text, TSharedPtr<SWidget> Right)
{
	const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(FText::FromString(Text.ToUpper())).Font(PlanetSimUi::HeadingFont()).ColorAndOpacity(TextColor)
		];
	if (Right)
	{
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[Right.ToSharedRef()];
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 7.0f)
		[
			SNew(SBox).HeightOverride(1.0f)[SNew(SBorder).BorderImage(PlanetSimUi::White()).BorderBackgroundColor(PlanetSimUi::Hairline)]
		]
		+ SVerticalBox::Slot().AutoHeight()[Line];
}

TSharedPtr<IToolTip> PlanetSimPanel::Tip(const FString& Text)
{
	if (Text.IsEmpty())
	{
		return nullptr;
	}
	return SNew(SToolTip).BorderImage(PlanetSimUi::PlateBrush()).TextMargin(FMargin(10.0f, 7.0f))
		[
			SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(10)).ColorAndOpacity(TextColor).WrapTextAt(360.0f)
		];
}

TSharedRef<SWidget> PlanetSimPanel::Caption(const FString& Text)
{
	return SNew(STextBlock).Text(FText::FromString(Text.ToUpper())).Font(PlanetSimUi::CaptionFont()).ColorAndOpacity(DimColor);
}

TSharedRef<SWidget> PlanetSimPanel::Hints(const TArray<FHint>& Keys, TFunction<FString()> Message)
{
	TSharedRef<SWrapBox> Line = SNew(SWrapBox).UseAllottedSize(true).HAlign(HAlign_Center).InnerSlotPadding(FVector2D(16.0, 4.0));
	for (const FHint& Hint : Keys)
	{
		Line->AddSlot().VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBorder).BorderImage(PlanetSimUi::KeyBrush()).Padding(FMargin(5.0f, 1.0f, 5.0f, 2.0f))
				[
					SNew(STextBlock).Text(FText::FromString(Hint.Key)).Font(PlanetSimUi::KeyFont()).ColorAndOpacity(TextColor)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock).Text_Lambda([Does = Hint.Does]() { return FText::FromString(Does()); }).Font(Font(9)).ColorAndOpacity(DimColor)
			]
		];
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder).BorderImage(PlanetSimUi::PlateBrush()).Padding(FMargin(16.0f, 6.0f))
			.Visibility_Lambda([Message]() { return Message().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
			[
				SNew(STextBlock).Text_Lambda([Message]() { return FText::FromString(Message()); }).Font(Font(10)).ColorAndOpacity(TextColor).WrapTextAt(520.0f)
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(PlanetSimUi::White()).BorderBackgroundColor(PlanetSimUi::Fade(PlanetSimUi::Night, 0.6f)).Padding(FMargin(16.0f, 4.0f))
			.Visibility(EVisibility::HitTestInvisible)
			[
				Line
			]
		];
}

namespace PanelWidgetsPrivate
{
	FSlateRoundedBoxBrush Round(const FLinearColor& Fill, float Edge, float Radius = 2.0f)
	{
		return FSlateRoundedBoxBrush(Fill, Radius, FLinearColor(1.0f, 1.0f, 1.0f, Edge), 1.0f);
	}

	const FLinearColor Field(0.012f, 0.016f, 0.022f, 0.9f);  // where something is typed or set
}

const FEditableTextBoxStyle& PlanetSimPanel::TextBoxStyle()
{
	using namespace PanelWidgetsPrivate;
	static const FEditableTextBoxStyle Style = [] {
		FEditableTextBoxStyle Made = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		Made.SetBackgroundImageNormal(Round(Field, 0.14f)).SetBackgroundImageHovered(Round(Field, 0.35f))
			.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Field, 2.0f, PlanetSimUi::Fade(PlanetSimUi::Accent, 0.9f), 1.0f)).SetBackgroundImageReadOnly(Round(Field, 0.05f));
		Made.SetFont(Font(11)).SetPadding(FMargin(9.0f, 5.0f)).SetBackgroundColor(FLinearColor::White);
		Made.SetForegroundColor(TextColor).SetFocusedForegroundColor(FLinearColor::White).SetReadOnlyForegroundColor(DimColor);
		return Made;
	}();
	return Style;
}

const FSpinBoxStyle& PlanetSimPanel::SpinBoxStyle()
{
	using namespace PanelWidgetsPrivate;
	static const FSpinBoxStyle Style = [] {
		FSpinBoxStyle Made = FCoreStyle::Get().GetWidgetStyle<FSpinBoxStyle>("SpinBox");
		const FLinearColor Filled = PlanetSimUi::Fade(PlanetSimUi::Accent, 0.22f);
		Made.SetBackgroundBrush(Round(Field, 0.14f)).SetHoveredBackgroundBrush(Round(Field, 0.35f))
			.SetActiveBackgroundBrush(FSlateRoundedBoxBrush(Field, 2.0f, PlanetSimUi::Fade(PlanetSimUi::Accent, 0.9f), 1.0f));
		Made.SetInactiveFillBrush(FSlateRoundedBoxBrush(Filled, 1.5f)).SetHoveredFillBrush(FSlateRoundedBoxBrush(PlanetSimUi::Fade(PlanetSimUi::Accent, 0.34f), 1.5f))
			.SetActiveFillBrush(FSlateRoundedBoxBrush(PlanetSimUi::Fade(PlanetSimUi::Accent, 0.45f), 1.5f));
		Made.SetArrowsImage(FSlateNoResource()).SetForegroundColor(TextColor).SetTextPadding(FMargin(8.0f, 3.0f)).SetInsetPadding(FMargin(1.0f));
		return Made;
	}();
	return Style;
}

const FSliderStyle& PlanetSimPanel::SliderStyle()
{
	using namespace PanelWidgetsPrivate;
	static const FSliderStyle Style = [] {
		const FVector2D Thumb(9.0, 16.0);
		FSliderStyle Made;
		const FSlateRoundedBoxBrush Bar(PlanetSimUi::Faint, 1.5f), Off(PlanetSimUi::Fade(PlanetSimUi::Faint, 0.5f), 1.5f);
		Made.SetNormalBarImage(Bar).SetHoveredBarImage(FSlateRoundedBoxBrush(FLinearColor(0.24f, 0.26f, 0.29f), 1.5f)).SetDisabledBarImage(Off);
		Made.SetNormalThumbImage(FSlateRoundedBoxBrush(PlanetSimUi::Accent, 2.0f, Thumb)).SetHoveredThumbImage(FSlateRoundedBoxBrush(FLinearColor(1.0f, 0.6f, 0.28f), 2.0f, Thumb))
			.SetDisabledThumbImage(FSlateRoundedBoxBrush(PlanetSimUi::Faint, 2.0f, Thumb));
		Made.SetBarThickness(4.0f);
		return Made;
	}();
	return Style;
}

const FCheckBoxStyle& PlanetSimPanel::CheckStyle()
{
	using namespace PanelWidgetsPrivate;
	static const FCheckBoxStyle Style = [] {
		const FVector2D Size(16.0, 16.0);
		auto Box = [&Size](const FLinearColor& Fill, const FLinearColor& Edge) { return FSlateRoundedBoxBrush(Fill, 2.0f, Edge, 1.0f, Size); };
		const FLinearColor Bright(1.0f, 1.0f, 1.0f, 0.5f), Soft(1.0f, 1.0f, 1.0f, 0.24f);
		FCheckBoxStyle Made;
		Made.SetCheckBoxType(ESlateCheckBoxType::CheckBox);
		Made.SetUncheckedImage(Box(Field, Soft)).SetUncheckedHoveredImage(Box(Field, Bright)).SetUncheckedPressedImage(Box(PlanetSimUi::Faint, Bright));
		Made.SetCheckedImage(Box(PlanetSimUi::Accent, Soft)).SetCheckedHoveredImage(Box(PlanetSimUi::Accent, Bright)).SetCheckedPressedImage(Box(PlanetSimUi::Accent, Bright));
		Made.SetUndeterminedImage(Box(Field, Soft)).SetUndeterminedHoveredImage(Box(Field, Bright)).SetUndeterminedPressedImage(Box(Field, Bright));
		Made.SetBackgroundImage(FSlateNoResource()).SetBackgroundHoveredImage(FSlateNoResource()).SetBackgroundPressedImage(FSlateNoResource());
		Made.SetForegroundColor(TextColor).SetHoveredForegroundColor(FLinearColor::White).SetPressedForegroundColor(FLinearColor::White);
		Made.SetCheckedForegroundColor(TextColor).SetCheckedHoveredForegroundColor(FLinearColor::White).SetCheckedPressedForegroundColor(FLinearColor::White);
		Made.SetPadding(FMargin(9.0f, 0.0f, 0.0f, 0.0f));
		return Made;
	}();
	return Style;
}

const FScrollBarStyle& PlanetSimPanel::BarStyle()
{
	static const FScrollBarStyle Style = [] {
		FScrollBarStyle Made = FCoreStyle::Get().GetWidgetStyle<FScrollBarStyle>("ScrollBar");
		Made.SetNormalThumbImage(FSlateRoundedBoxBrush(FLinearColor(1.0f, 1.0f, 1.0f, 0.18f), 2.0f)).SetHoveredThumbImage(FSlateRoundedBoxBrush(FLinearColor(1.0f, 1.0f, 1.0f, 0.4f), 2.0f))
			.SetDraggedThumbImage(FSlateRoundedBoxBrush(PlanetSimUi::Accent, 2.0f)).SetThickness(4.0f);
		return Made;
	}();
	return Style;
}

TSharedRef<SWidget> PlanetSimPanel::Choice(const FString& Text, TFunction<bool()> Picked, TFunction<void()> Pick, const FString& Hint)
{
	static const FCheckBoxStyle Style = [] {
		const FButtonStyle& Button = PlanetSimUi::ButtonStyle();
		const FSlateBrush& Active = *PlanetSimUi::ActiveBrush();
		FCheckBoxStyle Made;
		Made.SetCheckBoxType(ESlateCheckBoxType::ToggleButton).SetPadding(Button.NormalPadding);
		Made.SetUncheckedImage(Button.Normal).SetUncheckedHoveredImage(Button.Hovered).SetUncheckedPressedImage(Button.Pressed);
		Made.SetCheckedImage(Active).SetCheckedHoveredImage(Active).SetCheckedPressedImage(Active);
		Made.SetUndeterminedImage(Button.Normal).SetUndeterminedHoveredImage(Button.Hovered).SetUndeterminedPressedImage(Button.Pressed);
		Made.SetForegroundColor(TextColor).SetHoveredForegroundColor(FLinearColor::White).SetPressedForegroundColor(FLinearColor::White);
		Made.SetCheckedForegroundColor(FLinearColor::White).SetCheckedHoveredForegroundColor(FLinearColor::White).SetCheckedPressedForegroundColor(FLinearColor::White);
		return Made;
	}();
	return SNew(SCheckBox).Style(&Style).HAlign(HAlign_Center)
		.ToolTip(Tip(Hint))
		.IsChecked_Lambda([Picked]() { return Picked() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Pick](ECheckBoxState) { Pick(); })
		[
			// In the middle, also where a row of buttons makes it higher than its text.
			SNew(SBox).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Text)).TextStyle(&PlanetSimUi::ButtonText())]
		];
}

TSharedRef<SWidget> PlanetSimPanel::Label(const FString& Text, int32 Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> PlanetSimPanel::LiveText(TFunction<FString()> Text, int32 Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Text_Lambda([Text]() { return FText::FromString(Text()); }).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> PlanetSimPanel::Button(const FString& Text, TFunction<void()> Action, TFunction<bool()> Enabled, const FString& Hint, bool bMain)
{
	static const FButtonStyle Main = [] {
		FButtonStyle Made = PlanetSimUi::ButtonStyle();
		const FLinearColor Dark(0.02f, 0.01f, 0.004f);
		Made.SetNormal(FSlateRoundedBoxBrush(PlanetSimUi::Fade(PlanetSimUi::Accent, 0.92f), 2.0f)).SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.0f, 0.58f, 0.25f), 2.0f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.75f, 0.3f, 0.06f), 2.0f));
		Made.SetNormalForeground(Dark).SetHoveredForeground(Dark).SetPressedForeground(Dark);
		return Made;
	}();
	return SNew(SButton).ButtonStyle(bMain ? &Main : &PlanetSimUi::ButtonStyle()).TextStyle(&PlanetSimUi::ButtonText())
		.HAlign(HAlign_Center)
		.Text(FText::FromString(Text))
		.ToolTip(Tip(Hint))
		.IsEnabled_Lambda([Enabled]() { return !Enabled || Enabled(); })
		.OnClicked_Lambda([Action]() {
			Action();
			return FReply::Handled();
		});
}

TSharedRef<SWidget> PlanetSimPanel::Figure(const FString& Name, TFunction<FString()> Value, const FString& Hint)
{
	return SNew(SHorizontalBox)
		.ToolTip(Tip(Hint))
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(Name, 10, DimColor)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text_Lambda([Value]() { return FText::FromString(Value()); }).Font(FigureFont()).ColorAndOpacity(TextColor)];
}

void SLineChart::Construct(const FArguments& InArgs)
{
	Height = InArgs._Height;
}

void SLineChart::SetData(const FLineChartData& InData)
{
	Data = InData;
	Invalidate(EInvalidateWidgetReason::Paint);
}

double SLineChart::RoundUp(double Value)
{
	if (!(Value > 0.0))
	{
		return 1.0;
	}
	const double Power = FMath::Pow(10.0, FMath::FloorToDouble(FMath::LogX(10.0, Value)));
	for (const double Step : {1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0})
	{
		if (Value <= Step * Power * 1.0001)
		{
			return Step * Power;
		}
	}
	return 10.0 * Power;
}

namespace PanelWidgetsPrivate
{
	constexpr double Gutter = 34.0;  // left of the plot, for the axis' numbers
}

FReply SLineChart::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	MouseShare = (Local.X - PanelWidgetsPrivate::Gutter) / FMath::Max(Geometry.GetLocalSize().X - PanelWidgetsPrivate::Gutter, 1.0);
	Invalidate(EInvalidateWidgetReason::Paint);
	return FReply::Unhandled();
}

void SLineChart::OnMouseLeave(const FPointerEvent& Event)
{
	SLeafWidget::OnMouseLeave(Event);
	MouseShare = -1.0;
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SLineChart::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimPanel;
	const FLinearColor LineColor = PlanetSimUi::Accent, GridColor(1.0f, 1.0f, 1.0f, 0.1f), AxisColor(1.0f, 1.0f, 1.0f, 0.28f);
	const FVector2D Size(Geometry.GetLocalSize());
	const FSlateFontInfo Small = FigureFont(7.5f), TitleFont = PlanetSimUi::CaptionFont(), ValueFont = FigureFont(9.0f);
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const double Top = 22.0, Bottom = Size.Y - 16.0, Left = PanelWidgetsPrivate::Gutter;
	const double Wide = FMath::Max(Size.X, Left + 1.0), High = FMath::Max(Bottom - Top, 1.0), Plot = Wide - Left;
	auto Place = [&](double X, double Y) {
		return FVector2f(static_cast<float>(Left + Plot * (X - Data.AxisLow) / FMath::Max(Data.AxisHigh - Data.AxisLow, 1e-9)),
			static_cast<float>(Bottom - High * FMath::Clamp((Y - Data.Low) / FMath::Max(Data.High - Data.Low, 1e-9), 0.0, 1.0)));
	};
	auto Box = [&](int32 On, const FVector2D& At, const FVector2D& Extent, const FLinearColor& Color) {
		FSlateDrawElement::MakeBox(Out, On, Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(At))), &White, ESlateDrawEffect::None, Color);
	};
	// Share: how much of the text lies left of At.
	auto Text = [&](int32 On, const FString& String, const FVector2D& At, const FSlateFontInfo& With, const FLinearColor& Color, double Share = 0.0) {
		const FVector2D Extent(Measure->Measure(String, With));
		const FVector2D Where(FMath::Clamp(At.X - Share * Extent.X, 0.0, FMath::Max(Wide - Extent.X, 0.0)), At.Y);
		FSlateDrawElement::MakeText(Out, On, Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(Where))), String, With, ESlateDrawEffect::None, Color);
	};
	auto Number = [](double Value, int32 Decimals) {
		FNumberFormattingOptions Options;
		Options.SetMinimumFractionalDigits(Decimals).SetMaximumFractionalDigits(Decimals);
		return FText::AsNumber(Value, &Options).ToString();
	};

	Text(Layer + 1, Data.Title.ToUpper(), FVector2D(0.0, 1.0), TitleFont, DimColor);
	// Two faint lines across and the axis below, with their values.
	for (int32 Line = 1; Line <= 2; ++Line)
	{
		Box(Layer, FVector2D(Left, Bottom - 0.5 * Line * High), FVector2D(Plot, 1.0), GridColor);
	}
	Box(Layer, FVector2D(Left, Bottom), FVector2D(Plot, 1.0), AxisColor);
	for (int32 Line = 0; Line <= 2; ++Line)
	{
		const double Value = FMath::Lerp(Data.Low, Data.High, 0.5 * Line);
		Text(Layer + 1, Number(Value, Data.High < 10.0 && Line > 0 ? 1 : 0), FVector2D(Left - 6.0, Bottom - 0.5 * Line * High - 6.0), Small, DimColor, 1.0);
	}
	for (int32 Tick = 0; Tick <= 4; ++Tick)
	{
		const double Value = FMath::Lerp(Data.AxisLow, Data.AxisHigh, Tick / 4.0);
		Text(Layer + 1, Tick == 4 ? Number(Value, 0) + TEXT(" ") + Data.AxisUnit : Number(Value, 0), FVector2D(Left + Plot * Tick / 4.0, Bottom + 3.0), Small, DimColor, 0.5);
	}
	if (Data.Reference > Data.Low && Data.Reference < Data.High)
	{
		const FVector2f At = Place(Data.AxisLow, Data.Reference);
		Box(Layer, FVector2D(Left, At.Y), FVector2D(Plot, 1.0), FLinearColor(1.0f, 1.0f, 1.0f, 0.4f));
		Text(Layer + 1, Data.ReferenceName, FVector2D(Wide, At.Y + 1.0), Small, DimColor, 1.0);
	}
	TArray<FVector2f> Points;
	for (const FVector2D& Point : Data.Points)
	{
		Points.Add(Place(Point.X, Point.Y));
	}
	if (Points.Num() > 1)
	{
		FSlateDrawElement::MakeLines(Out, Layer + 2, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, LineColor, true, 2.0f);
	}

	// What the mouse points at, or the last value.
	if (!Data.Points.IsEmpty())
	{
		FVector2D Value = Data.Points.Last();
		const bool bPointed = MouseShare >= 0.0 && MouseShare <= 1.0;
		if (bPointed)
		{
			const double X = FMath::Clamp(FMath::Lerp(Data.AxisLow, Data.AxisHigh, MouseShare), Data.Points[0].X, Data.Points.Last().X);
			const int32 Next = FMath::Clamp(Algo::LowerBoundBy(Data.Points, X, [](const FVector2D& P) { return P.X; }), 1, FMath::Max(Data.Points.Num() - 1, 1));
			if (Data.Points.IsValidIndex(Next))
			{
				const FVector2D &A = Data.Points[Next - 1], &B = Data.Points[Next];
				Value = FVector2D(X, FMath::Lerp(A.Y, B.Y, FMath::Clamp((X - A.X) / FMath::Max(B.X - A.X, 1e-9), 0.0, 1.0)));
			}
			const FVector2f At = Place(Value.X, Value.Y);
			Box(Layer + 1, FVector2D(At.X, Top), FVector2D(1.0, High), AxisColor);
			Box(Layer + 3, FVector2D(At.X - 4.0, At.Y - 4.0), FVector2D(8.0, 8.0), FLinearColor(0.01f, 0.015f, 0.03f));
			Box(Layer + 4, FVector2D(At.X - 3.0, At.Y - 3.0), FVector2D(6.0, 6.0), LineColor);
		}
		const FString Shown = Number(Value.Y, Data.Decimals) + TEXT(" ") + Data.Unit + (bPointed ? FString::Printf(TEXT(" at %s %s"), *Number(Value.X, Data.AxisHigh < 30.0 ? 1 : 0), *Data.AxisUnit) : FString());
		Text(Layer + 1, Shown, FVector2D(Wide, 0.0), ValueFont, TextColor, 1.0);
	}
	return Layer + 5;
}
