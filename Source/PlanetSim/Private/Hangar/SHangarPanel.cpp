#include "Hangar/SHangarPanel.h"

#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Hangar/HangarDirector.h"
#include "UI/MenuWidgets.h"
#include "UI/PanelWidgets.h"
#include "Vessels/VesselData.h"

namespace HangarPanelPrivate
{
	// What low orbit takes from the ground: 9.4 km/s at the real size.
	constexpr double OrbitDeltaV = 9400.0 * astro::kTimeScale;

	double SurfaceGravity()
	{
		const astro::BodyInfo& Earth = astro::GetBody(astro::BodyId::Earth);
		return Earth.mu / (Earth.meanRadius * Earth.meanRadius);
	}

	FString Name(const vessel::PartDefinition& Def)
	{
		return UTF8_TO_TCHAR(Def.name.c_str());
	}

	FString PartSummary(const vessel::PartDefinition& Def)
	{
		FString Text = Name(Def) + TEXT("\n") + UTF8_TO_TCHAR(Def.description.c_str()) + TEXT("\n");
		if (Def.procedural)
		{
			const vessel::ProceduralShape& Shape = *Def.procedural;
			Text += FString::Printf(TEXT("\nProcedural: diameter %.1f-%.1f m, length %.1f-%.1f m (right-click it once placed to resize)"),
				Shape.minDiameter, Shape.maxDiameter, Shape.minLength, Shape.maxLength);
		}
		else
		{
			Text += FString::Printf(TEXT("\nDry mass %.2f t, %.1f m tall, %.1f m wide"), Def.dryMass / 1000.0, Def.Height(), 2.0 * Def.MaxRadius());
		}
		if (Def.engine)
		{
			const vessel::EngineModule& Engine = *Def.engine;
			Text += FString::Printf(TEXT("\nThrust %.0f kN vacuum, %.0f kN sea level\nIsp %.0f s vacuum, %.0f s sea level%s%s"),
				Engine.thrustVacuum / 1000.0, Engine.thrustVacuum * Engine.ispSeaLevel / Engine.ispVacuum / 1000.0, Engine.ispVacuum,
				Engine.ispSeaLevel, Engine.throttleable ? TEXT("") : TEXT("\nCannot be throttled or shut down"),
				Engine.gimbalDeg > 0.0 ? *FString::Printf(TEXT("\nGimbal %.1f deg"), Engine.gimbalDeg) : TEXT(""));
		}
		if (Def.tank && !Def.procedural)
		{
			for (int32 Index = 0; Index < vessel::kResourceCount; ++Index)
			{
				if (Def.tank->capacity[Index] > 0.0)
				{
					Text += FString::Printf(TEXT("\n%hs: %.1f t"), vessel::GetResource(static_cast<vessel::Resource>(Index)).name,
						Def.tank->capacity[Index] / 1000.0);
				}
			}
		}
		if (Def.command)
		{
			Text += FString::Printf(TEXT("\nReaction wheels: %.0f kN m"), Def.command->reactionTorque / 1000.0);
		}
		if (Def.decoupler)
		{
			Text += FString::Printf(TEXT("\nDecoupler, %.0f kN s ejection"), Def.decoupler->ejectionImpulse / 1000.0);
		}
		if (Def.FindNode("srf"))
		{
			Text += TEXT("\nAttaches to the surface of other parts");
		}
		return Text;
	}

	// A line of the stages' table: its first cell from the left, the others from the right.
	TSharedRef<SWidget> TableLine(const TArray<FString>& Cells, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		const float Widths[] = {0.0f, 66.0f, 66.0f, 60.0f, 60.0f, 54.0f};
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Index = 0; Index < Cells.Num(); ++Index)
		{
			const TSharedRef<SWidget> Cell = SNew(STextBlock).Text(FText::FromString(Cells[Index])).Font(Font).ColorAndOpacity(Color);
			if (Index == 0)
			{
				Line->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[Cell];
			}
			else
			{
				Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(Widths[Index]).HAlign(HAlign_Right)[Cell]];
			}
		}
		return Line;
	}
}

void SHangarPanel::Construct(const FArguments& InArgs)
{
	using namespace HangarPanelPrivate;
	using namespace PlanetSimPanel;
	Director = InArgs._Director;

	TSharedRef<SWrapBox> Categories = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4.0, 4.0));
	for (const TCHAR* CategoryName : {TEXT("All"), TEXT("Command"), TEXT("Fuel"), TEXT("Propulsion"), TEXT("Structure"), TEXT("Aero")})
	{
		const FString Name = CategoryName;
		Categories->AddSlot()[Choice(Name, [this, Name]() { return Category == Name; }, [this, Name]() {
			Category = Name;
			RebuildPartList();
		})];
	}
	// Does something with the director, if there is one.
	auto With = [this](TFunction<void(AHangarDirector&)> Do) {
		return [this, Do]() {
			if (Director.IsValid())
			{
				Do(*Director);
			}
		};
	};
	auto Says = [](const TCHAR* Text) { return [Text]() { return FString(Text); }; };
	const TArray<FHint> Keys = {
		{TEXT("X"), [this]() { return FString::Printf(TEXT("symmetry %dx"), Director.IsValid() ? Director->GetSymmetry() : 1); }},
		{TEXT("R"), Says(TEXT("rotate"))},
		{TEXT("Ctrl+Z"), Says(TEXT("undo"))},
		{TEXT("Right-drag"), Says(TEXT("orbit"))},
		{TEXT("Wheel"), Says(TEXT("zoom"))},
		{TEXT("Middle-drag"), Says(TEXT("height"))},
	};
	const FMargin Left(Margin, Margin, 0.0f, Margin + HintsHigh), Right(0.0f, Margin, Margin, Margin + HintsHigh);

	ChildSlot
	[
		SNew(SOverlay)
		// Part palette.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(Left)
		[
			Frame(300.0f,
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Title(TEXT("Parts"))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
				[
					SNew(SEditableTextBox).Style(&TextBoxStyle())
					.HintText(INVTEXT("Search parts"))
					.OnTextChanged_Lambda([this](const FText& Text) {
						Filter = Text.ToString();
						RebuildPartList();
					})
				]
				+ SVerticalBox::Slot().AutoHeight()[Categories]
				+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 10.0f, 0.0f, 0.0f)
				[
					SNew(SScrollBox).ScrollBarStyle(&BarStyle()) + SScrollBox::Slot()[SAssignNew(PartList, SVerticalBox)]
				])
		]
		// Craft panel.
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill).Padding(Right)
		[
			Frame(380.0f,
				SNew(SScrollBox).ScrollBarStyle(&BarStyle())
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Title(TEXT("Craft"))]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 4.0f)
					[
						SNew(SEditableTextBox).Style(&TextBoxStyle())
						.Text_Lambda([this]() { return Director.IsValid() ? FText::FromString(Director->GetCraftName()) : FText(); })
						.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type) {
							if (Director.IsValid())
							{
								Director->SetCraftName(Text.ToString());
							}
						})
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Button(TEXT("New"), With([](AHangarDirector& D) { D.NewCraft(); }))]
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4.0f, 0.0f)[Button(TEXT("Save"), With([](AHangarDirector& D) { FString Error; D.SaveCraft(Error); }))]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Choice(TEXT("Load"), [this]() { return bShowLoadList; }, [this]() { bShowLoadList = !bShowLoadList; RebuildDynamic(); })]
					]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(LoadList, SVerticalBox)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)[Button(TEXT("Engine Lab"), With([](AHangarDirector& D) { D.VisitEngineLab(); }))]
						+ SHorizontalBox::Slot().FillWidth(2.0f)[Button(TEXT("Launch"), With([](AHangarDirector& D) { D.Launch(); }), nullptr, FString(), true)]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)[SAssignNew(Stats, SVerticalBox)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 4.0f)[Section(TEXT("Selected part"))]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(SelectedBox, SVerticalBox)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 2.0f)
					[
						Section(TEXT("Staging"), Button(TEXT("Auto-stage"), With([](AHangarDirector& D) { D.AutoStage(); })))
					]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(StageList, SVerticalBox)]
				])
		]
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom)[Hints(Keys, [this]() { return Message(); })]
	];
	RebuildPartList();
	RebuildDynamic();
}

void SHangarPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (Director.IsValid() && Director->GetRevision() != SeenRevision)
	{
		RebuildDynamic();
	}
}

void SHangarPanel::RebuildPartList()
{
	using namespace HangarPanelPrivate;
	using namespace PlanetSimPanel;
	if (!PartList.IsValid() || !Director.IsValid())
	{
		return;
	}
	PartList->ClearChildren();
	for (const vessel::PartDefinition& Def : Director->GetCatalog().Parts())
	{
		const FString PartName = Name(Def);
		const FString PartCategory = UTF8_TO_TCHAR(Def.category.c_str());
		if ((Category != TEXT("All") && PartCategory != Category) || (!Filter.IsEmpty() && !PartName.Contains(Filter)))
		{
			continue;
		}
		const FString Id = UTF8_TO_TCHAR(Def.id.c_str());
		const FString Mass = Def.procedural ? FString(TEXT("sized")) : FString::Printf(TEXT("%.1f t"), Def.dryMass / 1000.0);
		PartList->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 8.0f, 3.0f)
		[
			SNew(SButton).ButtonStyle(&PlanetSimUi::ButtonStyle()).TextStyle(&PlanetSimUi::ButtonText())
			.ToolTip(Tip(PartSummary(Def)))
			.OnClicked_Lambda([this, Id]() {
				if (Director.IsValid())
				{
					Director->HoldNewPart(Id);
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(PartName, 10)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Mass)).Font(FigureFont(8.5f)).ColorAndOpacity(DimColor)]
			]
		];
	}
}

void SHangarPanel::RebuildDynamic()
{
	using namespace HangarPanelPrivate;
	using namespace PlanetSimPanel;
	if (!Director.IsValid())
	{
		return;
	}
	AHangarDirector* D = Director.Get();
	SeenRevision = D->GetRevision();
	const vessel::Craft& Craft = D->GetCraft();

	// Saved crafts.
	LoadList->ClearChildren();
	if (bShowLoadList)
	{
		for (const FString& Name : PlanetSim::ListSavedCrafts())
		{
			LoadList->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				Button(Name, [this, Name]() {
					FString Error;
					if (Director.IsValid())
					{
						Director->LoadCraft(Name, Error);
					}
					bShowLoadList = false;
					RebuildDynamic();
				})
			];
		}
	}

	RebuildStats();

	// Selected part. Keep the widgets while a size spin box is being dragged.
	const int32 Selected = D->GetSelectedPart();
	const bool bKeepSelected = D->IsEditingSize() && Selected == BuiltSelectedPart;
	if (!bKeepSelected)
	{
		SelectedBox->ClearChildren();
		BuiltSelectedPart = Selected;
	}
	if (bKeepSelected)
	{
		// The spin box being dragged must survive; it is rebuilt after the commit.
	}
	else if (Selected == INDEX_NONE)
	{
		SelectedBox->AddSlot().AutoHeight()[Label(TEXT("Right-click a part to select it."), 10, DimColor)];
	}
	else
	{
		const vessel::PartDefinition Def = D->GetPartDefinition(Selected);
		const vessel::CraftPart& Part = Craft.parts[Selected];
		SelectedBox->AddSlot().AutoHeight()[Label(Name(Def), 11, TextColor, true)];
		SelectedBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)[Label(FString::Printf(TEXT("%.2f t dry, stage %d"), Def.dryMass / 1000.0, Part.stage), 10, DimColor)];
		if (Def.procedural)
		{
			const vessel::ProceduralShape Shape = *Def.procedural;
			const bool bAdapter = Shape.kind == vessel::ProceduralKind::Adapter;
			const vessel::AttachNode* Top = Def.FindNode("top");
			const float Diameter = static_cast<float>(2.0 * (Def.profile.empty() ? 0.0 : Def.profile.front().radius));
			const float Length = static_cast<float>(Def.Height());
			const float TopDiameter = static_cast<float>(Top ? Top->size : Diameter);
			auto SizeRow = [&](const TCHAR* Size, float Value, float Min, float Max, int32 Which) {
				SelectedBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(Size, 10, DimColor)]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SBox).WidthOverride(150.0f)
						[
							SNew(SSpinBox<float>).Style(&SpinBoxStyle()).Font(FigureFont()).Justification(ETextJustify::Right)
							.MinValue(Min)
							.MaxValue(Max)
							.Delta(0.1f)
							.Value(Value)
							.OnValueChanged_Lambda([this, Which](float NewValue) { ApplySize(Which, NewValue, false); })
							.OnValueCommitted_Lambda([this, Which](float NewValue, ETextCommit::Type) { ApplySize(Which, NewValue, true); })
						]
					]
				];
			};
			SizeRow(bAdapter ? TEXT("Bottom diameter (m)") : TEXT("Diameter (m)"), Diameter, static_cast<float>(Shape.minDiameter),
				static_cast<float>(Shape.maxDiameter), 0);
			SizeRow(TEXT("Length (m)"), Length, static_cast<float>(Shape.minLength), static_cast<float>(Shape.maxLength), 1);
			if (bAdapter)
			{
				SizeRow(TEXT("Top diameter (m)"), TopDiameter, static_cast<float>(Shape.minDiameter), static_cast<float>(Shape.maxDiameter), 2);
			}
			if (Def.tank)
			{
				FString Capacity;
				for (int32 Index = 0; Index < vessel::kResourceCount; ++Index)
				{
					if (Def.tank->capacity[Index] > 0.0)
					{
						Capacity += FString::Printf(TEXT("%hs %.1f t   "), vessel::GetResource(static_cast<vessel::Resource>(Index)).id,
							Def.tank->capacity[Index] / 1000.0);
					}
				}
				SelectedBox->AddSlot().AutoHeight()[Label(Capacity, 9, DimColor)];
			}
		}
		SelectedBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			Button(TEXT("Delete part (and what hangs below it)"), [this]() {
				if (Director.IsValid())
				{
					Director->DeleteSelected();
				}
			})
		];
	}

	// Staging: one block per stage in firing order; symmetric copies collapse into one row.
	StageList->ClearChildren();
	int32 MaxStage = -1;
	for (const vessel::CraftPart& Part : Craft.parts)
	{
		MaxStage = FMath::Max(MaxStage, Part.stage);
	}
	const double G = SurfaceGravity();
	for (int32 Stage = 0; Stage <= MaxStage; ++Stage)
	{
		FString Does;
		for (const vessel::StageInfo& Info : D->GetStagesVacuum())
		{
			if (Info.stage == Stage && Info.startMass > 0.0)
			{
				Does = FString::Printf(TEXT("%.0f m/s   TWR %.2f"), Info.deltaV, Info.thrust / (Info.startMass * G));
			}
		}
		StageList->AddSlot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(FString::Printf(TEXT("Stage %d"), Stage), 10, TextColor, true)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Does)).Font(FigureFont(8.5f)).ColorAndOpacity(DimColor)]
		];
		TSet<int32> SeenGroups;
		for (int32 Index = 0; Index < static_cast<int32>(Craft.parts.size()); ++Index)
		{
			const vessel::CraftPart& Part = Craft.parts[Index];
			if (Part.stage != Stage || (Part.symmetryGroup >= 0 && SeenGroups.Contains(Part.symmetryGroup)))
			{
				continue;
			}
			int32 Count = 1;
			if (Part.symmetryGroup >= 0)
			{
				SeenGroups.Add(Part.symmetryGroup);
				Count = 0;
				for (const vessel::CraftPart& Other : Craft.parts)
				{
					Count += Other.symmetryGroup == Part.symmetryGroup ? 1 : 0;
				}
			}
			const FString RowText = Name(D->GetPartDefinition(Index)) + (Count > 1 ? FString::Printf(TEXT("  x%d"), Count) : FString());
			auto Move = [this, Index](int32 By) {
				return [this, Index, By]() {
					if (Director.IsValid())
					{
						Director->MovePartStage(Index, By);
					}
				};
			};
			StageList->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(RowText, 10, DimColor)]
				+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Earlier"), Move(-1), nullptr, TEXT("Fire one stage earlier"))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f, 0.0f, 0.0f)[Button(TEXT("Later"), Move(1), nullptr, TEXT("Fire one stage later"))]
			];
		}
	}
	if (MaxStage < 0)
	{
		StageList->AddSlot().AutoHeight()[Label(TEXT("Engines and decouplers appear here."), 10, DimColor)];
	}
}

void SHangarPanel::ApplySize(int32 Which, float Value, bool bCommit)
{
	if (!Director.IsValid() || Director->GetSelectedPart() == INDEX_NONE)
	{
		return;
	}
	const vessel::PartDefinition Def = Director->GetPartDefinition(Director->GetSelectedPart());
	const vessel::AttachNode* Top = Def.FindNode("top");
	double Diameter = 2.0 * (Def.profile.empty() ? 0.0 : Def.profile.front().radius);
	double Length = Def.Height();
	double TopDiameter = Top ? Top->size : Diameter;
	(Which == 0 ? Diameter : Which == 1 ? Length : TopDiameter) = Value;
	Director->SetSelectedSize(Diameter, Length, TopDiameter, bCommit);
}

void SHangarPanel::RebuildStats()
{
	using namespace HangarPanelPrivate;
	using namespace PlanetSimPanel;
	const AHangarDirector* D = Director.Get();
	Stats->ClearChildren();
	if (D->GetCraft().parts.empty())
	{
		Stats->AddSlot().AutoHeight()[Label(TEXT("Pick a command part from the list to start a craft."), 10, DimColor)];
		return;
	}
	auto Big = [](const FString& Name, const FString& Value) {
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Caption(Name)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Value)).Font(FigureFont(13.0f)).ColorAndOpacity(TextColor)];
	};
	double Total = 0.0;
	for (const vessel::StageInfo& Stage : D->GetStagesVacuum())
	{
		Total += Stage.deltaV;
	}
	Stats->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.7f)[Big(TEXT("Parts"), FString::FromInt(static_cast<int32>(D->GetCraft().parts.size())))]
		+ SHorizontalBox::Slot().FillWidth(1.0f)[Big(TEXT("Mass"), FString::Printf(TEXT("%.1f t"), D->GetTotalMass() / 1000.0))]
		+ SHorizontalBox::Slot().FillWidth(1.0f)[Big(TEXT("Height"), FString::Printf(TEXT("%.1f m"), D->GetHeight()))]
		+ SHorizontalBox::Slot().FillWidth(1.2f)[Big(TEXT("\u0394v in vacuum"), FString::Printf(TEXT("%.0f m/s"), Total))]
	];
	const TArray<vessel::StageInfo>& Vacuum = D->GetStagesVacuum();
	const TArray<vessel::StageInfo>& SeaLevel = D->GetStagesSeaLevel();
	if (!Vacuum.IsEmpty())
	{
		Stats->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 1.0f)
		[
			TableLine({TEXT("STAGE"), TEXT("\u0394V VAC"), TEXT("\u0394V SEA"), TEXT("TWR VAC"), TEXT("TWR SEA"), TEXT("BURN")}, PlanetSimUi::CaptionFont(), DimColor)
		];
	}
	const double G = SurfaceGravity();
	for (int32 Index = 0; Index < Vacuum.Num(); ++Index)
	{
		const vessel::StageInfo& V = Vacuum[Index];
		const double SeaDeltaV = SeaLevel.IsValidIndex(Index) ? SeaLevel[Index].deltaV : 0.0;
		const double SeaTwr = SeaLevel.IsValidIndex(Index) && V.startMass > 0.0 ? SeaLevel[Index].thrust / (V.startMass * G) : 0.0;
		Stats->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
		[
			TableLine({FString::Printf(TEXT("%d"), V.stage), FString::Printf(TEXT("%.0f"), V.deltaV), FString::Printf(TEXT("%.0f"), SeaDeltaV),
				FString::Printf(TEXT("%.2f"), V.startMass > 0.0 ? V.thrust / (V.startMass * G) : 0.0), FString::Printf(TEXT("%.2f"), SeaTwr), FString::Printf(TEXT("%.0f s"), V.burnTime)},
				FigureFont(9.0f), TextColor)
		];
	}
	Stats->AddSlot().AutoHeight().Padding(0.0f, 5.0f, 0.0f, 0.0f)
	[
		Label(FString::Printf(TEXT("\u0394v in m/s. Low orbit takes about %.0f from the ground."), FMath::RoundToDouble(OrbitDeltaV / 100.0) * 100.0), 9, DimColor)
	];
	for (const FString& Warning : D->GetWarnings())
	{
		Stats->AddSlot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 1.0f, 9.0f, 1.0f)[SNew(SBox).WidthOverride(3.0f)[SNew(SImage).Image(PlanetSimUi::White()).ColorAndOpacity(WarningColor)]]
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(Warning, 10, WarningColor)]
		];
	}
}

FString SHangarPanel::Message() const
{
	if (!Director.IsValid())
	{
		return FString();
	}
	const FString Hover = Director->DescribeHover(), Status = Director->GetStatusMessage();
	return Status.IsEmpty() || Hover.IsEmpty() ? Status + Hover : Status + TEXT("   \u00b7   ") + Hover;
}
