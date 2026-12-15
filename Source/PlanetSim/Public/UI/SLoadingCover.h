#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

// Hides a change of scene: where the trip goes, with a picture and something worth knowing.
class PLANETSIM_API SLoadingCover : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoadingCover) : _Picture(nullptr) {}
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, Line)
		SLATE_ARGUMENT(const FSlateBrush*, Picture)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetShown(float InShown) { Shown = InShown; }
	float GetShown() const { return Shown; }
	// 0..1 along the line at the bottom; it only moves forwards.
	void SetProgress(float InProgress) { Progress = FMath::Max(Progress, InProgress); }

	virtual void Tick(const FGeometry& Geometry, double Time, float DeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override { return FCursorReply::Cursor(EMouseCursor::None); }

	static TConstArrayView<const TCHAR*> Tips();

private:
	const FSlateBrush* Picture = nullptr;
	float Shown = 0.0f;
	float Progress = 0.0f;
	float ShownProgress = 0.0f;
	double Age = 0.0;
};
