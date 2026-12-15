#include "UI/MenuWidgets.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "Flight/KeyBindings.h"
#include "UI/GameUiSubsystem.h"
#include "Vessels/VesselData.h"

namespace MenuWidgetsPrivate
{
	TSharedPtr<const FCompositeFont> MakeFont(const TCHAR* File)
	{
		const FString Path = FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("UI/Fonts"), File);
		const FString Engine = FPaths::EngineContentDir() / TEXT("Slate/Fonts/Roboto-Regular.ttf");
		TSharedRef<FStandaloneCompositeFont> Font = MakeShared<FStandaloneCompositeFont>();
		Font->DefaultTypeface.AppendFont(TEXT("Regular"), FPaths::FileExists(Path) ? Path : Engine, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		Font->FallbackTypeface.Typeface.AppendFont(TEXT("Regular"), Engine, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);  // letters the font hasn't
		return Font;
	}

	// Draws in a widget's own space.
	struct FPainter
	{
		const FGeometry& Geometry;
		FSlateWindowElementList& Out;
		float Opacity = 1.0f;

		void Box(int32 Layer, const FVector2D& At, const FVector2D& Size, const FLinearColor& Color) const
		{
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At))), PlanetSimUi::White(),
				ESlateDrawEffect::None, PlanetSimUi::Fade(Color, Opacity));
		}
		void Frame(int32 Layer, const FVector2D& At, const FVector2D& Size, const FLinearColor& Color, double Thick = 1.0) const
		{
			Box(Layer, At, FVector2D(Size.X, Thick), Color);
			Box(Layer, At + FVector2D(0.0, Size.Y - Thick), FVector2D(Size.X, Thick), Color);
			Box(Layer, At + FVector2D(0.0, Thick), FVector2D(Thick, Size.Y - 2.0 * Thick), Color);
			Box(Layer, At + FVector2D(Size.X - Thick, Thick), FVector2D(Thick, Size.Y - 2.0 * Thick), Color);
		}
		// Share: how much of the text lies left of At.
		FVector2D Text(int32 Layer, const FString& String, const FVector2D& At, const FSlateFontInfo& Font, const FLinearColor& Color, double Share = 0.0) const
		{
			const FVector2D Size = Measure(String, Font);
			const FVector2D Where(FMath::RoundToDouble(At.X - Share * Size.X), FMath::RoundToDouble(At.Y));
			FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(Where))), String, Font,
				ESlateDrawEffect::None, PlanetSimUi::Fade(Color, Opacity));
			return Size;
		}
		static FVector2D Measure(const FString& String, const FSlateFontInfo& Font)
		{
			return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(String, Font));
		}
		// Darker towards the bottom.
		void Shade(int32 Layer, const FVector2D& At, const FVector2D& Size, float Top, float Bottom) const
		{
			TArray<FSlateGradientStop> Stops;
			Stops.Emplace(FVector2D(0.0, 0.0), PlanetSimUi::Fade(PlanetSimUi::Night, Top * Opacity));
			Stops.Emplace(FVector2D(0.0, Size.Y), PlanetSimUi::Fade(PlanetSimUi::Night, Bottom * Opacity));
			FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At))), Stops, Orient_Horizontal,
				ESlateDrawEffect::None);
		}
		void Lines(int32 Layer, const TArray<FVector2f>& Points, const FLinearColor& Color, float Thick) const
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, PlanetSimUi::Fade(Color, Opacity), true, Thick);
		}
	};

	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float Share)
	{
		return FMath::Lerp(A, B, Share);
	}
}

FSlateFontInfo PlanetSimUi::Font(EFace Face, float Size, int32 Tracking)
{
	static const TCHAR* Files[] = {TEXT("BarlowCondensed-Medium.ttf"), TEXT("BarlowCondensed-Light.ttf"), TEXT("BarlowCondensed-SemiBold.ttf"),
		TEXT("Barlow-Regular.ttf"), TEXT("Barlow-Medium.ttf"), TEXT("Barlow-SemiBold.ttf"), TEXT("Figures-Regular.ttf"), TEXT("Figures-Bold.ttf")};
	static TSharedPtr<const FCompositeFont> Fonts[UE_ARRAY_COUNT(Files)];
	TSharedPtr<const FCompositeFont>& Font = Fonts[FMath::Min<int32>(static_cast<int32>(Face), UE_ARRAY_COUNT(Files) - 1)];
	if (!Font)
	{
		Font = MenuWidgetsPrivate::MakeFont(Files[static_cast<int32>(Face)]);
	}
	FSlateFontInfo Info(Font, Size, TEXT("Regular"));
	Info.LetterSpacing = Tracking;
	return Info;
}

const FSlateBrush* PlanetSimUi::White()
{
	static const FSlateColorBrush Brush(FLinearColor::White);
	return &Brush;
}

const FButtonStyle& PlanetSimUi::ButtonStyle()
{
	static const FButtonStyle Style = [] {
		auto Box = [](float Red, float Green, float Blue, float Alpha, float Edge) {
			return FSlateRoundedBoxBrush(FLinearColor(Red, Green, Blue, Alpha), 2.0f, FLinearColor(1.0f, 1.0f, 1.0f, Edge), 1.0f);
		};
		FButtonStyle Made;
		Made.SetNormal(Box(0.035f, 0.045f, 0.06f, 0.9f, 0.10f));
		Made.SetHovered(Box(0.10f, 0.11f, 0.125f, 0.95f, 0.35f));
		Made.SetPressed(Box(0.30f, 0.14f, 0.05f, 0.95f, 0.45f));
		Made.SetDisabled(Box(0.02f, 0.025f, 0.03f, 0.6f, 0.04f));
		Made.SetNormalForeground(Ink);
		Made.SetHoveredForeground(FLinearColor::White);
		Made.SetPressedForeground(FLinearColor::White);
		Made.SetDisabledForeground(Faint);
		Made.SetNormalPadding(FMargin(8.0f, 3.0f));
		Made.SetPressedPadding(FMargin(8.0f, 4.0f, 8.0f, 2.0f));
		return Made;
	}();
	return Style;
}

const FTextBlockStyle& PlanetSimUi::ButtonText()
{
	static const FTextBlockStyle Style = [] {
		FTextBlockStyle Made = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText");
		Made.SetFont(ButtonFont()).SetColorAndOpacity(FSlateColor::UseForeground());
		return Made;
	}();
	return Style;
}

const FSlateBrush* PlanetSimUi::PanelBrush()
{
	static const FSlateRoundedBoxBrush Brush(PanelColor, 4.0f, PanelEdge, 1.0f);
	return &Brush;
}

const FSlateBrush* PlanetSimUi::PlateBrush()
{
	static const FSlateRoundedBoxBrush Brush(Fade(Night, 0.9f), 4.0f, PanelEdge, 1.0f);
	return &Brush;
}

const FSlateBrush* PlanetSimUi::ActiveBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor(0.34f, 0.13f, 0.025f, 0.95f), 2.0f, Fade(Accent, 0.9f), 1.0f);
	return &Brush;
}

const FSlateBrush* PlanetSimUi::KeyBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor(0.05f, 0.06f, 0.075f, 0.9f), 2.5f, FLinearColor(1.0f, 1.0f, 1.0f, 0.24f), 1.0f);
	return &Brush;
}

FSlateFontInfo PlanetSimUi::HeadingFont()
{
	return Font(EFace::TitleStrong, 12.0f, 70);
}

FSlateFontInfo PlanetSimUi::CaptionFont()
{
	return Font(EFace::Title, 9.0f, 90);
}

FSlateFontInfo PlanetSimUi::ButtonFont()
{
	return Font(EFace::Title, 11.0f, 25);
}

FSlateFontInfo PlanetSimUi::KeyFont()
{
	return Font(EFace::TitleStrong, 9.0f, 30);
}

FString PlanetSimUi::CraftTitle(const FString& File)
{
	FString Title;
	for (int32 Index = 0; Index < File.Len(); ++Index)
	{
		const TCHAR Letter = File[Index], Before = Index > 0 ? File[Index - 1] : TEXT(' ');
		if ((FChar::IsUpper(Letter) && FChar::IsLower(Before)) || (FChar::IsDigit(Letter) && FChar::IsAlpha(Before)))
		{
			Title += TEXT(' ');
		}
		Title += Letter == TEXT('_') ? TEXT(' ') : Letter;
	}
	return Title;
}

FLinearColor PlanetSimUi::Fade(const FLinearColor& Color, float Opacity)
{
	return Color.CopyWithNewOpacity(Color.A * Opacity);
}

void PlanetSimUi::Play(ESound Sound)
{
	if (UGameUiSubsystem* Ui = UGameUiSubsystem::GetActive())
	{
		Ui->PlaySound(Sound);
	}
}

TSharedRef<SWidget> PlanetSimUi::Text(const FString& String, EFace Face, float Size, const FLinearColor& Color, int32 Tracking)
{
	return SNew(STextBlock).Text(FText::FromString(String)).Font(Font(Face, Size, Tracking)).ColorAndOpacity(Color);
}

TSharedRef<SWidget> PlanetSimUi::Text(TFunction<FString()> String, EFace Face, float Size, const FLinearColor& Color, int32 Tracking)
{
	return SNew(STextBlock).Text_Lambda([String]() { return FText::FromString(String()); }).Font(Font(Face, Size, Tracking)).ColorAndOpacity(Color);
}

TSharedRef<SWidget> PlanetSimUi::Wrapped(const FString& String, float Width, float Size, const FLinearColor& Color)
{
	return SNew(STextBlock).Text(FText::FromString(String)).Font(Font(EFace::Text, Size)).ColorAndOpacity(Color).WrapTextAt(Width).LineHeightPercentage(1.15f);
}

// --- SMenuControl ---------------------------------------------------------------------

bool SMenuControl::bByKeys = false;

void SMenuControl::OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	SCompoundWidget::OnMouseEnter(Geometry, Event);
	if (IsEnabled())
	{
		bByKeys = false;
		PlanetSimUi::Play(PlanetSimUi::ESound::Hover);
		OnLit();
	}
}

FReply SMenuControl::OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event)
{
	if (Event.GetCause() == EFocusCause::Navigation)
	{
		bByKeys = true;
		PlanetSimUi::Play(PlanetSimUi::ESound::Hover);
	}
	OnLit();
	return FReply::Handled();
}

void SMenuControl::Tick(const FGeometry& Geometry, double Time, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, Time, DeltaTime);
	Light = FMath::FInterpTo(Light, IsLit() ? 1.0f : 0.0f, FMath::Min(DeltaTime, 0.1f), 14.0f);
}

FReply SMenuControl::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !IsEnabled())
	{
		return FReply::Unhandled();
	}
	bPressed = true;
	return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this), EFocusCause::Mouse);
}

FReply SMenuControl::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	if (Geometry.IsUnderLocation(Event.GetScreenSpacePosition()))
	{
		Activate();
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMenuControl::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (IsEnabled() && !Event.IsRepeat() && (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::SpaceBar || Event.GetKey() == EKeys::Gamepad_FaceButton_Bottom))
	{
		Activate();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);  // arrows move the focus
}

FCursorReply SMenuControl::OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	return FCursorReply::Cursor(IsEnabled() ? EMouseCursor::Hand : EMouseCursor::Default);
}

// --- SMenuItem ------------------------------------------------------------------------

void SMenuItem::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimUi;
	Label = InArgs._Text;
	Selected = InArgs._Selected;
	Action = InArgs._Action;
	Lit = InArgs._Lit;
	const float Size = InArgs._Size;
	ChildSlot
	[
		SNew(SBox).HeightOverride(Size * 1.95f).VAlign(VAlign_Center)
		.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(22.0f + 8.0f * Light, 0.0f, 12.0f, 0.0f); }))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Label.ToUpper())).Font(Font(EFace::Title, Size, 40)).ShadowOffset(FVector2D(0.0, 1.0))
				.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f))
				.ColorAndOpacity_Lambda([this]() {
					return FSlateColor(!IsEnabled() ? Faint : MenuWidgetsPrivate::Mix(Fade(Ink, 0.82f), FLinearColor::White, FMath::Max(Light, Selected.Get() ? 1.0f : 0.0f)));
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12.0f, 4.0f, 0.0f, 0.0f)
			[
				Text(InArgs._Note, EFace::Text, FMath::Max(Size * 0.46f, 10.0f), Dim)
			]
		]
	];
}

void SMenuItem::Activate()
{
	PlanetSimUi::Play(PlanetSimUi::ESound::Click);
	if (Action)
	{
		Action();
	}
}

void SMenuItem::OnLit()
{
	if (Lit)
	{
		Lit();
	}
}

int32 SMenuItem::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2D Size(Geometry.GetLocalSize());
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A};
	const float Shown = FMath::Max(Light, Selected.Get() ? 0.85f : 0.0f);
	if (Shown > 0.01f)
	{
		const double High = Size.Y * (0.25 + 0.4 * Shown);
		Paint.Box(Layer, FVector2D(0.0, 0.5 * (Size.Y - High)), FVector2D(3.0, High), PlanetSimUi::Fade(PlanetSimUi::Accent, Shown));
	}
	return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 1, Style, bParentEnabled);
}

// --- SMenuButton ----------------------------------------------------------------------

void SMenuButton::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimUi;
	Action = InArgs._Action;
	bStrong = InArgs._Strong;
	ChildSlot
	[
		SNew(SBox).MinDesiredWidth(120.0f).HeightOverride(InArgs._Size * 2.5f).Padding(FMargin(20.0f, 0.0f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(InArgs._Text).Font(Font(EFace::Title, InArgs._Size, 60)).TransformPolicy(ETextTransformPolicy::ToUpper)
			.ColorAndOpacity_Lambda([this]() {
				return FSlateColor(!IsEnabled() ? Faint : bStrong ? MenuWidgetsPrivate::Mix(FLinearColor(0.02f, 0.012f, 0.006f), FLinearColor::Black, Light) : MenuWidgetsPrivate::Mix(Ink, FLinearColor::White, Light));
			})
		]
	];
}

void SMenuButton::Activate()
{
	PlanetSimUi::Play(bStrong ? PlanetSimUi::ESound::Start : PlanetSimUi::ESound::Click);
	if (Action)
	{
		Action();
	}
}

int32 SMenuButton::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const FVector2D Size(Geometry.GetLocalSize());
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A * (IsEnabled() ? 1.0f : 0.5f)};
	if (bStrong)
	{
		Paint.Box(Layer, FVector2D::ZeroVector, Size, IsEnabled() ? MenuWidgetsPrivate::Mix(Accent, FLinearColor(1.0f, 0.62f, 0.28f), Light) : Faint);
	}
	else
	{
		Paint.Box(Layer, FVector2D::ZeroVector, Size, FLinearColor(1.0f, 1.0f, 1.0f, 0.02f + 0.07f * Light));
		Paint.Frame(Layer + 1, FVector2D::ZeroVector, Size, FLinearColor(1.0f, 1.0f, 1.0f, 0.12f + 0.3f * Light));
	}
	return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 2, Style, bParentEnabled);
}

// --- SMenuCard ------------------------------------------------------------------------

void SMenuCard::Construct(const FArguments& InArgs)
{
	Picture = InArgs._Picture;
	Size = InArgs._Size;
	Title = InArgs._Title;
	Line = InArgs._Line;
	Selected = InArgs._Selected;
	Action = InArgs._Action;
	Lit = InArgs._Lit;
	ChildSlot[InArgs._Content.Widget];
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SMenuCard::Activate()
{
	PlanetSimUi::Play(PlanetSimUi::ESound::Click);
	if (Action)
	{
		Action();
	}
}

void SMenuCard::OnLit()
{
	if (Lit)
	{
		Lit();
	}
}

int32 SMenuCard::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const FVector2D Extent(Geometry.GetLocalSize());
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A};
	const float Shown = FMath::Max(Light, Selected.Get() ? 1.0f : 0.0f);
	if (Picture)
	{
		// Fills the card, cut to its shape, and comes a little nearer when lit.
		const FVector2D Image(Picture->GetImageSize());
		const double Fit = FMath::Max(Extent.X / FMath::Max(Image.X, 1.0), Extent.Y / FMath::Max(Image.Y, 1.0)) * (1.0 + 0.045 * Shown);
		const FVector2D Drawn = Image * Fit;
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Drawn), FSlateLayoutTransform(FVector2f(0.5 * (Extent - Drawn)))), Picture,
			ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, Paint.Opacity) * FLinearColor(0.75f + 0.25f * Shown, 0.75f + 0.25f * Shown, 0.75f + 0.25f * Shown, 1.0f));
		Paint.Shade(Layer + 1, FVector2D(0.0, 0.35 * Extent.Y), FVector2D(Extent.X, 0.65 * Extent.Y), 0.0f, 0.88f);
	}
	else
	{
		Paint.Box(Layer, FVector2D::ZeroVector, Extent, FLinearColor(1.0f, 1.0f, 1.0f, 0.025f + 0.05f * Shown));
	}
	if (!Title.IsEmpty())
	{
		Paint.Text(Layer + 2, Title, FVector2D(16.0, Extent.Y - 43.0), Font(EFace::Title, 19.0f, 15), FLinearColor::White);
		Paint.Text(Layer + 2, Line, FVector2D(17.0, Extent.Y - 60.0), Font(EFace::Text, 10.0f), MenuWidgetsPrivate::Mix(Dim, Ink, Shown));
	}
	const int32 Content = SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 3, Style, bParentEnabled);
	Paint.Frame(Content + 1, FVector2D::ZeroVector, Extent, Selected.Get() ? Accent : FLinearColor(1.0f, 1.0f, 1.0f, 0.10f + 0.5f * Light), Selected.Get() ? 2.0 : 1.0);
	return Content + 1;
}

// --- SMenuChoice ----------------------------------------------------------------------

void SMenuChoice::Construct(const FArguments& InArgs)
{
	Options = InArgs._Options;
	Get = InArgs._Get;
	Set = InArgs._Set;
	Lit = InArgs._Lit;
}

void SMenuChoice::OnLit()
{
	if (Lit)
	{
		Lit();
	}
}

void SMenuChoice::Step(int32 Direction)
{
	const int32 Now = Get ? Get() : 0;
	const int32 Next = FMath::Clamp(Now + Direction, 0, Options.Num() - 1);
	if (Next != Now && Set && Options.Num() > 0)
	{
		PlanetSimUi::Play(PlanetSimUi::ESound::Click);
		Set(Next);
	}
}

FReply SMenuChoice::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bPressed || Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	const FVector2D At = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	if (Geometry.IsUnderLocation(Event.GetScreenSpacePosition()) && Options.Num() > 0)
	{
		// The left third goes back, the rest on; from the last one on to the first.
		const int32 Now = Get ? Get() : 0;
		if (At.X > Geometry.GetLocalSize().X / 3.0 && Now >= Options.Num() - 1 && Options.Num() <= 2)
		{
			Step(-Now);
		}
		else
		{
			Step(At.X < Geometry.GetLocalSize().X / 3.0 ? -1 : 1);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMenuChoice::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (IsEnabled() && (Event.GetKey() == EKeys::Left || Event.GetKey() == EKeys::Right))
	{
		Step(Event.GetKey() == EKeys::Left ? -1 : 1);
		return FReply::Handled();
	}
	return SMenuControl::OnKeyDown(Geometry, Event);
}

int32 SMenuChoice::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const FVector2D Size(Geometry.GetLocalSize());
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A * (IsEnabled() ? 1.0f : 0.4f)};
	const int32 Now = Get ? Get() : 0;
	Paint.Box(Layer, FVector2D::ZeroVector, Size, FLinearColor(1.0f, 1.0f, 1.0f, 0.03f + 0.05f * Light));
	const FSlateFontInfo Words = Font(EFace::TextMedium, 13.0f);
	Paint.Text(Layer + 1, Options.IsValidIndex(Now) ? Options[Now] : FString(), FVector2D(0.5 * Size.X, 5.0), Words, MenuWidgetsPrivate::Mix(Ink, FLinearColor::White, Light), 0.5);
	auto Arrow = [&](double X, double Way, bool bOn) {
		Paint.Lines(Layer + 1, {FVector2f(X - 3.5 * Way, Size.Y * 0.5 - 7.0), FVector2f(X + 3.5 * Way, Size.Y * 0.5), FVector2f(X - 3.5 * Way, Size.Y * 0.5 + 7.0)},
			bOn ? MenuWidgetsPrivate::Mix(Dim, Accent, Light) : Fade(Faint, 0.5f), 1.6f);
	};
	Arrow(16.0, -1.0, Now > 0);
	Arrow(Size.X - 16.0, 1.0, Now < Options.Num() - 1 || Options.Num() == 2);
	const double Mark = FMath::Min(22.0, (Size.X - 80.0) / FMath::Max(Options.Num(), 1) - 4.0), Step = Mark + 4.0;
	if (Mark > 2.0)
	{
		for (int32 Index = 0; Index < Options.Num(); ++Index)
		{
			Paint.Box(Layer + 1, FVector2D(0.5 * (Size.X - Step * Options.Num() + 4.0) + Step * Index, Size.Y - 7.0), FVector2D(Mark, 2.0), Index == Now ? Accent : Faint);
		}
	}
	return Layer + 2;
}

// --- SMenuSlider ----------------------------------------------------------------------

namespace MenuWidgetsPrivate
{
	constexpr double SliderLeft = 12.0, SliderRight = 74.0;  // the value stands to the right
}

void SMenuSlider::Construct(const FArguments& InArgs)
{
	Low = InArgs._Low;
	High = InArgs._High;
	StepSize = InArgs._Step;
	Show = InArgs._Show;
	Get = InArgs._Get;
	Set = InArgs._Set;
	Lit = InArgs._Lit;
}

void SMenuSlider::OnLit()
{
	if (Lit)
	{
		Lit();
	}
}

void SMenuSlider::Put(float Value)
{
	const float Rounded = FMath::Clamp(Low + FMath::RoundToFloat((Value - Low) / StepSize) * StepSize, Low, High);
	if (Set && Get && !FMath::IsNearlyEqual(Rounded, Get(), 0.2f * StepSize))
	{
		Set(Rounded);
	}
}

void SMenuSlider::PutFrom(const FGeometry& Geometry, const FPointerEvent& Event)
{
	using namespace MenuWidgetsPrivate;
	const double Wide = FMath::Max(Geometry.GetLocalSize().X - SliderLeft - SliderRight, 1.0);
	Put(static_cast<float>(FMath::Lerp(Low, High, FMath::Clamp((Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X - SliderLeft) / Wide, 0.0, 1.0))));
}

FReply SMenuSlider::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FReply Reply = SMenuControl::OnMouseButtonDown(Geometry, Event);
	if (bPressed)
	{
		PutFrom(Geometry, Event);
	}
	return Reply;
}

FReply SMenuSlider::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bPressed)
	{
		return FReply::Unhandled();
	}
	PutFrom(Geometry, Event);
	return FReply::Handled();
}

FReply SMenuSlider::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bPressed)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	PlanetSimUi::Play(PlanetSimUi::ESound::Click);  // lets one hear the new volume
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMenuSlider::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (IsEnabled() && Get && (Event.GetKey() == EKeys::Left || Event.GetKey() == EKeys::Right))
	{
		Put(Get() + (Event.GetKey() == EKeys::Left ? -StepSize : StepSize));
		return FReply::Handled();
	}
	return SMenuControl::OnKeyDown(Geometry, Event);
}

int32 SMenuSlider::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	using namespace MenuWidgetsPrivate;
	const FVector2D Size(Geometry.GetLocalSize());
	const FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A * (IsEnabled() ? 1.0f : 0.4f)};
	const float Value = Get ? Get() : Low;
	const double Share = FMath::Clamp((Value - Low) / FMath::Max(High - Low, 1e-6f), 0.0f, 1.0f), Wide = Size.X - SliderLeft - SliderRight;
	Paint.Box(Layer, FVector2D::ZeroVector, Size, FLinearColor(1.0f, 1.0f, 1.0f, 0.03f + 0.05f * Light));
	const double Middle = FMath::RoundToDouble(0.5 * Size.Y);
	Paint.Box(Layer + 1, FVector2D(SliderLeft, Middle - 1.0), FVector2D(Wide, 2.0), Faint);
	Paint.Box(Layer + 2, FVector2D(SliderLeft, Middle - 1.0), FVector2D(Wide * Share, 2.0), Accent);
	const double Knob = 5.0 + 1.5 * Light;
	Paint.Box(Layer + 3, FVector2D(SliderLeft + Wide * Share - 2.5, Middle - Knob - 2.0), FVector2D(5.0, 2.0 * Knob + 4.0), Mix(Ink, FLinearColor::White, Light));
	Paint.Text(Layer + 1, Show ? Show(Value) : FString::FromInt(FMath::RoundToInt(100.0f * Value)), FVector2D(Size.X - 10.0, Middle - 9.0), Font(EFace::TextMedium, 12.0f), Mix(Ink, FLinearColor::White, Light), 1.0);
	return Layer + 4;
}

// --- SMenuKey -------------------------------------------------------------------------

void SMenuKey::Construct(const FArguments& InArgs)
{
	Get = InArgs._Get;
	Set = InArgs._Set;
	Lit = InArgs._Lit;
}

void SMenuKey::OnLit()
{
	if (Lit)
	{
		Lit();
	}
}

FReply SMenuKey::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (!bListening)
	{
		return SMenuControl::OnKeyDown(Geometry, Event);
	}
	if (Event.GetKey() == EKeys::Escape)
	{
		bListening = false;
		PlanetSimUi::Play(PlanetSimUi::ESound::Back);
	}
	else if (PlanetSimKeys::CanUse(Event.GetKey()))
	{
		bListening = false;
		PlanetSimUi::Play(PlanetSimUi::ESound::Click);
		if (Set)
		{
			Set(Event.GetKey());
		}
	}
	return FReply::Handled();
}

void SMenuKey::OnFocusLost(const FFocusEvent& Event)
{
	SMenuControl::OnFocusLost(Event);
	bListening = false;
}

int32 SMenuKey::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const FVector2D Size(Geometry.GetLocalSize());
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A};
	Paint.Box(Layer, FVector2D::ZeroVector, Size, bListening ? Fade(Accent, 0.16f) : FLinearColor(1.0f, 1.0f, 1.0f, 0.03f + 0.06f * Light));
	Paint.Frame(Layer + 1, FVector2D::ZeroVector, Size, bListening ? Accent : FLinearColor(1.0f, 1.0f, 1.0f, 0.08f + 0.3f * Light));
	Paint.Text(Layer + 2, bListening ? FString(TEXT("Press a key")) : Get ? Get() : FString(), FVector2D(0.5 * Size.X, 0.5 * Size.Y - 9.0),
		bListening ? Font(EFace::Text, 11.5f) : Font(EFace::TextMedium, 12.0f), bListening ? Accent : MenuWidgetsPrivate::Mix(Ink, FLinearColor::White, Light), 0.5);
	return Layer + 3;
}

// --- SGameLogo ------------------------------------------------------------------------

namespace MenuWidgetsPrivate
{
	const TCHAR* GameName = TEXT("PLANETSIM");
	constexpr double NameAt = 80.0;
	FSlateFontInfo NameFont(float Scale)
	{
		return PlanetSimUi::Font(PlanetSimUi::EFace::TitleLight, 35.0f * Scale, 300);
	}
}

FVector2D SGameLogo::ComputeDesiredSize(float) const
{
	using namespace MenuWidgetsPrivate;
	return FVector2D(NameAt * Scale + FPainter::Measure(GameName, NameFont(Scale)).X, 72.0 * Scale);
}

int32 SGameLogo::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const MenuWidgetsPrivate::FPainter Paint{Geometry, Out, Style.GetColorAndOpacityTint().A};
	const double S = Scale;
	const FVector2D Middle(33.0 * S, 39.0 * S);
	const double Radius = 22.0 * S;
	auto Arc = [&](double From, double To, TFunctionRef<FVector2D(double)> At, const FLinearColor& Color, double Thick) {
		TArray<FVector2f> Points;
		for (int32 Index = 0; Index <= 48; ++Index)
		{
			Points.Add(FVector2f(At(FMath::DegreesToRadians(FMath::Lerp(From, To, Index / 48.0)))));
		}
		Paint.Lines(Layer, Points, Color, static_cast<float>(Thick * S));
	};
	// The limb, lit from the upper left, and the flight that leaves it.
	Arc(60.0, 330.0, [&](double A) { return Middle + Radius * FVector2D(FMath::Cos(A), FMath::Sin(A)); }, Ink, 2.2);
	Arc(0.0, 1.0, [&](double A) {
		const double T = FMath::RadiansToDegrees(A);
		return FMath::Lerp(FMath::Lerp(Middle + FVector2D(-6.0, 12.0) * S, Middle + FVector2D(14.0, 10.0) * S, T), FMath::Lerp(Middle + FVector2D(14.0, 10.0) * S, Middle + FVector2D(27.0, -27.0) * S, T), T);
	}, Accent, 2.6);
	Paint.Text(Layer, MenuWidgetsPrivate::GameName, FVector2D(MenuWidgetsPrivate::NameAt * S, 10.0 * S), MenuWidgetsPrivate::NameFont(Scale), FLinearColor::White);
	return Layer + 1;
}
