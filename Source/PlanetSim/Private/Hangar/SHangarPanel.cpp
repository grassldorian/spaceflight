#include "Hangar/SHangarPanel.h"

#include "Styling/CoreStyle.h"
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

#include "Astro/SolarSystem.h"
#include "Hangar/HangarDirector.h"
#include "Vessels/VesselData.h"

namespace HangarPanelPrivate
{
	const FLinearColor TextColor(0.88f, 0.94f, 1.0f);
	const FLinearColor DimColor(0.6f, 0.65f, 0.7f);
	const FLinearColor WarningColor(1.0f, 0.62f, 0.3f);

	FSlateFontInfo Font(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}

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

	TSharedRef<SWidget> Label(const FString& Text, int32 Size = 10, const FLinearColor& Color = TextColor, bool bBold = false)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
	}
}

void SHangarPanel::Construct(const FArguments& InArgs)
{
	using namespace HangarPanelPrivate;
	Director = InArgs._Director;

	TSharedRef<SWrapBox> Categories = SNew(SWrapBox).UseAllottedSize(true);
	for (const TCHAR* CategoryName : {TEXT("All"), TEXT("Command"), TEXT("Fuel"), TEXT("Propulsion"), TEXT("Structure"), TEXT("Aero")})
	{
		const FString Name = CategoryName;
		Categories->AddSlot().Padding(2.0f)
		[
			SNew(SButton)
			.Text(FText::FromString(Name))
			.OnClicked_Lambda([this, Name]() {
				Category = Name;
				RebuildPartList();
				return FReply::Handled();
			})
		];
	}

	auto ActionButton = [](const FText& Text, TFunction<void()> Action) {
		return SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(Text)
			.OnClicked_Lambda([Action]() {
				Action();
				return FReply::Handled();
			});
	};

	ChildSlot
	[
		SNew(SOverlay)
		// Part palette.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(8.0f)
			[
				SNew(SBox).WidthOverride(300.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Label(TEXT("Parts"), 14, FLinearColor::White, true)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
					[
						SNew(SEditableTextBox)
						.HintText(INVTEXT("Search parts"))
						.OnTextChanged_Lambda([this](const FText& Text) {
							Filter = Text.ToString();
							RebuildPartList();
						})
					]
					+ SVerticalBox::Slot().AutoHeight()[Categories]
					+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 6.0f)
					[
						SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(PartList, SVerticalBox)]
					]
				]
			]
		]
		// Craft panel.
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill).Padding(10.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(8.0f)
			[
				SNew(SBox).WidthOverride(380.0f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Label(TEXT("Craft"), 14, FLinearColor::White, true)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
						[
							SNew(SEditableTextBox)
							.Text_Lambda([this]() { return Director.IsValid() ? FText::FromString(Director->GetCraftName()) : FText(); })
							.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type) {
								if (Director.IsValid())
								{
									Director->SetCraftName(Text.ToString());
								}
							})
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[ActionButton(INVTEXT("New"), [this]() { if (Director.IsValid()) { Director->NewCraft(); } })]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[ActionButton(INVTEXT("Save"), [this]() { FString Error; if (Director.IsValid()) { Director->SaveCraft(Error); } })]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[ActionButton(INVTEXT("Load"), [this]() { bShowLoadList = !bShowLoadList; RebuildDynamic(); })]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[ActionButton(INVTEXT("Launch"), [this]() { if (Director.IsValid()) { Director->Launch(); } })]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f)[ActionButton(INVTEXT("Engine Lab"), [this]() { if (Director.IsValid()) { Director->VisitEngineLab(); } })]
						]
						+ SVerticalBox::Slot().AutoHeight()[SAssignNew(LoadList, SVerticalBox)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
						[
							SNew(STextBlock).Text_Lambda([this]() { return StatsText(); }).Font(Font(10)).ColorAndOpacity(TextColor).AutoWrapText(true)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Label(TEXT("Selected part"), 12, FLinearColor::White, true)]
						+ SVerticalBox::Slot().AutoHeight()[SAssignNew(SelectedBox, SVerticalBox)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 2.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(TEXT("Staging"), 12, FLinearColor::White, true)]
							+ SHorizontalBox::Slot().AutoWidth()[ActionButton(INVTEXT("Auto-stage"), [this]() { if (Director.IsValid()) { Director->AutoStage(); } })]
						]
						+ SVerticalBox::Slot().AutoHeight()[SAssignNew(StageList, SVerticalBox)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f)
						[
							SNew(STextBlock).Text_Lambda([this]() { return WarningsText(); }).Font(Font(10)).ColorAndOpacity(WarningColor).AutoWrapText(true)
						]
					]
				]
			]
		]
		// Hint line.
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 16.0f)
		[
			SNew(SBorder).BorderImage(&Background).Padding(8.0f)
			[
				SNew(STextBlock).Text_Lambda([this]() { return HintText(); }).Font(Font(10)).ColorAndOpacity(TextColor)
			]
		]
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
		PartList->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
		[
			SNew(SButton)
			.ToolTipText(FText::FromString(PartSummary(Def)))
			.OnClicked_Lambda([this, Id]() {
				if (Director.IsValid())
				{
					Director->HoldNewPart(Id);
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(PartName, 10)]
				+ SHorizontalBox::Slot().AutoWidth()[Label(Mass, 9, DimColor)]
			]
		];
	}
}

void SHangarPanel::RebuildDynamic()
{
	using namespace HangarPanelPrivate;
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
			LoadList->AddSlot().AutoHeight().Padding(8.0f, 1.0f)
			[
				SNew(SButton)
				.Text(FText::FromString(Name))
				.OnClicked_Lambda([this, Name]() {
					FString Error;
					if (Director.IsValid())
					{
						Director->LoadCraft(Name, Error);
					}
					bShowLoadList = false;
					RebuildDynamic();
					return FReply::Handled();
				})
			];
		}
	}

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
		SelectedBox->AddSlot().AutoHeight()[Label(FString::Printf(TEXT("%s  (%.2f t dry, stage %d)"), *Name(Def), Def.dryMass / 1000.0, Part.stage))];
		if (Def.procedural)
		{
			const vessel::ProceduralShape Shape = *Def.procedural;
			const bool bAdapter = Shape.kind == vessel::ProceduralKind::Adapter;
			const vessel::AttachNode* Top = Def.FindNode("top");
			const float Diameter = static_cast<float>(2.0 * (Def.profile.empty() ? 0.0 : Def.profile.front().radius));
			const float Length = static_cast<float>(Def.Height());
			const float TopDiameter = static_cast<float>(Top ? Top->size : Diameter);
			auto SizeRow = [&](const TCHAR* Caption, float Value, float Min, float Max, int32 Which) {
				SelectedBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.45f).VAlign(VAlign_Center)[Label(Caption, 10, DimColor)]
					+ SHorizontalBox::Slot().FillWidth(0.55f)
					[
						SNew(SSpinBox<float>)
						.MinValue(Min)
						.MaxValue(Max)
						.Delta(0.1f)
						.Value(Value)
						.OnValueChanged_Lambda([this, Which](float NewValue) { ApplySize(Which, NewValue, false); })
						.OnValueCommitted_Lambda([this, Which](float NewValue, ETextCommit::Type) { ApplySize(Which, NewValue, true); })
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
		SelectedBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SButton)
			.Text(INVTEXT("Delete part (and what hangs below it)"))
			.OnClicked_Lambda([this]() {
				if (Director.IsValid())
				{
					Director->DeleteSelected();
				}
				return FReply::Handled();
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
		FString Header = FString::Printf(TEXT("Stage %d"), Stage);
		for (const vessel::StageInfo& Info : D->GetStagesVacuum())
		{
			if (Info.stage == Stage && Info.startMass > 0.0)
			{
				Header += FString::Printf(TEXT("   %.0f m/s   TWR %.2f"), Info.deltaV, Info.thrust / (Info.startMass * G));
			}
		}
		StageList->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 1.0f)[Label(Header, 10, FLinearColor(0.6f, 0.85f, 1.0f), true)];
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
			StageList->AddSlot().AutoHeight().Padding(8.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(RowText, 10)]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(INVTEXT("Earlier")).ToolTipText(INVTEXT("Fire one stage earlier"))
					.OnClicked_Lambda([this, Index]() { if (Director.IsValid()) { Director->MovePartStage(Index, -1); } return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(INVTEXT("Later")).ToolTipText(INVTEXT("Fire one stage later"))
					.OnClicked_Lambda([this, Index]() { if (Director.IsValid()) { Director->MovePartStage(Index, 1); } return FReply::Handled(); })
				]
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

FText SHangarPanel::StatsText() const
{
	if (!Director.IsValid())
	{
		return FText();
	}
	const AHangarDirector* D = Director.Get();
	if (D->GetCraft().parts.empty())
	{
		return INVTEXT("Pick a command part from the list to start a craft.");
	}
	const double G = HangarPanelPrivate::SurfaceGravity();
	FString Text = FString::Printf(TEXT("%d parts   %.1f t   %.1f m tall\n"), static_cast<int32>(D->GetCraft().parts.size()),
		D->GetTotalMass() / 1000.0, D->GetHeight());
	double Total = 0.0;
	const TArray<vessel::StageInfo>& Vacuum = D->GetStagesVacuum();
	const TArray<vessel::StageInfo>& SeaLevel = D->GetStagesSeaLevel();
	for (int32 Index = 0; Index < Vacuum.Num(); ++Index)
	{
		const vessel::StageInfo& V = Vacuum[Index];
		const double Sl = SeaLevel.IsValidIndex(Index) ? SeaLevel[Index].deltaV : 0.0;
		const double SlTwr = SeaLevel.IsValidIndex(Index) && V.startMass > 0.0 ? SeaLevel[Index].thrust / (V.startMass * G) : 0.0;
		Text += FString::Printf(TEXT("Stage %d: %5.0f m/s vac (%4.0f SL), TWR %.2f vac / %.2f SL, %3.0f s\n"), V.stage, V.deltaV, Sl,
			V.startMass > 0.0 ? V.thrust / (V.startMass * G) : 0.0, SlTwr, V.burnTime);
		Total += V.deltaV;
	}
	Text += FString::Printf(TEXT("Total: %.0f m/s in vacuum (LEO needs ~9,400 m/s from the ground)"), Total);
	return FText::FromString(Text);
}

FText SHangarPanel::WarningsText() const
{
	if (!Director.IsValid() || Director->GetWarnings().Num() == 0)
	{
		return FText();
	}
	return FText::FromString(TEXT("! ") + FString::Join(Director->GetWarnings(), TEXT("\n! ")));
}

FText SHangarPanel::HintText() const
{
	if (!Director.IsValid())
	{
		return FText();
	}
	FString Text = Director->DescribeHover();
	if (!Director->GetStatusMessage().IsEmpty())
	{
		Text = Director->GetStatusMessage() + (Text.IsEmpty() ? FString() : TEXT("   |   ") + Text);
	}
	Text += FString::Printf(TEXT("   |   Symmetry %dx (X)   R rotate   Ctrl+Z undo   Right-drag orbit, wheel zoom, middle-drag height"), Director->GetSymmetry());
	return FText::FromString(Text);
}
