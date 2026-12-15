#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SMenuItem;
class UGameUiSubsystem;

enum class EMenuPage : uint8
{
	None,
	Launch,
	Missions,
	Flights,
	Save,
	Settings,
	Credits,
	Question,
};

// The main menu, or over a running game the pause menu: the logo and the entries on the left, the
// chosen page beside them. Arrows and Enter work everywhere, Esc goes back.
class PLANETSIM_API SGameMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SGameMenu) : _Ui(nullptr), _InGame(false) {}
		SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
		SLATE_ARGUMENT(bool, InGame)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void Open(EMenuPage InPage, int32 Tab = 0);
	// By the names PsMenu takes; false if there is no such page.
	bool OpenByName(const FString& Name);
	// One step back: to no page, and from there out of the pause menu.
	void Back();
	// Asks before something is lost.
	void Ask(const FString& Question, const FString& Detail, const FString& Yes, TFunction<void()> Action);

	EMenuPage GetPage() const { return Page; }
	TArray<FString> GetEntries() const;
	// After a save came or went.
	void RefreshEntries();
	// Does what a click on that entry does.
	bool Choose(const FString& Entry);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, double Time, float DeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual FNavigationReply OnNavigation(const FGeometry&, const FNavigationEvent&) override { return FNavigationReply::Stop(); }
	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override { return FCursorReply::Cursor(EMouseCursor::Default); }

private:
	void MakeEntries();
	void AddEntry(const FString& Text, const FString& Note, EMenuPage Opens, TFunction<void()> Action);
	void ShowPage(const TSharedRef<SWidget>& Content, const FString& Title, const FString& Line);
	// Leaves the scene for another one; a flight is saved first.
	void Leave(TFunction<void()> Where);
	FString FootLine() const;

	TWeakObjectPtr<UGameUiSubsystem> Ui;
	bool bInGame = false;
	EMenuPage Page = EMenuPage::None;

	TSharedPtr<SVerticalBox> Column;
	TArray<TSharedPtr<SMenuItem>> Entries;
	TSharedPtr<SBox> PageBox, Logo, Foot;
	double Age = 0.0;      // s since it came up
	double PageAge = 0.0;  // s since the page did
	float Shade = 0.0f;    // 0: only the entries, 1: a page
	bool bWantsFocus = true;
	bool bFocusPage = false;
};
