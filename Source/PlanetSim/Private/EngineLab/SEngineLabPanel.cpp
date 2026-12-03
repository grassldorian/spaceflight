#include "EngineLab/SEngineLabPanel.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "Astro/Atmosphere.h"
#include "EngineLab/EngineLabDirector.h"
#include "UI/PanelWidgets.h"

namespace EngineLabPanelPrivate
{
	constexpr double SeaLevel = 101325.0;
	constexpr double Gravity = 9.80665;

	double PressureAt(double Altitude)
	{
		return astro::SampleUS76(Altitude).pressure;
	}

	FString Force(double Newtons)
	{
		return Newtons >= 1.0e6 ? FString::Printf(TEXT("%.2f MN"), Newtons / 1.0e6) : FString::Printf(TEXT("%.1f kN"), Newtons / 1.0e3);
	}

	FString Power(double Watts)
	{
		return Watts >= 1.0e6 ? FString::Printf(TEXT("%.1f MW"), Watts / 1.0e6) : FString::Printf(TEXT("%.0f kW"), Watts / 1.0e3);
	}

	FString Duration(double Seconds)
	{
		return Seconds >= 120.0 ? FString::Printf(TEXT("%d min %02d s"), FMath::FloorToInt32(Seconds / 60.0), FMath::FloorToInt32(FMath::Fmod(Seconds, 60.0))) : FString::Printf(TEXT("%.0f s"), Seconds);
	}
}

void SEngineLabPanel::Construct(const FArguments& InArgs)
{
	using namespace PlanetSimPanel;
	Director = InArgs._Director;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(10.0f)[SNew(SBox).WidthOverride(330.0f)[MakeInputs()]]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(10.0f)[SNew(SBox).WidthOverride(370.0f)[MakeResults()]]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 16.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(8.0f)
			[
				SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).WrapTextAt(700.0f)
				.Text_Lambda([this]() {
					const AEngineLabDirector* D = Director.Get();
					return FText::FromString(D && !D->GetMessage().IsEmpty() ? D->GetMessage()
						: D && !D->IsModelCurrent()                          ? FString(TEXT("Building the model ..."))
																			 : FString(TEXT("Right drag: turn   Wheel: zoom   Middle drag: up and down   F: the whole engine")));
				})
			]
		]
	];
	Rebuild();
}

TSharedRef<SWidget> SEngineLabPanel::MakeInputs()
{
	using namespace PlanetSimPanel;
	using rocket::EngineDesign;

	// One choice of several: the picked one's name in blue.
	auto Choice = [this](const FString& Name, const FString& Tip, TFunction<bool(const EngineDesign&)> Picked, TFunction<void(EngineDesign&)> Pick) {
		return SNew(SButton)
			.ToolTipText(FText::FromString(Tip))
			.OnClicked_Lambda([this, Pick]() {
				if (Director.IsValid())
				{
					EngineDesign Design = Director->GetDesign();
					Pick(Design);
					Director->SetDesign(Design);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(FText::FromString(Name)).Font(Font(10))
				.ColorAndOpacity_Lambda([this, Picked]() { return FSlateColor(Director.IsValid() && Picked(Director->GetDesign()) ? PickedColor : DimColor); })
			];
	};
	TSharedRef<SWrapBox> Propellants = SNew(SWrapBox).UseAllottedSize(true);
	const TCHAR* const PropellantTips[] = {TEXT("Kerosene (RP-1) and liquid oxygen: dense, so tanks are small; sooty."), TEXT("Methane and liquid oxygen: cleaner and a little better than kerosene."),
		TEXT("Hydrogen and liquid oxygen: the best Isp by far, in huge tanks."), TEXT("UDMH and nitrogen tetroxide: they light on contact and keep for years; poisonous.")};
	for (int32 Index = 0; Index < static_cast<int32>(rocket::Propellants::Count); ++Index)
	{
		const rocket::Propellants Kind = static_cast<rocket::Propellants>(Index);
		Propellants->AddSlot().Padding(1.0f)[Choice(UTF8_TO_TCHAR(rocket::Name(Kind)), PropellantTips[Index], [Kind](const EngineDesign& D) { return D.propellants == Kind; },
			[Kind](EngineDesign& D) {
				// The mixture stays as rich or lean as it was.
				const rocket::DesignRange From = rocket::MixtureRange(D.propellants), To = rocket::MixtureRange(Kind);
				D.mixtureRatio *= To.usual / From.usual;
				D.propellants = Kind;
			})];
	}
	TSharedRef<SWrapBox> Cycles = SNew(SWrapBox).UseAllottedSize(true);
	const TCHAR* const CycleTips[] = {TEXT("No pumps: the tanks' pressure feeds the engine. Simple and safe, at low pressure."), TEXT("A little propellant drives the turbine and is thrown away."),
		TEXT("All of one propellant passes the turbine and then burns in the chamber: high pressure, nothing wasted."), TEXT("Both propellants do, each through its own turbine: the most pressure, at cooler turbines."),
		TEXT("Fuel warmed by the chamber's walls drives the turbine. Very efficient, for small engines that burn hydrogen or methane.")};
	for (int32 Index = 0; Index < static_cast<int32>(rocket::Cycle::Count); ++Index)
	{
		const rocket::Cycle Kind = static_cast<rocket::Cycle>(Index);
		Cycles->AddSlot().Padding(1.0f)[Choice(UTF8_TO_TCHAR(rocket::Name(Kind)), CycleTips[Index], [Kind](const EngineDesign& D) { return D.cycle == Kind; },
			[Kind](EngineDesign& D) {
				D.cycle = Kind;
				const rocket::DesignRange Range = rocket::PressureRange(Kind);
				D.chamberPressure = D.chamberPressure > Range.high || D.chamberPressure < Range.low ? Range.usual : D.chamberPressure;
			})];
	}

	TSharedRef<SVerticalBox> Numbers = SNew(SVerticalBox);
	auto Number = [this, Numbers](const FString& Name, const FString& Tip, TFunction<double(const EngineDesign&)> Get, TFunction<void(EngineDesign&, double)> Set,
		TFunction<rocket::DesignRange(const EngineDesign&)> Range, double Delta, int32 Digits, float Exponent) {
		auto Limit = [this, Range](bool bHigh) -> TOptional<float> {
			const rocket::DesignRange R = Director.IsValid() ? Range(Director->GetDesign()) : rocket::DesignRange();
			return static_cast<float>(bHigh ? R.high : R.low);
		};
		Numbers->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			.ToolTipText(FText::FromString(Tip))
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(Name, 10, DimColor)]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(150.0f)
				[
					SNew(SSpinBox<float>)
					.MinValue_Lambda([Limit]() { return Limit(false); })
					.MaxValue_Lambda([Limit]() { return Limit(true); })
					.MinSliderValue_Lambda([Limit]() { return Limit(false); })
					.MaxSliderValue_Lambda([Limit]() { return Limit(true); })
					.SliderExponent(Exponent)
					.Delta(static_cast<float>(Delta))
					.MinFractionalDigits(0)
					.MaxFractionalDigits(Digits)
					.Font(Font(10))
					.Value_Lambda([this, Get]() { return Director.IsValid() ? static_cast<float>(Get(Director->GetDesign())) : 0.0f; })
					.OnValueChanged_Lambda([this, Get, Set, Delta](float Value) {
						// (A float's rounding is no change.)
						if (Director.IsValid() && FMath::Abs(Value - Get(Director->GetDesign())) > 0.001 * Delta)
						{
							EngineDesign Design = Director->GetDesign();
							Set(Design, Value);
							Director->SetDesign(Design);
						}
					})
				]
			]
		];
	};
	auto Fixed = [](double Low, double High) {
		return [Low, High](const EngineDesign&) { return rocket::DesignRange{Low, High, Low}; };
	};
	Number(TEXT("Thrust in vacuum, kN"), TEXT("Sets the size of everything."), [](const EngineDesign& D) { return D.thrustVacuum / 1e3; }, [](EngineDesign& D, double V) { D.thrustVacuum = V * 1e3; }, Fixed(1.0, 12000.0), 1.0, 1, 3.0f);
	Number(TEXT("Chamber pressure, bar"), TEXT("More of it: a smaller engine and more thrust in thick air, but pumps and walls suffer."), [](const EngineDesign& D) { return D.chamberPressure / 1e5; },
		[](EngineDesign& D, double V) { D.chamberPressure = V * 1e5; }, [](const EngineDesign& D) { const rocket::DesignRange R = rocket::PressureRange(D.cycle); return rocket::DesignRange{R.low / 1e5, R.high / 1e5, R.usual / 1e5}; }, 1.0, 1, 1.0f);
	Number(TEXT("Mixture ratio"), TEXT("Kilograms of oxidiser to one of fuel. The best Isp lies a little on the rich side."), [](const EngineDesign& D) { return D.mixtureRatio; }, [](EngineDesign& D, double V) { D.mixtureRatio = V; },
		[](const EngineDesign& D) { return rocket::MixtureRange(D.propellants); }, 0.01, 2, 1.0f);
	Number(TEXT("Expansion ratio"), TEXT("The bell's exit area to its throat's. Wide bells are for vacuum: in thick air the flow tears off their walls."), [](const EngineDesign& D) { return D.areaRatio; }, [](EngineDesign& D, double V) { D.areaRatio = V; },
		Fixed(3.0, 300.0), 0.1, 1, 2.5f);
	Number(TEXT("Bell length, %"), TEXT("Of a plain 15 degree cone's. 80 % is usual; longer gives a little more Isp and weighs more."), [](const EngineDesign& D) { return 100.0 * D.bellLength; }, [](EngineDesign& D, double V) { D.bellLength = 0.01 * V; }, Fixed(60.0, 100.0), 1.0, 0, 1.0f);
	Number(TEXT("Lowest throttle, %"), TEXT("Deep throttling costs weight, and the flame may start to ring."), [](const EngineDesign& D) { return 100.0 * D.minThrottle; }, [](EngineDesign& D, double V) { D.minThrottle = 0.01 * V; }, Fixed(10.0, 100.0), 1.0, 0, 1.0f);
	Number(TEXT("Gimbal, degrees"), TEXT("How far the engine swings to steer."), [](const EngineDesign& D) { return D.gimbalDeg; }, [](EngineDesign& D, double V) { D.gimbalDeg = V; }, Fixed(0.0, 15.0), 0.1, 1, 1.0f);
	Number(TEXT("Restarts"), TEXT("How often it can be lit again in flight."), [](const EngineDesign& D) { return static_cast<double>(D.restarts); }, [](EngineDesign& D, double V) { D.restarts = FMath::RoundToInt32(V); }, Fixed(0.0, 50.0), 1.0, 0, 1.0f);
	Number(TEXT("Margin"), TEXT("Of strength. Below 1 it is light and lives dangerously; above, heavy and lasting."), [](const EngineDesign& D) { return D.margin; }, [](EngineDesign& D, double V) { D.margin = V; }, Fixed(0.8, 1.6), 0.01, 2, 1.0f);

	auto Act = [this](void (AEngineLabDirector::*Do)()) {
		return [this, Do]() {
			if (Director.IsValid())
			{
				(Director.Get()->*Do)();
			}
		};
	};
	auto Works = [this]() { return Director.IsValid() && !Director->GetPerformance().HasImpossible(); };
	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(TEXT("Engine Lab"), 14, FLinearColor::White, true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 2.0f)
			[
				SNew(SEditableTextBox)
				.Font(Font(11))
				.Text_Lambda([this]() { return Director.IsValid() ? FText::FromString(UTF8_TO_TCHAR(Director->GetDesign().name.c_str())) : FText(); })
				.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type) {
					if (Director.IsValid())
					{
						Director->SetEngineName(Text.ToString());
					}
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Open ..."), [this]() { bShowOpenList = !bShowOpenList; RebuildOpenList(); }, nullptr, TEXT("Engines to start from, and those saved."))]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Save as part"), [this]() { FString Error; if (Director.IsValid()) { Director->Save(Error); } }, Works, TEXT("Puts it among the hangar's engines, under its name."))]
			]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(OpenList, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 2.0f)[Label(TEXT("Propellants"), 11, FLinearColor::White, true)]
			+ SVerticalBox::Slot().AutoHeight()[Propellants]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 2.0f)[Label(TEXT("Cycle"), 11, FLinearColor::White, true)]
			+ SVerticalBox::Slot().AutoHeight()[Cycles]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 2.0f)[Label(TEXT("Numbers"), 11, FLinearColor::White, true)]
			+ SVerticalBox::Slot().AutoHeight()[Numbers]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Swing the bell"), Act(&AEngineLabDirector::CheckGimbal))]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Fire it on the stand"), Act(&AEngineLabDirector::Test), Works)]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Hangar"), [this]() { if (Director.IsValid()) { Director->Leave(true); } })]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[Button(TEXT("Main menu"), [this]() { if (Director.IsValid()) { Director->Leave(false); } })]
			]
		];
}

TSharedRef<SWidget> SEngineLabPanel::MakeResults()
{
	using namespace PlanetSimPanel;
	using namespace EngineLabPanelPrivate;
	using rocket::EnginePerformance;
	TSharedRef<SVerticalBox> Figures = SNew(SVerticalBox);
	auto Add = [this, Figures](const FString& Name, TFunction<FString(const EnginePerformance&)> Value, const FString& Tip = FString()) {
		Figures->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Figure(Name, [this, Value]() { return Director.IsValid() ? Value(Director->GetPerformance()) : FString(); }, Tip)];
	};
	auto Heading = [Figures](const FString& Name) {
		Figures->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 2.0f)[Label(Name, 11, FLinearColor::White, true)];
	};
	Add(TEXT("Thrust, vacuum / sea level"), [](const EnginePerformance& P) { return Force(P.ThrustAt(1.0, 0.0)) + TEXT(" / ") + Force(P.thrustSeaLevel); });
	Add(TEXT("Isp, vacuum / sea level"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.1f / %.1f s"), P.ispVacuum, P.ispSeaLevel); }, TEXT("How long a kilogram of propellant gives a kilogram of thrust: the higher, the less propellant."));
	Add(TEXT("Mass"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.0f kg"), P.mass.Total()); });
	Add(TEXT("Thrust to weight"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.0f"), P.ThrustAt(1.0, 0.0) / FMath::Max(P.mass.Total() * Gravity, 1.0)); });
	Add(TEXT("Length / exit diameter"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.2f / %.2f m"), P.Length(), 2.0 * P.exitRadius); });
	Add(TEXT("Cost"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.1f million"), P.cost); });
	Add(TEXT("Rated burn"), [](const EnginePerformance& P) { return Duration(P.ratedBurnTime); }, TEXT("How long it may run in one go. Once it has done so on the stand it counts as tested."));
	Heading(TEXT("Inside"));
	Add(TEXT("Flow: fuel / oxidiser"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.1f / %.1f kg/s"), P.fuelFlow, P.oxidiserFlow); });
	Add(TEXT("Flame"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.0f K"), P.expansion.IsValid() ? P.expansion.Chamber().temperature : 0.0); });
	Add(TEXT("Throat's wall / its limit"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.0f / %.0f K"), P.wallTemperature, P.wallLimit); });
	Add(TEXT("Cooling"), [](const EnginePerformance& P) { return FString(UTF8_TO_TCHAR(rocket::Name(P.cooling))); });
	Add(TEXT("Pumps: fuel / oxidiser"), [](const EnginePerformance& P) { return P.fuelPump.power > 0.0 ? Power(P.fuelPump.power) + TEXT(" / ") + Power(P.oxidiserPump.power) : FString(TEXT("none")); });
	Add(TEXT("Turbine gas"), [](const EnginePerformance& P) { return P.fuelPump.turbineTemperature > 0.0 ? FString::Printf(TEXT("%.0f K at %.0f bar"), P.fuelPump.turbineTemperature, P.gasPressure / 1e5) : FString(TEXT("none")); });
	Add(TEXT("Exit: speed / pressure"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.0f m/s / %.2f bar"), P.exitVelocity, P.exitPressure / 1e5); }, TEXT("At the pressure outside the flame leaves straight; far below it, the flow tears off the bell."));
	Add(TEXT("Start takes"), [](const EnginePerformance& P) { return FString::Printf(TEXT("%.1f s"), P.startTime); });

	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(TEXT("What comes of it"), 14, FLinearColor::White, true)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					LiveText([this]() {
						return !Director.IsValid() ? FString() : FString(Director->GetDesign().tested ? TEXT("tested") : TEXT("untested")) + (bSaved ? TEXT(", saved") : TEXT(", not saved"));
					}, 10, DimColor)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)[Figures]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)[SAssignNew(ThrustChart, SLineChart).Height(112.0f)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)[SAssignNew(IspChart, SLineChart).Height(112.0f)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)[SAssignNew(Problems, SVerticalBox)]
		];
}

void SEngineLabPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (Director.IsValid() && Director->GetRevision() != SeenRevision)
	{
		Rebuild();
	}
}

void SEngineLabPanel::Rebuild()
{
	using namespace PlanetSimPanel;
	if (!Director.IsValid())
	{
		return;
	}
	SeenRevision = Director->GetRevision();
	bSaved = Director->IsSaved();
	Problems->ClearChildren();
	for (const rocket::Problem& Problem : Director->GetPerformance().problems)
	{
		const TCHAR* Kind = Problem.severity == rocket::Severity::Impossible ? TEXT("Cannot work") : Problem.severity == rocket::Severity::Risk ? TEXT("Risk") : TEXT("Note");
		const FLinearColor& Color = Problem.severity == rocket::Severity::Impossible ? ErrorColor : Problem.severity == rocket::Severity::Risk ? WarningColor : DimColor;
		Problems->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[Label(FString::Printf(TEXT("%s: %s"), Kind, UTF8_TO_TCHAR(Problem.text.c_str())), 10, Color)];
	}
	UpdateCharts();
	RebuildOpenList();
}

void SEngineLabPanel::UpdateCharts()
{
	using namespace EngineLabPanelPrivate;
	const rocket::EnginePerformance& P = Director->GetPerformance();
	FLineChartData Thrust, Isp;
	Thrust.Title = TEXT("Thrust by altitude");
	Thrust.Unit = TEXT("kN");
	Isp.Title = TEXT("Isp by altitude");
	Isp.Unit = TEXT("s");
	constexpr double Top = 40.0;
	for (int32 Index = 0; Index <= 80; ++Index)
	{
		const double Altitude = Top * Index / 80.0;
		const double Pressure = PressureAt(Altitude * 1000.0);
		Thrust.Points.Add(FVector2D(Altitude, P.ThrustAt(1.0, Pressure) / 1000.0));
		Isp.Points.Add(FVector2D(Altitude, P.IspAt(Pressure)));
	}
	for (FLineChartData* Chart : {&Thrust, &Isp})
	{
		Chart->AxisUnit = TEXT("km");
		Chart->AxisHigh = Top;
		Chart->High = SLineChart::RoundUp(1.02 * Chart->Points.Last().Y);
		// The upper half, where nothing lies below it.
		Chart->Low = Chart->Points[0].Y > 0.52 * Chart->High ? 0.5 * Chart->High : 0.0;
		Chart->Decimals = Chart->High < 100.0 ? 1 : 0;
	}
	ThrustChart->SetData(Thrust);
	IspChart->SetData(Isp);
}

void SEngineLabPanel::RebuildOpenList()
{
	using namespace PlanetSimPanel;
	OpenList->ClearChildren();
	if (!bShowOpenList)
	{
		return;
	}
	auto Row = [this](const rocket::EngineDesign& Design, bool bOwn) {
		const FString Id = UTF8_TO_TCHAR(Design.id.c_str());
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)
			[
				SNew(SButton)
				.OnClicked_Lambda([this, Design]() {
					bShowOpenList = false;
					if (Director.IsValid())
					{
						Director->OpenDesign(Design);
					}
					return FReply::Handled();
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(UTF8_TO_TCHAR(Design.name.c_str()))]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(DimColor).Text(FText::FromString(FString::Printf(TEXT("%s, %.0f kN"), UTF8_TO_TCHAR(rocket::Name(Design.propellants)), Design.thrustVacuum / 1e3)))]
				]
			];
		if (bOwn)
		{
			Line->AddSlot().AutoWidth().Padding(1.0f)[Button(TEXT("Delete"), [this, Id]() { if (Director.IsValid()) { Director->DeleteSaved(Id); } }, nullptr,
				TEXT("Removes the saved design. Rockets built with it can no longer be opened after the game is started again."))];
		}
		OpenList->AddSlot().AutoHeight()[Line];
	};
	const TArray<rocket::EngineDesign> Saved = PlanetSim::LoadEngineDesigns();
	if (!Saved.IsEmpty())
	{
		OpenList->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[Label(TEXT("Saved"), 10, DimColor)];
	}
	for (const rocket::EngineDesign& Design : Saved)
	{
		Row(Design, true);
	}
	OpenList->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[Label(TEXT("To start from"), 10, DimColor)];
	for (const rocket::EngineDesign& Design : rocket::Presets())
	{
		Row(Design, false);
	}
}
