#include "UI/SGameMenu.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#include "Astro/Time.h"
#include "EngineLab/EngineLabDirector.h"
#include "EngineLab/EngineTestDirector.h"
#include "Flight/PlanetSimGameMode.h"
#include "Flight/SavedFlights.h"
#include "Hangar/HangarDirector.h"
#include "UI/GameUiSubsystem.h"
#include "UI/MenuDirector.h"
#include "UI/MenuPages.h"
#include "UI/MenuWidgets.h"
#include "Universe/UniverseDirector.h"

namespace GameMenuPrivate
{
	constexpr float Left = 96.0f;
	constexpr float ColumnWidth = 400.0f;
	constexpr float PageLeft = 560.0f;

	template <typename TActor>
	TActor* Find(const UGameUiSubsystem* Ui)
	{
		if (UWorld* World = Ui ? Ui->GetWorld() : nullptr)
		{
			for (TActorIterator<TActor> It(World); It; ++It)
			{
				return *It;
			}
		}
		return nullptr;
	}

	float Smooth(double From, double To, double Value)
	{
		return static_cast<float>(FMath::SmoothStep(From, To, Value));
	}
}

void SGameMenu::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimUi;
	using namespace GameMenuPrivate;
	Ui = InArgs._Ui;
	bInGame = InArgs._InGame;
	SetCanTick(true);
	const TSharedRef<SWidget> Behind = bInGame ? StaticCastSharedRef<SWidget>(SNew(SBackgroundBlur).Visibility(EVisibility::HitTestInvisible)
		.BlurStrength_Lambda([this]() { return 9.0f * Smooth(0.0, 0.25, Age); })) : SNullWidget::NullWidget;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[Behind]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(Left - 8.0f, 78.0f, 0.0f, 0.0f)
		[
			SAssignNew(Logo, SBox)[SNew(SGameLogo).Scale(1.25f)]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(Left, 248.0f, 0.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(ColumnWidth)[SAssignNew(Column, SVerticalBox)]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(Left, 0.0f, 0.0f, 56.0f)
		[
			SAssignNew(Foot, SBox).WidthOverride(ColumnWidth + 40.0f)
			[
				SNew(STextBlock).Font(Font(EFace::Text, 12.0f)).ColorAndOpacity(Dim).WrapTextAt(ColumnWidth + 20.0f).LineHeightPercentage(1.2f)
				.Text_Lambda([this]() { return FText::FromString(FootLine()); })
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(PageLeft, 88.0f, 0.0f, 56.0f)
		[
			SAssignNew(PageBox, SBox).WidthOverride(PlanetSimPages::Width).Visibility(EVisibility::SelfHitTestInvisible)
			.RenderTransform_Lambda([this]() { return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2f(26.0f * (1.0f - Smooth(0.0, 0.28, PageAge)), 0.0f))); })
		]
	];
	MakeEntries();
}

void SGameMenu::AddEntry(const FString& Label, const FString& Note, EMenuPage Opens, TFunction<void()> Action)
{
	TSharedPtr<SMenuItem> Item;
	Column->AddSlot().AutoHeight()
	[
		SAssignNew(Item, SMenuItem).Text(Label).Note(Note).Size(27.0f)
		.Selected_Lambda([this, Opens]() { return Opens != EMenuPage::None && Page == Opens; })
		.Action([this, Opens, Action]() {
			if (Action)
			{
				Action();
			}
			else
			{
				Open(Opens);
			}
		})
	];
	Item->SetRenderOpacity(0.0f);
	Entries.Add(Item);
}

void SGameMenu::MakeEntries()
{
	UGameUiSubsystem* U = Ui.Get();
	if (!U)
	{
		return;
	}
	const EGamePlace Place = U->GetPlace();
	const TArray<FSavedFlight> Saves = PlanetSimSaves::List();
	if (!bInGame)
	{
		if (Saves.Num() > 0)
		{
			const FString Newest = Saves[0].Name;
			AddEntry(TEXT("Continue"), PlanetSimUi::CraftTitle(Saves[0].Craft), EMenuPage::None, [this, Newest]() { Ui->LoadFlight(Newest); });
		}
		AddEntry(TEXT("Launch"), FString(), EMenuPage::Launch, nullptr);
		AddEntry(TEXT("Missions"), FString(), EMenuPage::Missions, nullptr);
		if (Saves.Num() > 0)
		{
			AddEntry(TEXT("Flights"), FString::FromInt(Saves.Num()), EMenuPage::Flights, nullptr);
		}
		AddEntry(TEXT("Hangar"), FString(), EMenuPage::None, [this]() {
			const AUniverseDirector* Universe = GameMenuPrivate::Find<AUniverseDirector>(Ui.Get());
			APlanetSimGameMode::TravelToHangar(Ui.Get(), Universe ? Universe->LaunchCraftName : FString());
		});
		AddEntry(TEXT("Engine Lab"), FString(), EMenuPage::None, [this]() { APlanetSimGameMode::TravelToEngineLab(Ui.Get()); });
		AddEntry(TEXT("Settings"), FString(), EMenuPage::Settings, nullptr);
		AddEntry(TEXT("Credits"), FString(), EMenuPage::Credits, nullptr);
	}
	else
	{
		AddEntry(TEXT("Resume"), FString(), EMenuPage::None, [this]() { Ui->Close(); });
		if (Place == EGamePlace::Flight)
		{
			AddEntry(TEXT("Save flight"), FString(), EMenuPage::Save, nullptr);
			if (Saves.Num() > 0)
			{
				AddEntry(TEXT("Load flight"), FString(), EMenuPage::Flights, nullptr);
			}
			AddEntry(TEXT("Back to the pad"), FString(), EMenuPage::None, [this]() {
				Ask(TEXT("Back to the pad?"), TEXT("This flight ends. The autosave keeps it as it is now."), TEXT("Back to the pad"), [this]() {
					UGameUiSubsystem* Open = Ui.Get();  // the menu goes before it happens
					Open->Autosave([Open]() {
						AUniverseDirector* Universe = GameMenuPrivate::Find<AUniverseDirector>(Open);
						Open->Close();
						if (Universe)
						{
							Universe->RelaunchCraft();
						}
					});
				});
			});
			AddEntry(TEXT("Hangar"), FString(), EMenuPage::None, [this]() {
				Leave([this]() {
					const AUniverseDirector* Universe = GameMenuPrivate::Find<AUniverseDirector>(Ui.Get());
					APlanetSimGameMode::TravelToHangar(Ui.Get(), Universe ? Universe->LaunchCraftName : FString());
				});
			});
		}
		else if (Place == EGamePlace::EngineLab)
		{
			AddEntry(TEXT("Hangar"), FString(), EMenuPage::None, [this]() {
				if (AEngineLabDirector* Lab = GameMenuPrivate::Find<AEngineLabDirector>(Ui.Get()))
				{
					Lab->Leave(true);
				}
			});
		}
		else if (Place == EGamePlace::TestStand)
		{
			AddEntry(TEXT("Engine Lab"), FString(), EMenuPage::None, [this]() {
				if (AEngineTestDirector* Test = GameMenuPrivate::Find<AEngineTestDirector>(Ui.Get()))
				{
					Test->BackToLab();
				}
			});
		}
		AddEntry(TEXT("Settings"), FString(), EMenuPage::Settings, nullptr);
		AddEntry(TEXT("Main menu"), FString(), EMenuPage::None, [this]() {
			Leave([this]() {
				if (AEngineLabDirector* Lab = GameMenuPrivate::Find<AEngineLabDirector>(Ui.Get()))
				{
					Lab->Leave(false);
				}
				else
				{
					APlanetSimGameMode::TravelToMenu(Ui.Get());
				}
			});
		});
	}
	AddEntry(TEXT("Quit"), FString(), EMenuPage::None, [this]() {
		Ask(TEXT("Leave the game?"), Ui.IsValid() && Ui->WantsAutosave() ? TEXT("The autosave keeps this flight.") : TEXT(""), TEXT("Quit"), [this]() {
			Ui->Autosave();
			Ui->Quit();
		});
	});
}

void SGameMenu::RefreshEntries()
{
	Column->ClearChildren();
	Entries.Reset();
	MakeEntries();
}

void SGameMenu::Leave(TFunction<void()> Where)
{
	const AHangarDirector* Hangar = GameMenuPrivate::Find<AHangarDirector>(Ui.Get());
	if (Hangar && Hangar->HasUnsavedChanges())
	{
		Ask(TEXT("Leave without saving?"), TEXT("The craft has changes that aren't saved."), TEXT("Leave"), MoveTemp(Where));
		return;
	}
	Ui->Autosave();
	Where();
}

TArray<FString> SGameMenu::GetEntries() const
{
	TArray<FString> Names;
	for (const TSharedPtr<SMenuItem>& Entry : Entries)
	{
		Names.Add(Entry->GetText());
	}
	return Names;
}

bool SGameMenu::Choose(const FString& Entry)
{
	const TSharedPtr<SMenuItem>* Found = Entries.FindByPredicate([&Entry](const TSharedPtr<SMenuItem>& Each) { return Each->GetText() == Entry; });
	if (!Found)
	{
		return false;
	}
	const TSharedPtr<SMenuItem> Item = *Found;  // the menu may go while it acts
	Item->Activate();
	return true;
}

FString SGameMenu::FootLine() const
{
	const AUniverseDirector* Universe = GameMenuPrivate::Find<AUniverseDirector>(Ui.Get());
	if (!Universe)
	{
		return FString();
	}
	const astro::CalendarDate Date = astro::CalendarFromSecondsSinceJ2000(Universe->GetUniversalTime());
	static const TCHAR* Months[] = {TEXT("January"), TEXT("February"), TEXT("March"), TEXT("April"), TEXT("May"), TEXT("June"), TEXT("July"), TEXT("August"), TEXT("September"),
		TEXT("October"), TEXT("November"), TEXT("December")};
	const FString When = FString::Printf(TEXT("%d %s %d, %02d:%02d UTC"), Date.day, Months[FMath::Clamp(Date.month - 1, 0, 11)], Date.year, Date.hour, Date.minute);
	const AMenuDirector* Scene = bInGame ? nullptr : GameMenuPrivate::Find<AMenuDirector>(Ui.Get());
	const FString Where = Scene ? FString(AMenuDirector::SceneName(Scene->GetScene())) : bInGame ? PlanetSimSaves::DescribeSituation(*Universe) : FString();
	return Where.IsEmpty() ? When : Where + TEXT("\n") + When;
}

// --- Pages ------------------------------------------------------------------------------

void SGameMenu::ShowPage(const TSharedRef<SWidget>& Content, const FString& Title, const FString& Line)
{
	using namespace PlanetSimUi;
	PageAge = 0.0;
	PageBox->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Text(Title.ToUpper(), EFace::TitleStrong, 46.0f, FLinearColor::White, 20)]
		+ SVerticalBox::Slot().AutoHeight().Padding(2.0f, 0.0f, 0.0f, 26.0f)[Text(Line, EFace::Text, 15.0f, Dim)]
		+ SVerticalBox::Slot().FillHeight(1.0f)[Content]);
}

void SGameMenu::Open(EMenuPage InPage, int32 Tab)
{
	UGameUiSubsystem* U = Ui.Get();
	if (!U)
	{
		return;
	}
	if (InPage == Page && Tab == 0 && InPage != EMenuPage::None)
	{
		return;
	}
	Page = InPage;
	bFocusPage = SMenuControl::bByKeys || InPage == EMenuPage::Save;  // a name can be typed at once
	switch (InPage)
	{
	case EMenuPage::None:
		PageBox->SetContent(SNullWidget::NullWidget);
		break;
	case EMenuPage::Launch:
		ShowPage(PlanetSimPages::Launch(*U, *this), TEXT("Launch"), TEXT("Choose a rocket and the time of day. The hangar builds new ones."));
		break;
	case EMenuPage::Missions:
		ShowPage(PlanetSimPages::Missions(*U, *this), TEXT("Missions"), TEXT("Flights that start where it gets interesting."));
		break;
	case EMenuPage::Flights:
		ShowPage(PlanetSimPages::Flights(*U, *this), TEXT("Saved flights"), TEXT("Newest first. The quicksave and the autosave are overwritten each time."));
		break;
	case EMenuPage::Save:
		ShowPage(PlanetSimPages::Save(*U, *this), TEXT("Save flight"), TEXT("Keeps every vessel, the clock and your plans."));
		break;
	case EMenuPage::Settings:
		ShowPage(PlanetSimPages::Settings(*U, *this, Tab), TEXT("Settings"), TEXT("Everything is applied and saved at once."));
		break;
	case EMenuPage::Credits:
		ShowPage(PlanetSimPages::Credits(), TEXT("Credits"), TEXT("The Solar System, as measured by others."));
		break;
	default:
		break;
	}
}

bool SGameMenu::OpenByName(const FString& Name)
{
	const TTuple<const TCHAR*, EMenuPage, int32> Names[] = {{TEXT("none"), EMenuPage::None, 0}, {TEXT("launch"), EMenuPage::Launch, 0}, {TEXT("missions"), EMenuPage::Missions, 0},
		{TEXT("flights"), EMenuPage::Flights, 0}, {TEXT("save"), EMenuPage::Save, 0}, {TEXT("settings"), EMenuPage::Settings, 0}, {TEXT("display"), EMenuPage::Settings, 1},
		{TEXT("sound"), EMenuPage::Settings, 2}, {TEXT("controls"), EMenuPage::Settings, 3}, {TEXT("stick"), EMenuPage::Settings, 4}, {TEXT("credits"), EMenuPage::Credits, 0}};
	for (const auto& Each : Names)
	{
		if (Name.Equals(Each.Get<0>(), ESearchCase::IgnoreCase))
		{
			Open(Each.Get<1>(), Each.Get<2>());
			return true;
		}
	}
	return false;
}

void SGameMenu::Back()
{
	PlanetSimUi::Play(PlanetSimUi::ESound::Back);
	if (Page != EMenuPage::None)
	{
		Open(EMenuPage::None);
		bWantsFocus = true;
	}
	else if (bInGame && Ui.IsValid())
	{
		Ui->Close();
	}
}

void SGameMenu::Ask(const FString& Question, const FString& Detail, const FString& Yes, TFunction<void()> Action)
{
	Page = EMenuPage::Question;
	bFocusPage = true;  // Enter answers it, however it was asked
	ShowPage(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 14.0f, 0.0f)[SNew(SMenuButton).Text(FText::FromString(Yes)).Strong(true).Action(MoveTemp(Action))]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SMenuButton).Text(FText::FromString(TEXT("Stay"))).Action([this]() { Back(); })]
		], Question, Detail);
}

// --- Input and looks --------------------------------------------------------------------

void SGameMenu::Tick(const FGeometry& Geometry, double Time, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, Time, DeltaTime);
	const float Step = FMath::Min(DeltaTime, 0.05f);
	if (!Ui.IsValid() || !Ui->IsCovered() || Age > 0.0)
	{
		Age += Step;
	}
	else
	{
		Age = 0.0;  // behind the loading screen: it comes up when that goes
	}
	PageAge += Step;
	Shade = FMath::FInterpTo(Shade, Page == EMenuPage::None ? 0.0f : 1.0f, Step, 9.0f);
	// They come up one after the other.
	Logo->SetRenderOpacity(GameMenuPrivate::Smooth(0.0, 0.5, Age));
	Foot->SetRenderOpacity(0.8f * GameMenuPrivate::Smooth(0.2, 0.9, Age));
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		Entries[Index]->SetRenderOpacity(GameMenuPrivate::Smooth(0.05 * Index, 0.05 * Index + 0.3, Age));
	}
	PageBox->SetRenderOpacity(GameMenuPrivate::Smooth(0.0, 0.22, PageAge));
	FSlateApplication& Slate = FSlateApplication::Get();
	if (bWantsFocus && Entries.Num() > 0)
	{
		bWantsFocus = false;
		Slate.SetAllUserFocus(Entries[0], EFocusCause::SetDirectly);
	}
	if (bFocusPage && PageAge > 0.05)
	{
		// Chosen with the keyboard: on to the page's first control.
		bFocusPage = false;
		TSharedPtr<SWidget> First;
		TFunction<void(const TSharedRef<SWidget>&)> Look = [&First, &Look](const TSharedRef<SWidget>& Widget) {
			if (First || !Widget->GetVisibility().IsVisible())
			{
				return;
			}
			if (Widget->SupportsKeyboardFocus() && Widget->IsEnabled())
			{
				First = Widget;
				return;
			}
			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				Look(Children->GetChildAt(Index));
			}
		};
		Look(PageBox.ToSharedRef());
		if (First)
		{
			Slate.SetAllUserFocus(First, EFocusCause::Navigation);
		}
	}
}

FReply SGameMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Tilde || Key == EKeys::F11 || (Key == EKeys::Enter && Event.IsAltDown()))
	{
		return FReply::Unhandled();  // the console and full screen
	}
	if ((Key == EKeys::Escape || Key == EKeys::F10 || Key == EKeys::Gamepad_FaceButton_Right) && !Event.IsRepeat())
	{
		Back();
		return FReply::Handled();
	}
	if (Key == EKeys::Up || Key == EKeys::Down)
	{
		// Nothing has the focus (a click beside the controls): start at the top.
		SMenuControl::bByKeys = true;
		if (HasKeyboardFocus() && Entries.Num() > 0)
		{
			return FReply::Handled().SetUserFocus(Entries[0].ToSharedRef(), EFocusCause::Navigation);
		}
	}
	// Everything else ends here: the game behind mustn't hear it.
	return FReply::Handled();
}

FReply SGameMenu::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
}

FReply SGameMenu::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!Event.GetCursorDelta().IsNearlyZero())
	{
		SMenuControl::bByKeys = false;
	}
	return FReply::Handled();
}

int32 SGameMenu::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace PlanetSimUi;
	using namespace GameMenuPrivate;
	const FVector2D Size(Geometry.GetLocalSize());
	const float Shown = Smooth(0.0, 0.4, Age);
	auto Across = [&](int32 On, double From, double To, float Start, float End) {
		TArray<FSlateGradientStop> Stops;
		Stops.Emplace(FVector2D(0.0, 0.0), Fade(Night, Start * Shown));
		Stops.Emplace(FVector2D(To - From, 0.0), Fade(Night, End * Shown));
		FSlateDrawElement::MakeGradient(Out, On, Geometry.ToPaintGeometry(FVector2f(To - From, Size.Y), FSlateLayoutTransform(FVector2f(From, 0.0))), Stops, Orient_Vertical,
			ESlateDrawEffect::None);
	};
	if (bInGame)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(), White(), ESlateDrawEffect::None, Fade(Night, 0.45f * Shown));
	}
	const double Edge = FMath::Lerp(760.0, FMath::Max(Size.X, 1000.0), static_cast<double>(Shade));
	const float Dark = FMath::Lerp(0.80f, 0.90f, Shade);
	Across(Layer + 1, 0.0, 0.5 * Edge, Dark, FMath::Lerp(0.5f, 0.86f, Shade));
	Across(Layer + 1, 0.5 * Edge, Edge, FMath::Lerp(0.5f, 0.86f, Shade), FMath::Lerp(0.0f, 0.62f, Shade));
	return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 2, Style, bParentEnabled);
}
