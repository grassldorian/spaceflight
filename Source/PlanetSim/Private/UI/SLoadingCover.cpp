#include "UI/SLoadingCover.h"

#include "Rendering/DrawElements.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#include "UI/MenuWidgets.h"

TConstArrayView<const TCHAR*> SLoadingCover::Tips()
{
	static const TCHAR* List[] = {
		TEXT("Low orbit needs about 4.3 km/s of delta-v: 3.4 to stay up, the rest lost to gravity and air."),
		TEXT("Raise your orbit by burning prograde on the opposite side of it."),
		TEXT("Start turning east soon after liftoff. Earth's spin gives you 180 m/s there for free."),
		TEXT("A heat shield only works if it points forwards. Set SAS to retrograde before reentry."),
		TEXT("An engine bell made for vacuum is too wide for sea level: the flow tears off its wall."),
		TEXT("The transfer window to Mars comes round every 26 months. In this game one opens in December 2026."),
		TEXT("The Moon's gravity is a sixth of Earth's, and there is no air to brake with: keep fuel for the way down."),
		TEXT("Arm the parachute early: it waits until you are below 3 km and slower than 300 m/s."),
		TEXT("Time warp beyond 4x runs on rails: no thrust, and no air."),
		TEXT("The weather is worked out from the date and the place, so the same moment always has the same clouds."),
		TEXT("Hydrogen gives the most push per kilogram, and needs the largest tanks."),
		TEXT("Burning at the lowest point of an orbit changes its energy the most."),
	};
	return List;
}

void SLoadingCover::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimUi;
	Picture = InArgs._Picture;
	SetCanTick(true);
	const TConstArrayView<const TCHAR*> All = Tips();
	const FString Tip = InArgs._Title.IsEmpty() ? FString() : FString(All[FMath::RandHelper(All.Num())]);
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).Visibility(InArgs._Title.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
			[
				SNew(SGameLogo).Scale(1.3f)
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(96.0f, 0.0f, 96.0f, 92.0f)
		[
			SNew(SVerticalBox).Visibility(InArgs._Title.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight()[Text(InArgs._Line.ToUpper(), EFace::TextMedium, 14.0f, Accent, 160)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 10.0f)[Text(InArgs._Title.ToUpper(), EFace::TitleStrong, 64.0f, FLinearColor::White, 20)]
			+ SVerticalBox::Slot().AutoHeight()[Wrapped(Tip, 760.0f, 15.0f, Fade(Ink, 0.75f))]
		]
	];
}

void SLoadingCover::Tick(const FGeometry& Geometry, double Time, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, Time, DeltaTime);
	const float Step = FMath::Min(DeltaTime, 0.05f);  // loading itself is one long frame
	Age += Step;
	ShownProgress = FMath::FInterpTo(ShownProgress, Progress, Step, 5.0f);
}

int32 SLoadingCover::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	const FVector2D Size(Geometry.GetLocalSize());
	auto Box = [&](int32 On, const FVector2D& At, const FVector2D& Wide, const FSlateBrush* Brush, const FLinearColor& Color) {
		FSlateDrawElement::MakeBox(Out, On, Geometry.ToPaintGeometry(FVector2f(Wide), FSlateLayoutTransform(FVector2f(At))), Brush, ESlateDrawEffect::None, Color);
	};
	Box(Layer, FVector2D::ZeroVector, Size, White(), FLinearColor(0.0012f, 0.0016f, 0.0024f, Shown));
	if (Picture && Picture->ImageSize.X > 0.0f)
	{
		// Fills the screen, coming closer very slowly.
		const double Scale = FMath::Max(Size.X / Picture->ImageSize.X, Size.Y / Picture->ImageSize.Y) * (1.02 + 0.006 * FMath::Min(Age, 12.0));
		const FVector2D Wide = FVector2D(Picture->ImageSize) * Scale;
		Out.PushClip(FSlateClippingZone(Geometry));
		Box(Layer + 1, 0.5 * (Size - Wide), Wide, Picture, FLinearColor(0.8f, 0.8f, 0.8f, Shown));
		Out.PopClip();
		TArray<FSlateGradientStop> Stops;
		Stops.Emplace(FVector2D(0.0, 0.0), Fade(Night, 0.25f * Shown));
		Stops.Emplace(FVector2D(0.0, 0.45 * Size.Y), Fade(Night, 0.12f * Shown));
		Stops.Emplace(FVector2D(0.0, Size.Y), Fade(Night, 0.94f * Shown));
		FSlateDrawElement::MakeGradient(Out, Layer + 2, Geometry.ToPaintGeometry(), Stops, Orient_Horizontal, ESlateDrawEffect::None);
	}
	const FVector2D Line(96.0, Size.Y - 60.0);
	const double Long = Size.X - 192.0;
	Box(Layer + 3, Line, FVector2D(Long, 2.0), White(), FLinearColor(1.0f, 1.0f, 1.0f, 0.12f * Shown));
	Box(Layer + 4, Line, FVector2D(Long * ShownProgress, 2.0), White(), Fade(Accent, Shown));
	FWidgetStyle Faded = Style;
	Faded.BlendColorAndOpacityTint(FLinearColor(1.0f, 1.0f, 1.0f, Shown));
	return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 5, Faded, bParentEnabled);
}
