#include "EngineLab/SEngineTestPanel.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "EngineLab/EngineTestDirector.h"
#include "UI/PanelWidgets.h"

namespace EngineTestPanelPrivate
{
	const TCHAR* PhaseName(rocket::RunPhase Phase)
	{
		switch (Phase)
		{
		case rocket::RunPhase::Ready: return TEXT("Ready");
		case rocket::RunPhase::Starting: return TEXT("Starting");
		case rocket::RunPhase::Running: return TEXT("Running");
		case rocket::RunPhase::Stopping: return TEXT("Shutting down");
		case rocket::RunPhase::Stopped: return TEXT("Stopped");
		default: return TEXT("Destroyed");
		}
	}

	bool IsBurning(rocket::RunPhase Phase)
	{
		return Phase == rocket::RunPhase::Starting || Phase == rocket::RunPhase::Running;
	}
}

void SEngineTestPanel::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimPanel;
	Director = InArgs._Director;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(10.0f)[SNew(SBox).WidthOverride(300.0f)[MakeControls()]]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(10.0f)[SNew(SBox).WidthOverride(340.0f)[MakeReadings()]]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 16.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(8.0f)
			[
				SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).WrapTextAt(700.0f)
				.Text_Lambda([this]() {
					return FText::FromString(Director.IsValid() && !Director->GetMessage().IsEmpty() ? Director->GetMessage()
						: FString(TEXT("Space: start and stop   Shift / Ctrl: throttle   Right drag: turn   Wheel: zoom")));
				})
			]
		]
	];
}

TSharedRef<SWidget> SEngineTestPanel::MakeControls()
{
	using namespace PlanetSimPanel;
	using namespace EngineTestPanelPrivate;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	// A named slider with its value. Get and Set: 0..1.
	auto Slider = [Box](const FString& Name, const FString& Tip, TFunction<float()> Get, TFunction<void(float)> Set, TFunction<FString()> Shown, TFunction<bool()> Enabled) {
		Box->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[Figure(Name, Shown, Tip)];
		Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SSlider)
			.ToolTipText(FText::FromString(Tip))
			.IsEnabled_Lambda([Enabled]() { return !Enabled || Enabled(); })
			.Value_Lambda([Get]() { return Get(); })
			.OnValueChanged_Lambda([Set](float Value) { Set(Value); })
		];
	};
	auto Option = [](const FString& Name, TFunction<bool()> Get, TFunction<void(bool)> Set, const FString& Tip) {
		return SNew(SCheckBox)
			.ToolTipText(FText::FromString(Tip))
			.IsChecked_Lambda([Get]() { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Set](ECheckBoxState State) { Set(State == ECheckBoxState::Checked); })
			[
				Label(TEXT("  ") + Name)
			];
	};
	// Runs something on the director, if there is one.
	auto With = [this](TFunction<void(AEngineTestDirector&)> Do) {
		return [this, Do]() {
			if (Director.IsValid())
			{
				Do(*Director);
			}
		};
	};
	Box->AddSlot().AutoHeight()[Label(TEXT("Test stand"), 14, FLinearColor::White, true)];
	Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 8.0f)[LiveText([this]() {
		return Director.IsValid() ? FString(UTF8_TO_TCHAR(Director->GetEngine().Design.name.c_str())) + TEXT(", ") + UTF8_TO_TCHAR(rocket::Name(Director->GetEngine().Design.propellants)) : FString();
	}, 10, DimColor)];
	Box->AddSlot().AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Start"), With([](AEngineTestDirector& D) { D.Start(); }), [this]() {
			return Director.IsValid() && (Director->GetRun().State().phase == rocket::RunPhase::Ready || Director->GetRun().State().phase == rocket::RunPhase::Stopped);
		})]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Stop"), With([](AEngineTestDirector& D) { D.Stop(); }), [this]() {
			return Director.IsValid() && IsBurning(Director->GetRun().State().phase);
		})]
	];
	Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[Button(TEXT("Fit a new engine"), With([](AEngineTestDirector& D) { D.FitNewEngine(); }), [this]() {
		return Director.IsValid() && !IsBurning(Director->GetRun().State().phase) && Director->GetRun().Starts() > 0;
	}, TEXT("The next one of the series: no two wear quite alike."))];

	Slider(TEXT("Throttle"), TEXT("From the lowest this engine can be run at to full."), [this]() { return Director.IsValid() ? static_cast<float>(Director->GetThrottle()) : 0.0f; },
		[this](float Value) { if (Director.IsValid()) { Director->SetThrottle(Value); } },
		[this]() { return Director.IsValid() ? FString::Printf(TEXT("%.0f %%"), 100.0 * FMath::Lerp(Director->GetEngine().Design.minThrottle, 1.0, Director->GetThrottle())) : FString(); }, nullptr);
	for (const bool bEast : {true, false})
	{
		auto Part = [bEast](const FVector2D& V) { return bEast ? V.Y : V.X; };
		Slider(bEast ? TEXT("Gimbal, east-west") : TEXT("Gimbal, north-south"), TEXT("Swings the bell."),
			[this, Part]() { return Director.IsValid() ? static_cast<float>(0.5 + 0.5 * Part(Director->GetGimbal()) / FMath::Max(Director->GetEngine().Design.gimbalDeg, 0.1)) : 0.5f; },
			[this, bEast](float Value) {
				if (Director.IsValid())
				{
					const double Degrees = (2.0 * Value - 1.0) * Director->GetEngine().Design.gimbalDeg;
					Director->SetGimbal(bEast ? FVector2D(Director->GetGimbal().X, Degrees) : FVector2D(Degrees, Director->GetGimbal().Y));
				}
			},
			[this, Part]() { return Director.IsValid() ? FString::Printf(TEXT("%.1f deg"), Part(Director->GetGimbal())) : FString(); },
			[this]() { return Director.IsValid() && Director->GetEngine().Design.gimbalDeg > 0.0; });
	}
	Slider(TEXT("Altitude cell"), TEXT("Closes a chamber round the engine and pumps it down to the air that high up. For bells meant for vacuum."),
		[this]() { return Director.IsValid() ? static_cast<float>(Director->GetAltitude() / 60.0) : 0.0f; },
		[this](float Value) { if (Director.IsValid()) { Director->SetAltitude(Value < 0.02f ? 0.0 : 60.0 * Value); } },
		[this]() {
			return !Director.IsValid() ? FString() : !Director->FitsCell() ? FString(TEXT("too small for this bell"))
				: Director->GetAltitude() > 0.0 ? FString::Printf(TEXT("%.0f km, %.2f kPa"), Director->GetAltitude(), Director->GetAmbientPressure() / 1000.0) : FString(TEXT("open"));
		},
		[this]() { return Director.IsValid() && Director->FitsCell(); });

	Box->AddSlot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 2.0f)[Option(TEXT("Shut down before it fails"), [this]() { return Director.IsValid() && Director->GetAutoAbort(); },
		[this](bool bOn) { if (Director.IsValid()) { Director->SetAutoAbort(bOn); } }, TEXT("The stand's computer watches the engine. Without it, it runs until you stop it, or it blows up."))];
	Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[Option(TEXT("By night"), [this]() { return Director.IsValid() && Director->IsNight(); }, [this](bool bOn) { if (Director.IsValid()) { Director->SetNight(bOn); } },
		TEXT("Moves the clock on."))];
	TSharedRef<SHorizontalBox> Speeds = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(TEXT("The run's clock"), 10, DimColor)];
	for (const int32 Times : {1, 4, 10})
	{
		Speeds->AddSlot().AutoWidth().Padding(1.0f)
		[
			SNew(SButton)
			.OnClicked_Lambda([this, Times]() {
				if (Director.IsValid())
				{
					Director->SetSpeed(Times);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%dx"), Times))).Font(Font(10))
				.ColorAndOpacity_Lambda([this, Times]() { return FSlateColor(Director.IsValid() && Director->GetSpeed() == Times ? PickedColor : DimColor); })
			]
		];
	}
	Box->AddSlot().AutoHeight().Padding(0.0f, 6.0f)[Speeds];
	Box->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Engine Lab"), With([](AEngineTestDirector& D) { D.BackToLab(); }))]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Main menu"), With([](AEngineTestDirector& D) { D.ToMenu(); }))]
	];
	return Box;
}

TSharedRef<SWidget> SEngineTestPanel::MakeReadings()
{
	using namespace PlanetSimPanel;
	using namespace EngineTestPanelPrivate;
	using D = AEngineTestDirector;
	using S = rocket::RunState;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	auto Add = [this, Box](const FString& Name, TFunction<FString(const D&, const S&)> Value, const FString& Tip = FString()) {
		Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Figure(Name, [this, Value]() { return Director.IsValid() ? Value(*Director, Director->GetRun().State()) : FString(); }, Tip)];
	};
	Box->AddSlot().AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(STextBlock).Font(Font(14, true))
			.Text_Lambda([this]() { return Director.IsValid() ? FText::FromString(PhaseName(Director->GetRun().State().phase)) : FText(); })
			.ColorAndOpacity_Lambda([this]() {
				const rocket::RunPhase Phase = Director.IsValid() ? Director->GetRun().State().phase : rocket::RunPhase::Ready;
				return FSlateColor(Phase == rocket::RunPhase::Failed ? ErrorColor : Phase == rocket::RunPhase::Running ? GoodColor : FLinearColor::White);
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(WarningColor)
			.Text_Lambda([this]() { return Director.IsValid() && Director->GetRun().State().warning ? INVTEXT("Warning: shut down") : FText(); })
		]
	];
	Add(TEXT("Burnt / rated"), [](const D& Test, const S& State) { return FString::Printf(TEXT("%.1f / %.0f s"), State.burnTime, Test.GetEngine().Performance.ratedBurnTime); });
	Add(TEXT("Thrust"), [](const D&, const S& State) { return FString::Printf(TEXT("%.1f kN"), State.thrust / 1e3); });
	Add(TEXT("Isp"), [](const D&, const S& State) { return FString::Printf(TEXT("%.0f s"), State.isp); });
	Add(TEXT("Chamber pressure"), [](const D& Test, const S& State) { return FString::Printf(TEXT("%.1f bar"), State.pressureShare * Test.GetEngine().Performance.chamberPressure / 1e5); });
	Add(TEXT("Propellant flow"), [](const D&, const S& State) { return FString::Printf(TEXT("%.1f kg/s"), State.massFlow); });
	Add(TEXT("Mixture ratio"), [](const D&, const S& State) { return FString::Printf(TEXT("%.2f"), State.mixtureRatio); });
	Add(TEXT("Pumps"), [](const D& Test, const S& State) {
		const double Speed = Test.GetEngine().Performance.fuelPump.speed;
		return Speed > 0.0 ? FString::Printf(TEXT("%.0f rpm"), State.pumpSpeed * Speed * 60.0 / (2.0 * UE_DOUBLE_PI)) : FString(TEXT("none"));
	});
	Add(TEXT("Turbine gas"), [](const D&, const S& State) { return State.turbineTemperature > 0.0 ? FString::Printf(TEXT("%.0f K"), State.turbineTemperature) : FString(TEXT("-")); });
	Add(TEXT("Throat's wall / its limit"), [](const D& Test, const S& State) { return FString::Printf(TEXT("%.0f / %.0f K"), State.wallTemperature, Test.GetEngine().Performance.wallLimit); });
	Add(TEXT("Exit pressure / outside"), [](const D& Test, const S& State) { return FString::Printf(TEXT("%.1f / %.1f kPa"), State.exitPressure / 1e3, Test.GetAmbientPressure() / 1e3); },
		TEXT("Equal: the flame leaves straight. Less inside: it is squeezed, with bright diamonds, and at under about a third it tears off the bell."));
	Add(TEXT("Bell filled"), [](const D&, const S& State) { return FString::Printf(TEXT("%.0f %%"), 100.0 * State.filled); });
	Add(TEXT("Worn"), [](const D&, const S& State) { return FString::Printf(TEXT("%.0f %%"), 100.0 * State.wear); });
	Box->AddSlot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)[SAssignNew(ThrustChart, SLineChart).Height(96.0f)];
	Box->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[SAssignNew(PressureChart, SLineChart).Height(96.0f)];
	Box->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[SAssignNew(VibrationChart, SLineChart).Height(84.0f)];
	return Box;
}

void SEngineTestPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (!Director.IsValid() || Director->GetHistoryRevision() == SeenHistory || InCurrentTime < NextCharts)
	{
		return;
	}
	SeenHistory = Director->GetHistoryRevision();
	NextCharts = InCurrentTime + 0.1;
	const AEngineTestDirector::FHistory& History = Director->GetHistory();
	const rocket::EnginePerformance& P = Director->GetEngine().Performance;
	auto Show = [](SLineChart& Chart, const TArray<FVector2D>& Points, const TCHAR* Title, const TCHAR* Unit, double Expected, double Reference, const TCHAR* ReferenceName) {
		FLineChartData Data;
		Data.Title = Title;
		Data.Unit = Unit;
		Data.AxisUnit = TEXT("s");
		Data.Points = Points;
		Data.AxisHigh = SLineChart::RoundUp(FMath::Max(Points.IsEmpty() ? 0.0 : Points.Last().X, 10.0));
		double High = Expected;
		for (const FVector2D& Point : Points)
		{
			High = FMath::Max(High, Point.Y);
		}
		Data.High = SLineChart::RoundUp(1.05 * High);
		Data.Reference = Reference;
		Data.ReferenceName = ReferenceName;
		Data.Decimals = Data.High < 100.0 ? 1 : 0;
		Chart.SetData(Data);
	};
	const double Full = P.ThrustAt(1.0, Director->GetAmbientPressure()) / 1e3;
	Show(*ThrustChart, History.Thrust, TEXT("Thrust"), TEXT("kN"), Full, Full, TEXT("full thrust here"));
	Show(*PressureChart, History.Pressure, TEXT("Chamber pressure"), TEXT("bar"), P.chamberPressure / 1e5, P.chamberPressure / 1e5, TEXT("as designed"));
	Show(*VibrationChart, History.Vibration, TEXT("Vibration"), TEXT("g"), 5.0, 0.0, TEXT(""));
}
