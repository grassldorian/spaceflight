#include "UI/PanelWidgets.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

FSlateFontInfo PlanetSimPanel::Font(int32 Size, bool bBold)
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
}

TSharedRef<SWidget> PlanetSimPanel::Label(const FString& Text, int32 Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> PlanetSimPanel::LiveText(TFunction<FString()> Text, int32 Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Text_Lambda([Text]() { return FText::FromString(Text()); }).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> PlanetSimPanel::Button(const FString& Text, TFunction<void()> Action, TFunction<bool()> Enabled, const FString& Tip)
{
	return SNew(SButton)
		.HAlign(HAlign_Center)
		.Text(FText::FromString(Text))
		.ToolTipText(FText::FromString(Tip))
		.IsEnabled_Lambda([Enabled]() { return !Enabled || Enabled(); })
		.OnClicked_Lambda([Action]() {
			Action();
			return FReply::Handled();
		});
}

TSharedRef<SWidget> PlanetSimPanel::Figure(const FString& Name, TFunction<FString()> Value, const FString& Tip)
{
	return SNew(SHorizontalBox)
		.ToolTipText(FText::FromString(Tip))
		+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(Name, 10, DimColor)]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text_Lambda([Value]() { return FText::FromString(Value()); }).Font(Font(10)).ColorAndOpacity(TextColor)];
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
	const FLinearColor LineColor = FLinearColor(FColor(0x33, 0x8c, 0xed)), GridColor(1.0f, 1.0f, 1.0f, 0.1f), AxisColor(1.0f, 1.0f, 1.0f, 0.28f);
	const FVector2D Size(Geometry.GetLocalSize());
	const FSlateFontInfo Small = Font(8), TitleFont = Font(9, true);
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

	Text(Layer + 1, Data.Title, FVector2D(0.0, 0.0), TitleFont, TextColor);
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
		Text(Layer + 1, Shown, FVector2D(Wide, 0.0), TitleFont, TextColor, 1.0);
	}
	return Layer + 5;
}
