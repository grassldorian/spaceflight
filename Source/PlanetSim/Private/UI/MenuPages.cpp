#include "UI/MenuPages.h"

#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

#include "Flight/Missions.h"
#include "Flight/SavedFlights.h"
#include "UI/GameUiSubsystem.h"
#include "UI/MenuWidgets.h"
#include "UI/PanelWidgets.h"
#include "UI/SGameMenu.h"
#include "Universe/UniverseDirector.h"
#include "Vessel/VesselModel.h"
#include "Vessels/VesselData.h"

#include <memory>

namespace MenuPagesPrivate
{
	using namespace PlanetSimUi;

	// A rocket from the side, drawn from its parts' outlines and shaded like a round thing in the Sun.
	class SCraftView : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCraftView) : _Size(FVector2D(120.0, 200.0)), _Labels(false) {}
			SLATE_ARGUMENT(std::shared_ptr<vessel::VesselModel>, Model)
			SLATE_ARGUMENT(FVector2D, Size)
			SLATE_ARGUMENT(bool, Labels)  // how high it is, beside it
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Model = InArgs._Model;
			Size = InArgs._Size;
			bLabels = InArgs._Labels;
		}
		void SetModel(std::shared_ptr<vessel::VesselModel> InModel)
		{
			Model = MoveTemp(InModel);
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return Size; }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style,
			bool bParentEnabled) const override
		{
			if (!Model || Model->PartCount() == 0)
			{
				return Layer;
			}
			const FVector2D Room(Geometry.GetLocalSize());
			const double Low = Model->MinZ(), High = FMath::Max(Model->MaxZ(), Low + 0.5);
			double Wide = 0.5;
			for (int32 Part = 0; Part < Model->PartCount(); ++Part)
			{
				const astro::Vec3d& At = Model->GetCraft().parts[Part].position;
				Wide = FMath::Max(Wide, FMath::Abs(At.x) + Model->Definition(Part).MaxRadius());
			}
			const double Margin = bLabels ? 26.0 : 4.0;
			const double Scale = FMath::Min((Room.Y - 2.0 * Margin) / (High - Low), (Room.X - (bLabels ? 120.0 : 8.0)) / (2.0 * Wide));
			const double MiddleX = 0.5 * Room.X, Bottom = 0.5 * (Room.Y + Scale * (High - Low));

			const float Opacity = Style.GetColorAndOpacityTint().A;
			const FSlateRenderTransform& ToScreen = Geometry.GetAccumulatedRenderTransform();
			TArray<FSlateVertex> Vertices;
			TArray<SlateIndex> Indices;
			auto Add = [&](double X, double Z, const FLinearColor& Color, float Light) {
				const FVector2f Point(static_cast<float>(MiddleX + X * Scale), static_cast<float>(Bottom - (Z - Low) * Scale));
				const FLinearColor Lit(Color.R * Light, Color.G * Light, Color.B * Light, Opacity);
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToScreen, Point, FVector2f::ZeroVector, Lit.ToFColor(true)));
			};
			// Parts behind first.
			TArray<int32> Order;
			for (int32 Part = 0; Part < Model->PartCount(); ++Part)
			{
				Order.Add(Part);
			}
			Order.StableSort([this](int32 A, int32 B) { return Model->GetCraft().parts[A].position.y < Model->GetCraft().parts[B].position.y; });
			static const double Across[] = {-1.0, -0.7, -0.25, 0.3, 0.75, 1.0};
			static const float Light[] = {0.10f, 0.30f, 0.62f, 1.0f, 0.62f, 0.30f};
			constexpr int32 Columns = UE_ARRAY_COUNT(Across);
			// A cone's side, from one radius and height to another, in the part's space.
			auto Band = [&](const vessel::CraftPart& Placed, double FromRadius, double FromZ, double ToRadius, double ToZ, const FLinearColor& Color) {
				const astro::Vec3d Axis = Placed.rotation.Rotate(astro::Vec3d(0.0, 0.0, 1.0));
				const int32 First = Vertices.Num();
				for (const FVector2D& Ring : {FVector2D(FromRadius, FromZ), FVector2D(ToRadius, ToZ)})
				{
					for (int32 Column = 0; Column < Columns; ++Column)
					{
						Add(Placed.position.x + Axis.x * Ring.Y + Across[Column] * Ring.X, Placed.position.z + Axis.z * Ring.Y, Color, Light[Column]);
					}
				}
				for (int32 Column = 0; Column + 1 < Columns; ++Column)
				{
					const SlateIndex A = First + Column, B = A + 1, C = A + Columns, D = C + 1;
					Indices.Append({A, B, C, B, D, C});
				}
			};
			for (const int32 Part : Order)
			{
				const vessel::PartDefinition& Definition = Model->Definition(Part);
				const vessel::CraftPart& Placed = Model->GetCraft().parts[Part];
				const FLinearColor Paint(FMath::Max(Definition.color[0], 0.06f), FMath::Max(Definition.color[1], 0.06f), FMath::Max(Definition.color[2], 0.06f));
				for (size_t Ring = 0; Ring + 1 < Definition.profile.size(); ++Ring)
				{
					const vessel::ProfilePoint &From = Definition.profile[Ring], &To = Definition.profile[Ring + 1];
					Band(Placed, From.radius, From.z, To.radius, To.z, Paint);
				}
			}
			// The interstages, in front of the engines they hide.
			for (const int32 Part : Order)
			{
				const vessel::CraftPart& Placed = Model->GetCraft().parts[Part];
				if (const vessel::AttachNode* Node = Placed.shroudLength > 0.0 ? Model->Definition(Part).FindNode(Placed.shroudNode) : nullptr)
				{
					Band(Placed, Placed.shroudRadius, Node->position.z, Placed.shroudTopRadius, Node->position.z + (Node->direction.z < 0.0 ? -1.0 : 1.0) * Placed.shroudLength,
						FLinearColor(0.66f, 0.66f, 0.65f));
				}
			}
			if (Indices.Num() > 0)
			{
				FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White()), Vertices, Indices, nullptr, 0, 0);
			}
			if (bLabels)
			{
				const double X = MiddleX + Wide * Scale + 22.0, Top = Bottom - (High - Low) * Scale;
				auto Box = [&](const FVector2D& At, const FVector2D& Extent) {
					FSlateDrawElement::MakeBox(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(At))), White(), ESlateDrawEffect::None,
						Fade(Dim, 0.7f * Opacity));
				};
				Box(FVector2D(X, Top), FVector2D(1.0, Bottom - Top));
				Box(FVector2D(X - 5.0, Top), FVector2D(11.0, 1.0));
				Box(FVector2D(X - 5.0, Bottom), FVector2D(11.0, 1.0));
				const FString Text = FString::Printf(TEXT("%.1f m"), High - Low);
				FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(70.0f, 20.0f), FSlateLayoutTransform(FVector2f(static_cast<float>(X + 9.0),
					static_cast<float>(0.5 * (Top + Bottom) - 9.0)))), Text, Font(EFace::TextMedium, 12.0f), ESlateDrawEffect::None, Fade(Ink, 0.8f * Opacity));
			}
			return Layer + 2;
		}

	private:
		std::shared_ptr<vessel::VesselModel> Model;
		FVector2D Size;
		bool bLabels = false;
	};

	TSharedRef<SWidget> Figure(const FString& Name, TFunction<FString()> Value)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Name, EFace::Text, 14.0f, Dim)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Value, EFace::TextMedium, 14.5f, Ink)];
	}

	TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Content, const FMargin& Padding = FMargin(22.0f))
	{
		return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.022f)).Padding(Padding)[Content];
	}

	// --- Launch ---------------------------------------------------------------------------

	class SLaunchPage : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLaunchPage) {}
			SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
		SLATE_END_ARGS()

		struct FEntry
		{
			FString Name;
			std::shared_ptr<vessel::VesselModel> Model;
			double Mass = 0.0, DeltaV = 0.0, Thrust = 0.0;
			int32 Stages = 0;
		};

		void Construct(const FArguments& InArgs)
		{
			Ui = InArgs._Ui;
			const UPartCatalogSubsystem* Parts = Ui->GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>();
			for (const FString& Name : PlanetSim::ListSavedCrafts())
			{
				vessel::Craft Craft;
				FString Error;
				if (!Parts || !Parts->LoadCraft(Name, Craft, Error))
				{
					continue;
				}
				vessel::StowLegs(Craft, Parts->GetCatalog());
				FEntry Entry;
				Entry.Name = Name;
				Entry.Model = std::make_shared<vessel::VesselModel>(Parts->GetCatalog(), MoveTemp(Craft));
				Entry.Mass = Entry.Model->ComputeMassProperties().mass;
				for (const vessel::StageInfo& Stage : Entry.Model->AnalyzeStages(0.0))
				{
					Entry.DeltaV += Stage.deltaV;
					Entry.Stages += Stage.deltaV > 0.0 ? 1 : 0;
				}
				const std::vector<vessel::StageInfo> Low = Entry.Model->AnalyzeStages(101325.0);
				for (const vessel::StageInfo& Stage : Low)
				{
					if (Stage.thrust > 0.0)
					{
						Entry.Thrust = Stage.thrust / (Stage.startMass * 9.80665);
						break;
					}
				}
				Entries.Add(MoveTemp(Entry));
			}
			// The tallest first: the ones that go to orbit.
			Entries.StableSort([](const FEntry& A, const FEntry& B) { return A.Mass > B.Mass; });

			const TSharedRef<SWrapBox> Cards = SNew(SWrapBox).PreferredSize(780.0f);
			for (int32 Index = 0; Index < Entries.Num(); ++Index)
			{
				const FEntry& Entry = Entries[Index];
				Cards->AddSlot().Padding(0.0f, 0.0f, 14.0f, 14.0f)
				[
					SNew(SMenuCard).Size(FVector2D(246.0, 236.0)).Title(CraftTitle(Entry.Name)).Line(FString::Printf(TEXT("%.1f t"), Entry.Mass / 1000.0))
					.Selected_Lambda([this, Index]() { return Chosen == Index; })
					.Action([this, Index]() { Choose(Index); })
					[
						SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, 12.0f, 0.0f, 0.0f)[SNew(SCraftView).Model(Entry.Model).Size(FVector2D(220.0, 160.0))]
					]
				];
			}
			static const FString Times[] = {TEXT("Now"), TEXT("Morning"), TEXT("Noon"), TEXT("Evening"), TEXT("Night")};
			ChildSlot
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(800.0f)[SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle()) + SScrollBox::Slot()[Cards]]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(20.0f, 0.0f, 0.0f, 0.0f)
				[
					Panel(SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Text([this]() { return CraftTitle(Current().Name).ToUpper(); }, EFace::Title, 30.0f, FLinearColor::White, 20)]
						+ SVerticalBox::Slot().FillHeight(1.0f).HAlign(HAlign_Fill).VAlign(VAlign_Fill).Padding(0.0f, 8.0f)
						[
							SAssignNew(Large, SCraftView).Labels(true).Size(FVector2D(300.0, 300.0))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Figure(TEXT("Mass"), [this]() { return FString::Printf(TEXT("%.1f t"), Current().Mass / 1000.0); })]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Figure(TEXT("Stages"), [this]() { return FString::FromInt(Current().Stages); })]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Figure(TEXT("Delta-v in vacuum"), [this]() { return FString::Printf(TEXT("%.2f km/s"), Current().DeltaV / 1000.0); })]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 18.0f)[Figure(TEXT("Thrust to weight"), [this]() { return Current().Thrust > 0.0 ? FString::Printf(TEXT("%.2f"), Current().Thrust) : FString(TEXT("no engine")); })]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 18.0f)
						[
							SNew(SMenuChoice).Options(TArray<FString>(Times, UE_ARRAY_COUNT(Times))).Get([this]() { return Time; }).Set([this](int32 To) { Time = To; })
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SMenuButton).Text(FText::FromString(TEXT("To the pad"))).Size(19.0f).Strong(true).Action([this]() {
								if (Entries.IsValidIndex(Chosen) && Ui.IsValid())
								{
									Ui->Launch(Entries[Chosen].Name, Time == 0 ? FString() : Times[Time].ToLower());
								}
							})
						])
				]
			];
			const int32 Usual = Entries.IndexOfByPredicate([](const FEntry& Entry) { return Entry.Name == TEXT("Orbiter2"); });
			Choose(FMath::Max(Usual, 0));
		}

	private:
		const FEntry& Current() const
		{
			static const FEntry None;
			return Entries.IsValidIndex(Chosen) ? Entries[Chosen] : None;
		}
		void Choose(int32 Index)
		{
			Chosen = Index;
			if (Large)
			{
				Large->SetModel(Current().Model);
			}
		}

		TWeakObjectPtr<UGameUiSubsystem> Ui;
		TArray<FEntry> Entries;
		TSharedPtr<SCraftView> Large;
		int32 Chosen = 0;
		int32 Time = 1;
	};

	// --- Missions -------------------------------------------------------------------------

	class SMissionsPage : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMissionsPage) {}
			SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Ui = InArgs._Ui;
			const TConstArrayView<FMission> All = PlanetSimMissions::All();
			const TSharedRef<SWrapBox> Cards = SNew(SWrapBox).PreferredSize(PlanetSimPages::Width + 20.0f);
			for (int32 Index = 0; Index < All.Num(); ++Index)
			{
				Cards->AddSlot().Padding(0.0f, 0.0f, 15.0f, 15.0f)
				[
					SNew(SMenuCard).Size(FVector2D(410.0, 231.0)).Picture(Ui->Picture(All[Index].Picture)).Title(All[Index].Title).Line(All[Index].Place)
					.Selected_Lambda([this, Index]() { return Chosen == Index; })
					.Action([this, Index]() {
						if (Chosen == Index)
						{
							Start();
						}
						else
						{
							Choose(Index);
						}
					})
				];
			}
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Cards]
				+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 8.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SAssignNew(Brief, SBox).WidthOverride(410.0f)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(15.0f, 0.0f, 0.0f, 0.0f)[SAssignNew(Steps, SBox).WidthOverride(560.0f)]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Top)
					[
						SNew(SMenuButton).Text(FText::FromString(TEXT("Start"))).Size(19.0f).Strong(true).Action([this]() { Start(); })
					]
				]
			];
			Choose(0);
		}

	private:
		void Choose(int32 Index)
		{
			Chosen = Index;
			const FMission& Mission = PlanetSimMissions::All()[Index];
			Brief->SetContent(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(FString(Mission.Title).ToUpper(), EFace::Title, 26.0f, FLinearColor::White, 20)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)[Wrapped(Mission.Brief, 395.0f, 15.0f, Ink)]);
			TArray<FString> Lines;
			FString(Mission.Steps).ParseIntoArrayLines(Lines);
			const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
			for (int32 Line = 0; Line < Lines.Num(); ++Line)
			{
				List->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 1.0f, 14.0f, 0.0f)[Text(FString::FromInt(Line + 1), EFace::TextStrong, 14.0f, Accent)]
					+ SHorizontalBox::Slot().FillWidth(1.0f)[Wrapped(Lines[Line], 510.0f, 14.0f, Dim)]
				];
			}
			Steps->SetContent(List);
		}
		void Start()
		{
			if (Ui.IsValid())
			{
				Ui->StartMission(PlanetSimMissions::All()[Chosen].Id);
			}
		}

		TWeakObjectPtr<UGameUiSubsystem> Ui;
		TSharedPtr<SBox> Brief, Steps;
		int32 Chosen = 0;
	};

	// --- Saved flights --------------------------------------------------------------------

	class SFlightsPage : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFlightsPage) : _Menu(nullptr) {}
			SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
			SLATE_ARGUMENT(SGameMenu*, Menu)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Ui = InArgs._Ui;
			Menu = InArgs._Menu;
			ChildSlot
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(560.0f)[SAssignNew(List, SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle())]]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(30.0f, 0.0f, 0.0f, 0.0f)[SAssignNew(Details, SBox).VAlign(VAlign_Top)]
			];
			Refresh();
		}

	private:
		void Refresh()
		{
			Flights = PlanetSimSaves::List();
			List->ClearChildren();
			const FDateTime Now = FDateTime::Now();
			for (int32 Index = 0; Index < Flights.Num(); ++Index)
			{
				const FSavedFlight& Flight = Flights[Index];
				const FSlateBrush* Small = Ui->Picture(PlanetSimSaves::PicturePath(Flight.Name));
				List->AddSlot().Padding(0.0f, 0.0f, 12.0f, 10.0f)
				[
					SNew(SMenuCard).Size(FVector2D(540.0, 96.0)).Selected_Lambda([this, Index]() { return Chosen == Index; })
					.Action([this, Index]() { Choose(Index); })
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBox).WidthOverride(171.0f)
							[
								SNew(SBorder).BorderImage(Small ? Small : White()).BorderBackgroundColor(Small ? FLinearColor::White : FLinearColor(1.0f, 1.0f, 1.0f, 0.03f))
							]
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(18.0f, 0.0f, 10.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[Text(Flight.Title.ToUpper(), EFace::Title, 21.0f, Ink, 20)]
							+ SVerticalBox::Slot().AutoHeight()[Wrapped(CraftTitle(Flight.Craft) + TEXT(", ") + Flight.Situation.Left(1).ToLower() + Flight.Situation.Mid(1), 330.0f, 12.0f, Dim)]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)[Text(PlanetSimSaves::Ago(Flight.SavedAt, Now), EFace::Text, 11.0f, Fade(Dim, 0.75f))]
						]
					]
				];
			}
			Choose(FMath::Min(Chosen, Flights.Num() - 1));
		}

		void Choose(int32 Index)
		{
			Chosen = Index;
			if (!Flights.IsValidIndex(Index))
			{
				Details->SetContent(Text(TEXT("No saved flights."), EFace::Text, 16.0f, Dim));
				return;
			}
			const FSavedFlight Flight = Flights[Index];
			const FSlateBrush* Large = Ui->Picture(PlanetSimSaves::PicturePath(Flight.Name));
			Details->SetContent(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).WidthOverride(640.0f).HeightOverride(360.0f)
					[
						SNew(SBorder).BorderImage(Large ? Large : White()).BorderBackgroundColor(Large ? FLinearColor::White : FLinearColor(1.0f, 1.0f, 1.0f, 0.03f))
						.HAlign(HAlign_Center).VAlign(VAlign_Center)[Text(Large ? FString() : FString(TEXT("no picture")), EFace::Text, 13.0f, Dim)]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 18.0f, 0.0f, 0.0f)[Text(Flight.Title.ToUpper(), EFace::Title, 30.0f, FLinearColor::White, 20)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 12.0f)[Wrapped(Flight.Situation, 640.0f, 16.0f, Ink)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)[Figure(TEXT("Craft"), [Flight]() { return CraftTitle(Flight.Craft); })]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)[Figure(TEXT("Vessels in flight"), [Flight]() { return FString::FromInt(Flight.Vessels); })]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)[Figure(TEXT("Date"), [Flight]() { return Flight.Date; })]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 22.0f)[Figure(TEXT("Saved"), [Flight]() { return Flight.SavedAt.ToString(TEXT("%Y-%m-%d %H:%M")); })]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 14.0f, 0.0f)
					[
						SNew(SMenuButton).Text(FText::FromString(TEXT("Fly"))).Size(19.0f).Strong(true).Action([this, Flight]() { Ui->LoadFlight(Flight.Name); })
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SMenuButton).Text(FText::FromString(TEXT("Delete"))).Size(19.0f).Action([this, Flight]() {
							Menu->Ask(FString::Printf(TEXT("Delete %s?"), *Flight.Title), TEXT("The save and its picture are gone for good."), TEXT("Delete"), [Page = Menu, Name = Flight.Name]() {
								PlanetSimSaves::Delete(Name);
								Page->RefreshEntries();
								if (PlanetSimSaves::List().IsEmpty())
								{
									Page->Back();
								}
								else
								{
									Page->Open(EMenuPage::Flights);
								}
							});
						})
					]
				]);
		}

		TWeakObjectPtr<UGameUiSubsystem> Ui;
		SGameMenu* Menu = nullptr;
		TArray<FSavedFlight> Flights;
		TSharedPtr<SScrollBox> List;
		TSharedPtr<SBox> Details;
		int32 Chosen = 0;
	};

	// --- Saving ---------------------------------------------------------------------------

	// A line to type in, without Slate's own blue frame.
	class SNameLine : public SEditableText
	{
	public:
		virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }
	};

	class SSavePage : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSavePage) : _Menu(nullptr) {}
			SLATE_ARGUMENT(UGameUiSubsystem*, Ui)
			SLATE_ARGUMENT(SGameMenu*, Menu)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Ui = InArgs._Ui;
			Menu = InArgs._Menu;
			// The craft's name and the first number that is free.
			FString Suggested = TEXT("Flight");
			const TArray<FSavedFlight> Saves = PlanetSimSaves::List();
			if (const AUniverseDirector* Universe = Ui->GetUniverse())
			{
				Suggested = PlanetSimSaves::CleanName(CraftTitle(Universe->LaunchCraftName));
			}
			int32 Number = 1;
			while (Saves.ContainsByPredicate([&](const FSavedFlight& Save) { return Save.Name.Equals(FString::Printf(TEXT("%s flight %d"), *Suggested, Number), ESearchCase::IgnoreCase); }))
			{
				++Number;
			}
			static const FSlateFontInfo BoxFont = Font(EFace::TextMedium, 19.0f);
			static const FTextBlockStyle NameStyle = [] {
				FTextBlockStyle Made = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText");
				Made.SetFont(BoxFont).SetColorAndOpacity(FLinearColor::White).SetSelectedBackgroundColor(Fade(Accent, 0.4f));
				return Made;
			}();
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SBox).WidthOverride(640.0f)
					[
						SNew(SBorder).BorderImage(White()).Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
						.BorderBackgroundColor_Lambda([this]() { return FSlateColor(Name && Name->HasKeyboardFocus() ? Accent : Fade(Ink, 0.25f)); })
						[
							SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.012f, 0.015f, 0.021f, 1.0f)).Padding(FMargin(14.0f, 11.0f))
							[
								SAssignNew(Name, SNameLine).Font(BoxFont).Text(FText::FromString(FString::Printf(TEXT("%s flight %d"), *Suggested, Number)))
								.ColorAndOpacity(FLinearColor::White).SelectAllTextWhenFocused(true)
								.OnTextChanged_Lambda([this](const FText&) { Done.Reset(); })
								.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How) {
									if (How == ETextCommit::OnEnter)
									{
										Save();
									}
								})
							]
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 22.0f)
				[
					Text([this]() {
						const FString Clean = PlanetSimSaves::CleanName(Name->GetText().ToString());
						FSavedFlight Old;
						return !Done.IsEmpty() ? Done : Clean.IsEmpty() ? FString(TEXT("Type a name: letters, digits, spaces, - and _.")) :
							PlanetSimSaves::Read(Clean, Old) ? FString::Printf(TEXT("Replaces the flight saved %s."), *PlanetSimSaves::Ago(Old.SavedAt, FDateTime::Now())) : FString(TEXT("A new save."));
					}, EFace::Text, 14.0f, Dim)
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
				[
					SNew(SMenuButton).Text(FText::FromString(TEXT("Save"))).Size(19.0f).Strong(true).Action([this]() { Save(); })
				]
			];
			Name->SetTextBlockStyle(&NameStyle);
		}

	private:
		void Save()
		{
			const FString Clean = PlanetSimSaves::CleanName(Name->GetText().ToString());
			if (!Clean.IsEmpty() && Ui.IsValid())
			{
				const bool bSaved = Ui->SaveFlight(Clean);
				Done = bSaved ? FString::Printf(TEXT("Saved as %s."), *Clean) : FString(TEXT("The file could not be written."));
				if (bSaved)
				{
					Menu->RefreshEntries();  // there is something to load now
				}
			}
		}

		TWeakObjectPtr<UGameUiSubsystem> Ui;
		SGameMenu* Menu = nullptr;
		TSharedPtr<SNameLine> Name;
		FString Done;
	};
}

TSharedRef<SWidget> PlanetSimPages::Launch(UGameUiSubsystem& Ui, SGameMenu& Menu)
{
	return SNew(MenuPagesPrivate::SLaunchPage).Ui(&Ui);
}

TSharedRef<SWidget> PlanetSimPages::Missions(UGameUiSubsystem& Ui, SGameMenu& Menu)
{
	return SNew(MenuPagesPrivate::SMissionsPage).Ui(&Ui);
}

TSharedRef<SWidget> PlanetSimPages::Flights(UGameUiSubsystem& Ui, SGameMenu& Menu)
{
	return SNew(MenuPagesPrivate::SFlightsPage).Ui(&Ui).Menu(&Menu);
}

TSharedRef<SWidget> PlanetSimPages::Save(UGameUiSubsystem& Ui, SGameMenu& Menu)
{
	return SNew(MenuPagesPrivate::SSavePage).Ui(&Ui).Menu(&Menu);
}

TSharedRef<SWidget> PlanetSimPages::Credits()
{
	using namespace PlanetSimUi;
	struct FGroup
	{
		const TCHAR* Title;
		TArray<TPair<const TCHAR*, const TCHAR*>> Lines;  // what, whose
	};
	const TArray<FGroup> Groups = {
		{TEXT("The worlds"), {
			{TEXT("Earth's heights, ETOPO1"), TEXT("NOAA National Centers for Environmental Information")},
			{TEXT("Earth by day, Blue Marble Next Generation"), TEXT("NASA Earth Observatory")},
			{TEXT("Earth by night, Black Marble 2016"), TEXT("NASA Earth Observatory")},
			{TEXT("The Moon, CGI Moon Kit (LOLA, LROC)"), TEXT("NASA's Scientific Visualization Studio")},
			{TEXT("Mars's heights, MOLA"), TEXT("NASA/JPL/GSFC, PDS Geosciences Node")},
			{TEXT("Mars's colours, Viking"), TEXT("NASA/JPL/USGS Astrogeology")},
			{TEXT("Venus, Jupiter, Saturn, Neptune"), TEXT("NASA 3D Resources")}}},
		{TEXT("The sky"), {
			{TEXT("9,100 stars, Yale Bright Star Catalog"), TEXT("Hoffleit and Warren, 1991")},
			{TEXT("Milky Way, Deep Star Maps 2020"), TEXT("NASA/Goddard Scientific Visualization Studio. Gaia DR2: ESA/Gaia/DPAC")},
			{TEXT("Orbits and rotations"), TEXT("JPL Solar System Dynamics, IAU")}}},
		{TEXT("Made by"), {
			{TEXT("Terrain noise and crater shapes, ported"), TEXT("Sebastian Lague, MIT licence")},
			{TEXT("Surface textures"), TEXT("ambientCG, CC0")},
			{TEXT("Barlow and Barlow Condensed"), TEXT("The Barlow Project Authors, SIL Open Font License")},
			{TEXT("B612 Mono, which the figures are made from"), TEXT("The B612 Project Authors, SIL Open Font License")},
			{TEXT("Engine"), TEXT("Unreal Engine, Epic Games")}}},
	};
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (const FGroup& Group : Groups)
	{
		List->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 8.0f)[Text(FString(Group.Title).ToUpper(), EFace::TextMedium, 13.0f, Accent, 140)];
		for (const TPair<const TCHAR*, const TCHAR*>& Line : Group.Lines)
		{
			List->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(460.0f)[Text(Line.Key, EFace::Text, 15.0f, Ink)]]
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(Line.Value, EFace::Text, 15.0f, Dim)]
			];
		}
		List->AddSlot().AutoHeight()[SNew(SSpacer).Size(FVector2D(1.0, 22.0))];
	}
	List->AddSlot().AutoHeight()[Wrapped(TEXT("None of these organisations endorses this game. Full notices are in the ThirdParty folder."), 900.0f, 13.0f, Dim)];
	return SNew(SScrollBox).ScrollBarStyle(&PlanetSimPanel::BarStyle()) + SScrollBox::Slot()[List];
}
