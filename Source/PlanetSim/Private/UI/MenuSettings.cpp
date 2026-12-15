// The menu's settings page: graphics, display, sound, controls and the flight stick.
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "RHI.h"
#include "Scalability.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

#include "Flight/GameSettings.h"
#include "Flight/KeyBindings.h"
#include "Flight/QualitySettings.h"
#include "UI/GameUiSubsystem.h"
#include "UI/MenuDirector.h"
#include "UI/MenuPages.h"
#include "UI/MenuWidgets.h"
#include "UI/PanelWidgets.h"
#include "UI/SGameMenu.h"

namespace MenuSettingsPrivate
{
	using namespace PlanetSimUi;

	constexpr double KeepSeconds = 12.0;  // a new window has to be confirmed in that time

	// The engine's own settings: only in a game of one's own, never in the editor.
	UGameUserSettings* Screen()
	{
		return GEngine && !GIsEditor && !PlanetSimSettings::IsScreenshotRun() ? GEngine->GetGameUserSettings() : nullptr;
	}

	void SaveScreen(UGameUserSettings& User)
	{
		User.ScalabilityQuality = Scalability::GetQualityLevels();  // the presets' (Flight/QualitySettings), not what it had read
		User.SaveSettings();
	}

	void Change(TFunctionRef<void(FPlanetSimSettings&)> Do)
	{
		FPlanetSimSettings Settings = PlanetSimSettings::Get();
		Do(Settings);
		PlanetSimSettings::Set(Settings);
	}

	struct FWindow
	{
		EWindowMode::Type Mode = EWindowMode::WindowedFullscreen;
		FIntPoint Size = FIntPoint(1920, 1080);
		bool operator==(const FWindow& Other) const = default;
	};

	class SSettingsPage : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSettingsPage) : _Tab(0) {}
			SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
			SLATE_ARGUMENT(int32, Tab)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Ui = InArgs._Ui;
			SetCanTick(true);
			const TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
			static const TCHAR* Names[] = {TEXT("Graphics"), TEXT("Display"), TEXT("Sound"), TEXT("Controls"), TEXT("Flight stick")};
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
			{
				Tabs->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 18.0f, 0.0f)
				[
					SNew(SMenuItem).Text(Names[Index]).Size(20.0f).Selected_Lambda([this, Index]() { return Tab == Index; }).Action([this, Index]() { Show(Index); })
				];
			}
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Tabs]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 16.0f)
				[
					SNew(SBox).HeightOverride(1.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.10f))]
				]
				+ SVerticalBox::Slot().FillHeight(1.0f)[SAssignNew(Body, SBox)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 0.0f)[SNew(SBox).HeightOverride(44.0f)[Text([this]() { return Note; }, EFace::Text, 14.0f, Dim)]]
			];
			Show(InArgs._Tab);
		}

		virtual ~SSettingsPage() override
		{
			// Left without an answer: as if the time had run out.
			if (Trial.IsSet())
			{
				Use(Before);
			}
		}

		virtual void Tick(const FGeometry& Geometry, double Time, float DeltaTime) override
		{
			SCompoundWidget::Tick(Geometry, Time, DeltaTime);
			if (Trial.IsSet() && FPlatformTime::Seconds() > TrialEnds)
			{
				Answer(false);
			}
		}

	private:
		void Show(int32 InTab)
		{
			Tab = InTab;
			Note.Reset();
			Body->SetContent(Tab == 0 ? Graphics() : Tab == 1 ? Display() : Tab == 2 ? Sound() : Tab == 3 ? Controls() : FlightStick());
		}

		TFunction<void()> Say(const FString& What)
		{
			return [this, What]() { Note = What; };
		}

		TSharedRef<SWidget> Row(const FString& Name, const TSharedRef<SWidget>& Control, TFunction<FString()> After = nullptr)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(230.0f)[Text(Name, EFace::Text, 16.0f, Ink)]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(340.0f)[Control]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(18.0f, 0.0f, 0.0f, 0.0f)[After ? Text(After, EFace::Text, 13.0f, Dim) : SNullWidget::NullWidget];
		}

		static void Put(const TSharedRef<SVerticalBox>& Rows, const TSharedRef<SWidget>& Widget, float Below = 5.0f)
		{
			Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, Below)[Widget];
		}

		TSharedRef<SWidget> Switch(const FString& What, TFunction<bool()> Get, TFunction<void(bool)> Set)
		{
			return SNew(SMenuChoice).Options({TEXT("Off"), TEXT("On")}).Get([Get]() { return Get() ? 1 : 0; }).Set([Set](int32 To) { Set(To != 0); }).Lit(Say(What));
		}

		// --- Graphics ---------------------------------------------------------------------

		TSharedRef<SWidget> Graphics()
		{
			const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
			TArray<FString> Levels;
			for (int32 Level = 0; Level < 4; ++Level)
			{
				Levels.Add(PlanetSimQuality::LevelName(Level));
			}
			Put(Rows, Row(TEXT("Preset"), SNew(SMenuChoice).Options(Levels).Get([]() { return PlanetSimQuality::GetLevel(); })
				.Set([](int32 To) { PlanetSimQuality::SetLevel(To); })
				.Lit(Say(TEXT("Sets everything below. Medium is made for 60 frames a second on a GTX 1060; High and Epic need a far faster card."))),
				[]() { return PlanetSimQuality::IsCustom() ? FString(TEXT("with changes")) : FString(); }), 18.0f);
			Put(Rows, Row(TEXT("Resolution"), SNew(SMenuSlider).Low(50.0f).High(100.0f).Step(5.0f)
				.Show([](float Value) { return FString::Printf(TEXT("%.0f %%"), Value); })
				.Get([]() { return static_cast<float>(PlanetSimQuality::GetLevel(EQualityOption::Resolution)); })
				.Set([](float To) { PlanetSimQuality::SetOwn(EQualityOption::Resolution, FMath::RoundToInt32(To)); })
				.Lit(Say(TEXT("How much of the screen's resolution the 3D picture is drawn at. The strongest way to a higher frame rate."))), Changed(EQualityOption::Resolution)));
			auto Option = [&](const TCHAR* Name, EQualityOption Which, const TCHAR* What) {
				Put(Rows, Row(Name, SNew(SMenuChoice).Options(Levels).Get([Which]() { return PlanetSimQuality::GetLevel(Which); })
					.Set([Which](int32 To) { PlanetSimQuality::SetOwn(Which, To == PlanetSimQuality::PresetLevel(Which, PlanetSimQuality::GetLevel()) ? -1 : To); }).Lit(Say(What)), Changed(Which)));
			};
			Option(TEXT("Clouds"), EQualityOption::Clouds, TEXT("How finely the clouds and their shadows are traced. Costs the most on the ground under a cloudy sky."));
			Option(TEXT("Shadows"), EQualityOption::Shadows, TEXT("Sharper shadows, farther away."));
			Option(TEXT("Effects"), EQualityOption::Effects, TEXT("Plumes, reentry plasma, aurora; heat haze from High on."));
			Option(TEXT("Textures"), EQualityOption::Textures, TEXT("Needs graphics memory, hardly any speed: 6 GB are enough for High."));
			Option(TEXT("Landscape"), EQualityOption::Landscape, TEXT("Boulders and plants, and how far away details are drawn."));
			Put(Rows, Row(TEXT("Smoothing"), SNew(SMenuChoice).Options({TEXT("TAA"), TEXT("TSR")}).Get([]() { return PlanetSimQuality::GetLevel(EQualityOption::AntiAliasing); })
				.Set([](int32 To) { PlanetSimQuality::SetOwn(EQualityOption::AntiAliasing, To == PlanetSimQuality::PresetLevel(EQualityOption::AntiAliasing, PlanetSimQuality::GetLevel()) ? -1 : To); })
				.Lit(Say(TEXT("TAA is fast. TSR is sharper, above all below full resolution, and takes 2 to 4 ms on a GTX 1060."))), Changed(EQualityOption::AntiAliasing)), 18.0f);
			if (UGameUserSettings* User = Screen())
			{
				Put(Rows, Row(TEXT("V-sync"), Switch(TEXT("Waits for the screen: no torn pictures, but a little delay."), [User]() { return User->IsVSyncEnabled(); }, [User](bool bOn) {
					User->SetVSyncEnabled(bOn);
					if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
					{
						Variable->Set(bOn ? 1 : 0, ECVF_SetByGameSetting);
					}
					SaveScreen(*User);
				})));
				static const float Limits[] = {0.0f, 30.0f, 60.0f, 90.0f, 120.0f, 144.0f};
				Put(Rows, Row(TEXT("Frame limit"), SNew(SMenuChoice).Options({TEXT("None"), TEXT("30"), TEXT("60"), TEXT("90"), TEXT("120"), TEXT("144")})
					.Get([User]() {
						int32 Nearest = 0;
						for (int32 Index = 1; Index < UE_ARRAY_COUNT(Limits); ++Index)
						{
							Nearest = FMath::Abs(Limits[Index] - User->GetFrameRateLimit()) < 1.0f ? Index : Nearest;
						}
						return Nearest;
					})
					.Set([User](int32 To) {
						User->SetFrameRateLimit(Limits[To]);
						GEngine->SetMaxFPS(Limits[To]);
						SaveScreen(*User);
					}).Lit(Say(TEXT("Keeps the machine cooler and quieter.")))));
			}
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(760.0f)[SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle()) + SScrollBox::Slot()[Rows]]]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Top).Padding(40.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.022f)).Padding(26.0f, 20.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("FRAMES A SECOND, NOW"), EFace::TextMedium, 12.0f, Dim, 120)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 4.0f)
						[
							SNew(STextBlock).Font(Font(EFace::TitleLight, 84.0f)).Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%.0f"), Rate())); })
							.ColorAndOpacity_Lambda([this]() { return FSlateColor(Rate() >= 55.0f ? FLinearColor::White : Rate() >= 28.0f ? FLinearColor(1.0f, 0.72f, 0.36f) : Warning); })
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock).Font(Font(EFace::Text, 14.0f)).WrapTextAt(360.0f).LineHeightPercentage(1.15f)
							.ColorAndOpacity_Lambda([this]() { return FSlateColor(Rate() < 28.0f ? Ink : Dim); })
							.Text_Lambda([this]() { return FText::FromString(Advice()); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 18.0f, 0.0f, 0.0f)[Text(GRHIAdapterName, EFace::Text, 12.0f, Fade(Dim, 0.8f))]
					]
				];
		}

		TFunction<FString()> Changed(EQualityOption Option)
		{
			return [Option]() { return PlanetSimQuality::GetOwn(Option) >= 0 ? FString(TEXT("changed")) : FString(); };
		}

		float Rate() const { return Ui.IsValid() ? Ui->GetFrameRate() : 0.0f; }

		FString Advice() const
		{
			const int32 Level = PlanetSimQuality::GetLevel();
			if (Rate() >= 55.0f)
			{
				return TEXT("Runs smoothly. Measured on the scene behind this page.");
			}
			if (Rate() >= 28.0f)
			{
				return TEXT("Playable. A lower preset or resolution makes it smoother.");
			}
			return Level > 1 ? FString::Printf(TEXT("%s is too much for this graphics card. Choose Medium, or lower the resolution."), PlanetSimQuality::LevelName(Level))
							 : FString(TEXT("Too slow. Lower the resolution first, then the clouds."));
		}

		// --- Display ----------------------------------------------------------------------

		static FWindow Window()
		{
			// What is there now: the command line may have overruled what is saved.
			return FWindow{GSystemResolution.WindowMode, FIntPoint(GSystemResolution.ResX, GSystemResolution.ResY)};
		}

		void Use(const FWindow& To)
		{
			if (UGameUserSettings* User = Screen())
			{
				User->SetFullscreenMode(To.Mode);
				User->SetScreenResolution(To.Size);
				UGameUserSettings::RequestResolutionChange(To.Size.X, To.Size.Y, To.Mode, false);
			}
		}

		void Try(const FWindow& To)
		{
			if (!Trial.IsSet())
			{
				Before = Window();
			}
			Trial = To;
			TrialEnds = FPlatformTime::Seconds() + KeepSeconds;
			Use(To);
		}

		void Answer(bool bKeep)
		{
			if (!Trial.IsSet())
			{
				return;
			}
			Trial.Reset();
			if (!bKeep)
			{
				Use(Before);
			}
			else if (UGameUserSettings* User = Screen())
			{
				User->ConfirmVideoMode();
				SaveScreen(*User);
			}
		}

		TSharedRef<SWidget> Display()
		{
			const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
			if (Screen())
			{
				Put(Rows, Row(TEXT("Window"), SNew(SMenuChoice).Options({TEXT("Window"), TEXT("Borderless"), TEXT("Full screen")})
					.Get([]() { return Window().Mode == EWindowMode::Windowed ? 0 : Window().Mode == EWindowMode::WindowedFullscreen ? 1 : 2; })
					.Set([this](int32 To) {
						FWindow Next = Window();
						Next.Mode = To == 0 ? EWindowMode::Windowed : To == 1 ? EWindowMode::WindowedFullscreen : EWindowMode::Fullscreen;
						if (To == 1)
						{
							Next.Size = Screen()->GetDesktopResolution();
						}
						Try(Next);
					}).Lit(Say(TEXT("Borderless fills the screen and lets other windows come up over it.")))));
				TArray<FIntPoint> Sizes;
				UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes);
				Sizes.AddUnique(Window().Size);
				Sizes.RemoveAll([](const FIntPoint& Size) { return Size.X < 1024 || Size.Y < 576; });
				Sizes.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
				TArray<FString> Names;
				for (const FIntPoint& Size : Sizes)
				{
					Names.Add(FString::Printf(TEXT("%d x %d"), Size.X, Size.Y));
				}
				Put(Rows, Row(TEXT("Size"), SNew(SMenuChoice).Options(Names).Get([Sizes]() { return FMath::Max(Sizes.IndexOfByKey(Window().Size), 0); })
					.Set([this, Sizes](int32 To) {
						FWindow Next = Window();
						Next.Size = Sizes[To];
						Try(Next);
					}).Lit(Say(TEXT("Of the window or the full screen; borderless always has the desktop's.")))), 0.0f);
				Put(Rows, SNew(SBox).HeightOverride(60.0f).VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox).Visibility_Lambda([this]() { return Trial.IsSet() ? EVisibility::Visible : EVisibility::Hidden; })
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(230.0f, 0.0f, 20.0f, 0.0f)
					[
						Text([this]() { return FString::Printf(TEXT("Keep this? Back in %.0f s."), FMath::Max(TrialEnds - FPlatformTime::Seconds(), 0.0)); }, EFace::Text, 15.0f, Ink)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)[SNew(SMenuButton).Text(FText::FromString(TEXT("Keep"))).Strong(true).Action([this]() { Answer(true); })]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SMenuButton).Text(FText::FromString(TEXT("Back"))).Action([this]() { Answer(false); })]
				], 12.0f);
			}
			Put(Rows, Row(TEXT("Field of view"), SNew(SMenuSlider).Low(50.0f).High(110.0f).Step(5.0f).Show([](float Value) { return FString::Printf(TEXT("%.0f°"), Value); })
				.Get([]() { return PlanetSimSettings::Get().FieldOfView; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.FieldOfView = To; }); })
				.Lit(Say(TEXT("In flight, across the screen. Narrow looks like a long lens: the rocket larger, its bend less.")))));
			Put(Rows, Row(TEXT("Head movement"), SNew(SMenuSlider).Low(0.0f).High(1.5f).Step(0.1f).Show([](float Value) { return Value < 0.05f ? FString(TEXT("off")) : FString::Printf(TEXT("%.0f %%"), 100.0f * Value); })
				.Get([]() { return PlanetSimSettings::Get().CockpitMotion; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.CockpitMotion = To; }); })
				.Lit(Say(TEXT("In a cockpit: the head pressed down in turns, the bumps of the runway, the shaking of the jet and the air. Less if it makes you feel sick.")))));
			Put(Rows, Row(TEXT("Interface size"), SNew(SMenuSlider).Low(0.75f).High(1.5f).Step(0.05f).Show([](float Value) { return FString::Printf(TEXT("%.0f %%"), 100.0f * Value); })
				.Get([]() { return PlanetSimSettings::Get().InterfaceScale; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.InterfaceScale = To; }); })
				.Lit(Say(TEXT("Menus and panels. The flight instruments follow the screen's height.")))));
			TArray<FString> Scenes;
			for (int32 Index = 0; Index < static_cast<int32>(EMenuScene::Count); ++Index)
			{
				Scenes.Add(AMenuDirector::SceneName(static_cast<EMenuScene>(Index)));
			}
			Put(Rows, Row(TEXT("Main menu's scene"), SNew(SMenuChoice).Options(Scenes).Get([]() { return PlanetSimSettings::Get().MenuScene; })
				.Set([this](int32 To) {
					Change([To](FPlanetSimSettings& S) { S.MenuScene = To; });
					for (TActorIterator<AMenuDirector> It(Ui->GetWorld()); It; ++It)
					{
						It->ChangeScene(static_cast<EMenuScene>(To));
					}
				}).Lit(Say(TEXT("What is behind the main menu.")))));
			Put(Rows, Row(TEXT("Show frame rate"), Switch(TEXT("Frames a second in the corner of the screen, in every scene."), []() { return PlanetSimSettings::Get().bShowFrameRate; },
				[](bool bOn) { Change([bOn](FPlanetSimSettings& S) { S.bShowFrameRate = bOn; }); })));
			Put(Rows, Row(TEXT("Autosave"), Switch(TEXT("Saves a flight when you leave it for the menu, the hangar or the desktop."), []() { return PlanetSimSettings::Get().bAutosave; },
				[](bool bOn) { Change([bOn](FPlanetSimSettings& S) { S.bAutosave = bOn; }); })));
			return SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle()) + SScrollBox::Slot()[Rows];
		}

		// --- Sound ------------------------------------------------------------------------

		TSharedRef<SWidget> Sound()
		{
			const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
			auto Volume = [&](const TCHAR* Name, float FPlanetSimSettings::*Which, const TCHAR* What) {
				Put(Rows, Row(Name, SNew(SMenuSlider).Low(0.0f).High(1.0f).Step(0.05f).Show([](float Value) { return FString::Printf(TEXT("%.0f %%"), 100.0f * Value); })
					.Get([Which]() { return PlanetSimSettings::Get().*Which; })
					.Set([Which](float To) {
						Change([Which, To](FPlanetSimSettings& S) { S.*Which = To; });
						Play(ESound::Click);
					}).Lit(Say(What))));
			};
			Volume(TEXT("Overall"), &FPlanetSimSettings::MasterVolume, TEXT("Everything."));
			Volume(TEXT("Engines"), &FPlanetSimSettings::EngineVolume, TEXT("The rumble, deep in the air and hardly there in space, and separations and explosions."));
			Volume(TEXT("Air"), &FPlanetSimSettings::AirVolume, TEXT("Wind and reentry."));
			Volume(TEXT("Interface"), &FPlanetSimSettings::InterfaceVolume, TEXT("The menu's own sounds."));
			return Rows;
		}

		// --- Controls ---------------------------------------------------------------------

		TSharedRef<SWidget> Controls()
		{
			const TSharedRef<SVerticalBox> LeftSide = SNew(SVerticalBox), RightSide = SNew(SVerticalBox);
			FString Group;
			int32 Placed = 0;
			for (int32 Index = 0; Index < PlanetSimKeys::Count; ++Index)
			{
				const EPlanetSimKey Key = static_cast<EPlanetSimKey>(Index);
				const PlanetSimKeys::FAction& Action = PlanetSimKeys::Action(Key);
				if (Group != Action.Group)
				{
					Group = Action.Group;
					Placed = Index;
				}
				const TSharedRef<SVerticalBox>& Side = Group == TEXT("Steering") || Group == TEXT("Engines") || Group == TEXT("Vessel") ? LeftSide : RightSide;
				if (Placed == Index)
				{
					Side->AddSlot().AutoHeight().Padding(0.0f, Side->NumSlots() > 0 ? 14.0f : 0.0f, 0.0f, 6.0f)[Text(Group.ToUpper(), EFace::TextMedium, 12.0f, Accent, 140)];
				}
				Side->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(310.0f)[Text(Action.Name, EFace::Text, 15.0f, Ink)]]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SMenuKey).Get([Key]() { return PlanetSimKeys::Label(Key); })
						.Set([this, Key](const FKey& To) {
							if (!PlanetSimKeys::CanUse(To))
							{
								Note = FString::Printf(TEXT("%s can't be used."), *PlanetSimKeys::KeyLabel(To));
								return;
							}
							const EPlanetSimKey Other = PlanetSimKeys::Set(Key, To);
							Note = Other == EPlanetSimKey::Count ? FString() : FString::Printf(TEXT("%s was on that key and is on %s now."), PlanetSimKeys::Action(Other).Name, *PlanetSimKeys::Label(Other));
						})
						.Lit(Say(TEXT("Click, then press the new key. Esc leaves it as it is.")))
					]
				];
			}
			const TSharedRef<SVerticalBox> Mouse = SNew(SVerticalBox);
			Put(Mouse, Row(TEXT("Mouse speed"), SNew(SMenuSlider).Low(0.2f).High(3.0f).Step(0.1f).Show([](float Value) { return FString::Printf(TEXT("%.1f"), Value); })
				.Get([]() { return PlanetSimSettings::Get().MouseSpeed; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.MouseSpeed = To; }); })
				.Lit(Say(TEXT("For turning the camera with the right button held.")))));
			Put(Mouse, Row(TEXT("Mouse up and down"), SNew(SMenuChoice).Options({TEXT("Normal"), TEXT("Turned round")}).Get([]() { return PlanetSimSettings::Get().bInvertMouse ? 1 : 0; })
				.Set([](int32 To) { Change([To](FPlanetSimSettings& S) { S.bInvertMouse = To != 0; }); }).Lit(Say(TEXT("Which way the camera goes when the mouse goes up.")))), 14.0f);
			return SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle())
				+ SScrollBox::Slot()[Mouse]
				+ SScrollBox::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 90.0f, 0.0f)[LeftSide]
					+ SHorizontalBox::Slot().AutoWidth()[RightSide]
				]
				+ SScrollBox::Slot().HAlign(HAlign_Left).Padding(0.0f, 20.0f, 0.0f, 0.0f)
				[
					SNew(SMenuButton).Text(FText::FromString(TEXT("Standard keys"))).IsEnabled_Lambda([]() { return PlanetSimKeys::IsChanged(); }).Action([this]() {
						PlanetSimKeys::Reset();
						Note = TEXT("Every key is back where it was.");
					})
				];
		}

		// --- Flight stick -----------------------------------------------------------------

		TSharedRef<SWidget> FlightStick()
		{
			const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox), Buttons = SNew(SVerticalBox);
			Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[Text([]() {
				const PlanetSimStick::FReading Stick = PlanetSimStick::Read();
				return Stick.bConnected ? Stick.Name : PlanetSimSettings::Get().bStick ? FString(TEXT("No flight stick found. Plug one in: the game keeps looking.")) : FString(TEXT("Not used."));
			}, EFace::TextMedium, 17.0f, Ink)];
			Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 16.0f)[Text([]() {
				const PlanetSimStick::FReading Stick = PlanetSimStick::Read();
				if (!Stick.bConnected)
				{
					return FString(TEXT(" "));
				}
				const FVector Now = PlanetSimStick::Steering(Stick, PlanetSimSettings::Get());
				const float Lever = PlanetSimStick::Throttle(Stick, PlanetSimSettings::Get());
				return FString::Printf(TEXT("Nose %s %.0f %%    wing %s %.0f %%    rudder %s %.0f %%    %s"), Now.X < 0.0 ? TEXT("down") : TEXT("up"), 100.0 * FMath::Abs(Now.X),
					Now.Y < 0.0 ? TEXT("left") : TEXT("right"), 100.0 * FMath::Abs(Now.Y), Now.Z < 0.0 ? TEXT("left") : TEXT("right"), 100.0 * FMath::Abs(Now.Z),
					*(Lever < 0.0f ? FString(TEXT("no throttle lever")) : FString::Printf(TEXT("throttle %.0f %%"), 100.0f * Lever)));
			}, EFace::Text, 14.0f, Dim)];
			Put(Rows, Row(TEXT("Flight stick"), Switch(TEXT("Flies planes, and steers rockets too."), []() { return PlanetSimSettings::Get().bStick; }, [](bool bOn) { Change([bOn](FPlanetSimSettings& S) { S.bStick = bOn; }); })));
			TArray<FString> Devices = {TEXT("Automatic")};
			Devices.Append(PlanetSimStick::Devices());
			if (const FString& Own = PlanetSimSettings::Get().StickDevice; !Own.IsEmpty())
			{
				Devices.AddUnique(Own);
			}
			Put(Rows, Row(TEXT("Which one"), SNew(SMenuChoice).Options(Devices).Get([Devices]() { return FMath::Max(Devices.IndexOfByKey(PlanetSimSettings::Get().StickDevice), 0); })
				.Set([Devices](int32 To) { Change([&](FPlanetSimSettings& S) { S.StickDevice = To > 0 ? Devices[To] : FString(); }); })
				.Lit(Say(TEXT("Automatic takes a flight stick and leaves gamepads and steering wheels alone. Just plugged something in? Open this page again.")))), 18.0f);
			Put(Rows, Row(TEXT("Fine control"), SNew(SMenuSlider).Low(0.0f).High(1.0f).Step(0.05f).Show([](float Value) { return FString::Printf(TEXT("%.0f %%"), 100.0f * Value); })
				.Get([]() { return PlanetSimSettings::Get().StickCurve; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.StickCurve = To; }); })
				.Lit(Say(TEXT("More: small movements do less. The ends stay the same.")))));
			Put(Rows, Row(TEXT("Dead zone"), SNew(SMenuSlider).Low(0.0f).High(0.3f).Step(0.01f).Show([](float Value) { return FString::Printf(TEXT("%.0f %%"), 100.0f * Value); })
				.Get([]() { return PlanetSimSettings::Get().StickDeadZone; }).Set([](float To) { Change([To](FPlanetSimSettings& S) { S.StickDeadZone = To; }); })
				.Lit(Say(TEXT("For a stick that doesn't quite come back to its middle.")))));
			auto Way = [&](const TCHAR* Name, bool FPlanetSimSettings::*Which, const TCHAR* What) {
				Put(Rows, Row(Name, SNew(SMenuChoice).Options({TEXT("Normal"), TEXT("Turned round")}).Get([Which]() { return PlanetSimSettings::Get().*Which ? 1 : 0; })
					.Set([Which](int32 To) { Change([Which, To](FPlanetSimSettings& S) { S.*Which = To != 0; }); }).Lit(Say(What))));
			};
			Way(TEXT("Forward and back"), &FPlanetSimSettings::bStickInvertPitch, TEXT("Normal: pulling the stick back lifts the nose."));
			Way(TEXT("Throttle lever"), &FPlanetSimSettings::bStickInvertThrottle, TEXT("Normal: ahead is full. It takes over when it is moved; the keys work too."));
			Put(Rows, Row(TEXT("Twist turns the rudder"), Switch(TEXT("Off for a stick without a twist, or one that wanders. The rudder keys always work."), []() { return PlanetSimSettings::Get().bStickTwist; },
				[](bool bOn) { Change([bOn](FPlanetSimSettings& S) { S.bStickTwist = bOn; }); })));

			TArray<FString> Actions;
			for (int32 Index = 0; Index < static_cast<int32>(EStickAction::Count); ++Index)
			{
				Actions.Add(PlanetSimStick::ActionName(static_cast<EStickAction>(Index)));
			}
			Buttons->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[Text(TEXT("BUTTONS"), EFace::TextMedium, 12.0f, Accent, 140)];
			for (int32 Index = 0; Index < PlanetSimStick::ButtonCount; ++Index)
			{
				Buttons->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(130.0f)
						[
							SNew(STextBlock).Font(Font(EFace::Text, 15.0f)).Text(FText::FromString(FString::Printf(TEXT("Button %d"), Index + 1)))
							.ColorAndOpacity_Lambda([Index]() { return FSlateColor((PlanetSimStick::Read().Buttons >> Index) & 1u ? Accent : Ink); })
						]
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SBox).WidthOverride(300.0f)
						[
							SNew(SMenuChoice).Options(Actions).Get([Index]() { return static_cast<int32>(PlanetSimSettings::Get().StickButtons[Index]); })
							.Set([Index](int32 To) { Change([Index, To](FPlanetSimSettings& S) { S.StickButtons[Index] = static_cast<uint8>(To); }); })
							.Lit(Say(TEXT("Press a button on the stick: its number lights up here. The hat looks round.")))
						]
					]
				];
			}
			return SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle())
				+ SScrollBox::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 60.0f, 0.0f)[Rows]
					+ SHorizontalBox::Slot().AutoWidth()[Buttons]
				]
				+ SScrollBox::Slot().HAlign(HAlign_Left).Padding(0.0f, 20.0f, 0.0f, 0.0f)
				[
					SNew(SMenuButton).Text(FText::FromString(TEXT("Standard settings"))).Action([this]() {
						Change([](FPlanetSimSettings& S) {
							const FPlanetSimSettings Standard;
							S.bStick = Standard.bStick;
							S.StickDevice = Standard.StickDevice;
							S.StickDeadZone = Standard.StickDeadZone;
							S.StickCurve = Standard.StickCurve;
							S.bStickInvertPitch = Standard.bStickInvertPitch;
							S.bStickInvertThrottle = Standard.bStickInvertThrottle;
							S.bStickTwist = Standard.bStickTwist;
							S.StickButtons = Standard.StickButtons;
						});
						Note = TEXT("The flight stick is set as it was at first.");
					})
				];
		}

		TWeakObjectPtr<UGameUiSubsystem> Ui;
		TSharedPtr<SBox> Body;
		int32 Tab = 0;
		FString Note;
		TOptional<FWindow> Trial;
		FWindow Before;
		double TrialEnds = 0.0;
	};
}

TSharedRef<SWidget> PlanetSimPages::Settings(UGameUiSubsystem& Ui, SGameMenu& Menu, int32 Tab)
{
	return SNew(MenuSettingsPrivate::SSettingsPage).Ui(&Ui).Tab(Tab);
}
