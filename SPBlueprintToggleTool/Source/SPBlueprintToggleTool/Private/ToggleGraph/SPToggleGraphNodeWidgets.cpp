#include "SPToggleGraphNodeWidgets.h"

#include "AssetThumbnail.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Framework/Application/SlateApplication.h"
#include "GraphEditorSettings.h"
#include "SPToggleGraph.h"
#include "SPToggleGraphNodes.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInterface.h"
#include "PropertyCustomizationHelpers.h"
#include "SGraphPin.h"
#include "SNodePanel.h"
#include "Styling/AppStyle.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SPToggleGraphNodeWidgets"

namespace SPToggleGraphNodeWidgets
{
	constexpr float FieldLabelWidth = 92.0f;
	constexpr float NodeMinWidth = 250.0f;
}

// ---------------------------------------------------------------- base

void SSPToggleGraphNode::Construct(const FArguments& InArgs, USPToggleGraphNode* InNode)
{
	GraphNode = InNode;
	SetCursor(EMouseCursor::CardinalCross);
	UpdateGraphNode();
}

USPToggleGraphNode* SSPToggleGraphNode::GetToggleNode() const
{
	return Cast<USPToggleGraphNode>(GraphNode);
}

bool SSPToggleGraphNode::IsNodeCollapsed() const
{
	const USPToggleGraphNode* Node = GetToggleNode();
	return Node && Node->IsCollapsed();
}

TSharedRef<SWidget> SSPToggleGraphNode::CreateTitleWidget(TSharedPtr<SNodeTitle> NodeTitle)
{
	TSharedRef<SWidget> Title = SGraphNode::CreateTitleWidget(NodeTitle);
	if (!IsNodeCollapsed())
	{
		return Title;
	}
	TWeakObjectPtr<USPToggleGraphNode> WeakNode = GetToggleNode();
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			Title
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.78f))
			.Text_Lambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->GetCollapsedSummary()) : FText::GetEmpty(); })
		];
}

TSharedRef<SWidget> SSPToggleGraphNode::CreateTitleRightWidget()
{
	const USPToggleGraphNode* Node = GetToggleNode();
	if (!Node || !Node->CanCollapse())
	{
		return SNullWidget::NullWidget;
	}
	TWeakObjectPtr<USPToggleGraphNode> WeakNode = GetToggleNode();
	const bool bCollapsedNow = Node->IsCollapsed();
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "NoBorder")
		.ContentPadding(FMargin(4.0f, 2.0f))
		.VAlign(VAlign_Center)
		.ToolTipText(bCollapsedNow ? LOCTEXT("ExpandButtonTooltip", "Expand: show the fields again") : LOCTEXT("CollapseButtonTooltip", "Collapse: show only the title, a summary and the pins"))
		.OnClicked_Lambda([WeakNode]()
		{
			if (WeakNode.IsValid())
			{
				WeakNode->SetCollapsedInline(!WeakNode->IsCollapsed());
			}
			return FReply::Handled();
		})
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush(bCollapsedNow ? "TreeArrow_Collapsed" : "TreeArrow_Expanded"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];
}

FSlateFontInfo SSPToggleGraphNode::FieldFont()
{
	return FCoreStyle::GetDefaultFontStyle("Regular", 9);
}

TSharedRef<SWidget> SSPToggleGraphNode::CreateNodeContentArea()
{
	using namespace SPToggleGraphNodeWidgets;
	bShowingFields = !IsNodeCollapsed();
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("NoBorder"))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SBox)
			.MinDesiredWidth(NodeMinWidth)
			[
				SNew(SVerticalBox)
				// Output pin on the right, directly below the title.
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SNullWidget::NullWidget
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.HAlign(HAlign_Right)
					[
						SAssignNew(RightNodeBox, SVerticalBox)
					]
				]
				// Editable parameters (hidden while collapsed; the pins stay).
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(bShowingFields ? FMargin(8.0f, 2.0f, 8.0f, 4.0f) : FMargin(0.0f))
				[
					bShowingFields ? CreateFieldsArea() : SNullWidget::NullWidget
				]
				// Input pins on the left.
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(LeftNodeBox, SVerticalBox)
				]
			]
		];
}

void SSPToggleGraphNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	if (PinToAdd->GetDirection() != EGPD_Input)
	{
		SGraphNode::AddPin(PinToAdd);
		return;
	}
	PinToAdd->SetOwner(SharedThis(this));
	const UGraphEditorSettings* GraphSettings = GetDefault<UGraphEditorSettings>();
	LeftNodeBox->AddSlot()
		.AutoHeight()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		.Padding(GraphSettings->GetInputPinPadding())
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				PinToAdd
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(FMargin(6.0f, 0.0f, 8.0f, 0.0f))
			[
				IsNodeCollapsed() ? CreateCollapsedPinExtra(PinToAdd->GetPinObj()) : CreateInputPinExtra(PinToAdd->GetPinObj())
			]
		];
	InputPins.Add(PinToAdd);
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeTextField(const FText& Label, TAttribute<FText> Value, const FText& Hint, TFunction<void(const FString&)> OnCommit, const FText& Tooltip) const
{
	using namespace SPToggleGraphNodeWidgets;
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(FieldLabelWidth)
			[
				SNew(STextBlock)
				.Font(FieldFont())
				.Text(Label)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(SEditableTextBox)
			.Font(FieldFont())
			.Text(Value)
			.HintText(Hint)
			.ToolTipText(Tooltip)
			.SelectAllTextWhenFocused(true)
			.OnTextCommitted_Lambda([OnCommit](const FText& Text, ETextCommit::Type)
			{
				OnCommit(Text.ToString());
			})
		];
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeCounterField(const FText& Label, TAttribute<FText> Value, TFunction<void(int32)> OnStep) const
{
	auto MakeStepButton = [OnStep](const FText& Glyph, const FText& Tooltip, const int32 Delta)
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(6.0f, 1.0f))
			.ToolTipText(Tooltip)
			.OnClicked_Lambda([OnStep, Delta]()
			{
				OnStep(Delta);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
				.Text(Glyph)
			];
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f))
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.Text(Label)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.HAlign(HAlign_Center)
				.Padding(FMargin(4.0f, 2.0f))
				[
					SNew(STextBlock)
					.Font(FieldFont())
					.Text(Value)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(FMargin(2.0f, 0.0f, 0.0f, 0.0f))
			[
				MakeStepButton(LOCTEXT("Plus", "+"), LOCTEXT("PlusTooltip", "Increase"), 1)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				MakeStepButton(LOCTEXT("Minus", "-"), LOCTEXT("MinusTooltip", "Decrease"), -1)
			]
		];
}

FText SSPToggleGraphNode::MakeInitialOptionText(const USPToggleGraphNode_SwitchBase* Node)
{
	if (!Node)
	{
		return FText::GetEmpty();
	}
	const FString OptionLabel = Node->GetOptionLabel(Node->InitialOption).TrimStartAndEnd();
	return OptionLabel.IsEmpty()
		? FText::Format(LOCTEXT("InitialOptionPlain", "Option {0}"), FText::AsNumber(Node->InitialOption + 1))
		: FText::Format(LOCTEXT("InitialOptionLabeled", "Option {0} ({1})"), FText::AsNumber(Node->InitialOption + 1), FText::FromString(OptionLabel));
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeOptionLabelBox(USPToggleGraphNode_SwitchBase* Node, const int32 Option) const
{
	TWeakObjectPtr<USPToggleGraphNode_SwitchBase> WeakNode = Node;
	return SNew(SBox)
		.MinDesiredWidth(110.0f)
		[
			SNew(SEditableTextBox)
			.Font(FieldFont())
			.Text_Lambda([WeakNode, Option]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->GetOptionLabel(Option)) : FText::GetEmpty(); })
			.HintText(LOCTEXT("OptionLabelHint", "Note (not shown in game)"))
			.ToolTipText(LOCTEXT("OptionLabelTooltip", "Note for this option, for this graph only. It is not shown in game: the panel shows the option number (current / total). A collapsed switch shows it next to the option pin."))
			.SelectAllTextWhenFocused(true)
			.OnTextCommitted_Lambda([WeakNode, Option](const FText& Text, ETextCommit::Type)
			{
				if (WeakNode.IsValid())
				{
					WeakNode->SetOptionLabelInline(Option, Text.ToString());
				}
			})
		];
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeAssetPicker(UClass* AllowedClass, TFunction<FString()> GetPath, TFunction<void(UObject*)> OnPick, const FText& Tooltip) const
{
	return SNew(SBox)
		.MinDesiredWidth(220.0f)
		.ToolTipText(Tooltip)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(AllowedClass)
			.ObjectPath_Lambda([GetPath]() { return GetPath(); })
			.OnObjectChanged_Lambda([OnPick](const FAssetData& Asset) { OnPick(Asset.IsValid() ? Asset.GetAsset() : nullptr); })
			.AllowClear(true)
			.DisplayUseSelected(true)
			.DisplayBrowse(true)
			.DisplayThumbnail(true)
			.ThumbnailPool(UThumbnailManager::Get().GetSharedThumbnailPool())
			.ThumbnailSizeOverride(FIntPoint(40, 40))
		];
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeMaterialPartButton() const
{
	return SNew(SComboButton)
		.ContentPadding(FMargin(4.0f, 1.0f))
		.ToolTipText(LOCTEXT("MaterialPartTooltip", "Pick a material of the preview mesh: a part with every slot that uses it is added and connected to the next free input. The slots are looked up again on compile."))
		.OnGetMenuContent(this, &SSPToggleGraphNode::MakeMaterialPartMenu)
		.ButtonContent()
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.Text(LOCTEXT("MaterialPartButton", "Add part from material..."))
		];
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeMaterialPartMenu() const
{
	USPToggleGraphNode_SwitchBase* Switch = Cast<USPToggleGraphNode_SwitchBase>(GetToggleNode());
	const USPToggleGraph* Asset = Switch ? Switch->GetToggleGraphAsset() : nullptr;
	USkeletalMesh* Mesh = Asset ? Asset->ResolvePreviewMesh() : nullptr;
	if (!Switch || !Switch->AcceptsTargetParts() || !Mesh)
	{
		return SNew(SBox)
			.Padding(8.0f)
			.MaxDesiredWidth(320.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(LOCTEXT("NoPreviewMeshAnalyze", "No preview mesh. Set the asset's Anim Blueprint (click empty graph space to show the asset details)."))
			];
	}
	TWeakObjectPtr<USPToggleGraphNode_SwitchBase> WeakSwitch = Switch;
	const TSharedPtr<FAssetThumbnailPool> Pool = UThumbnailManager::Get().GetSharedThumbnailPool();
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	TArray<UMaterialInterface*> Seen;
	for (const FSkeletalMaterial& MeshMaterial : Mesh->GetMaterials())
	{
		UMaterialInterface* Material = MeshMaterial.MaterialInterface;
		if (!Material || Seen.Contains(Material))
		{
			continue;
		}
		Seen.Add(Material);
		const TArray<int32> Slots = USPToggleGraphNode_Part::FindSlotsUsingMaterial(Mesh, Material);
		const bool bAdded = Switch->FindTargetPartWithMaterial(Material) != nullptr;
		const FString SlotText = FString::Printf(TEXT("Slots %s%s"),
			*FString::JoinBy(Slots, TEXT(", "), [](const int32 Slot) { return FString::FromInt(Slot); }),
			bAdded ? TEXT("  (already connected)") : TEXT(""));
		const TSharedRef<FAssetThumbnail> Thumbnail = MakeShared<FAssetThumbnail>(Material, 64, 64, Pool);
		TWeakObjectPtr<UMaterialInterface> WeakMaterial = Material;
		Rows->AddSlot()
			.AutoHeight()
			.Padding(FMargin(2.0f))
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.IsEnabled(!bAdded)
				.OnClicked_Lambda([WeakSwitch, WeakMaterial]()
				{
					if (WeakSwitch.IsValid() && WeakMaterial.IsValid())
					{
						WeakSwitch->AddPartFromMaterial(WeakMaterial.Get());
					}
					FSlateApplication::Get().DismissAllMenus();
					return FReply::Handled();
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(64.0f)
						.HeightOverride(64.0f)
						[
							Thumbnail->MakeThumbnailWidget()
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
							.Text(FText::FromString(Material->GetName()))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Font(FieldFont())
							.Text(FText::FromString(SlotText))
						]
					]
				]
			];
	}
	return SNew(SBox)
		.MinDesiredWidth(360.0f)
		.MaxDesiredHeight(560.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				Rows
			]
		];
}

int32 SSPToggleGraphNode::GetDynamicInputIndex(const UEdGraphPin* Pin) const
{
	const USPToggleGraphNode* Node = GetToggleNode();
	for (int32 Index = 0; Node && Pin && Index < Node->GetDynamicInputCount(); ++Index)
	{
		if (Node->GetDynamicInputPin(Index) == Pin)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FText SSPToggleGraphNode::MakeConnectedPartText(const USPToggleGraphNode_Part* Part)
{
	if (!Part)
	{
		return LOCTEXT("ConnectPart", "Connect a part");
	}
	const FString Slots = Part->GetMaterialIDsText();
	const FString Material = Part->SourceMaterial.IsNull() ? FString() : FString::Printf(TEXT(" (%s)"), *Part->SourceMaterial.GetAssetName());
	return Slots.IsEmpty()
		? FText::Format(LOCTEXT("PartNoSlots", "No slots{0}"), FText::FromString(Material))
		: FText::Format(LOCTEXT("PartSlots", "Slots {0}{1}"), FText::FromString(Slots), FText::FromString(Material));
}

TSharedRef<SWidget> SSPToggleGraphNode::MakeSwitchHeader(USPToggleGraphNode_SwitchBase* Node) const
{
	TWeakObjectPtr<USPToggleGraphNode_SwitchBase> WeakNode = Node;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("CommentField", "Comment:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->Label) : FText::GetEmpty(); }),
				LOCTEXT("SwitchCommentHint", "Note (not shown in game)"),
				[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetLabelInline(Value); } },
				LOCTEXT("SwitchCommentTooltip", "Note for this graph only. It is not shown in game: the panel row is named after the variable."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("VariableField", "Variable:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->VariableName) : FText::GetEmpty(); }),
				LOCTEXT("VariableHint", "Auto from key"),
				[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetVariableNameInline(Value); } })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("KeyField", "Key:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->KeyName) : FText::GetEmpty(); }),
				LOCTEXT("KeyHint", "e.g. alt 6"),
				[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetKeyNameInline(Value); } })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeCounterField(
				LOCTEXT("OptionCountField", "Option count:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::AsNumber(WeakNode->OptionCount) : FText::GetEmpty(); }),
				[WeakNode](const int32 Delta) { if (WeakNode.IsValid()) { WeakNode->SetOptionCountInline(WeakNode->OptionCount + Delta); } })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeCounterField(
				LOCTEXT("InitialOptionField", "Initial option:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return MakeInitialOptionText(WeakNode.Get()); }),
				[WeakNode](const int32 Delta) { if (WeakNode.IsValid()) { WeakNode->SetInitialOptionInline(WeakNode->InitialOption + Delta); } })
		];
}

// ---------------------------------------------------------------- switch

void SSPToggleGraphNode_Switch::Construct(const FArguments& InArgs, USPToggleGraphNode_Switch* InNode)
{
	SSPToggleGraphNode::Construct(SSPToggleGraphNode::FArguments(), InNode);
}

USPToggleGraphNode_Switch* SSPToggleGraphNode_Switch::GetSwitch() const
{
	return Cast<USPToggleGraphNode_Switch>(GraphNode);
}

TSharedRef<SWidget> SSPToggleGraphNode_Switch::CreateFieldsArea()
{
	return MakeSwitchHeader(GetSwitch());
}

TSharedRef<SWidget> SSPToggleGraphNode_Switch::CreateCollapsedPinExtra(UEdGraphPin* Pin)
{
	USPToggleGraphNode_Switch* Switch = GetSwitch();
	const int32 Option = Switch ? Switch->GetOptionIndex(Pin) : INDEX_NONE;
	const FString OptionLabel = Option == INDEX_NONE ? FString() : Switch->GetOptionLabel(Option).TrimStartAndEnd();
	if (OptionLabel.IsEmpty())
	{
		return SNullWidget::NullWidget;
	}
	return SNew(STextBlock)
		.Font(FieldFont())
		.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.78f))
		.Text(FText::FromString(OptionLabel));
}

TSharedRef<SWidget> SSPToggleGraphNode_Switch::CreateInputPinExtra(UEdGraphPin* Pin)
{
	USPToggleGraphNode_Switch* Switch = GetSwitch();
	const int32 Option = Switch ? Switch->GetOptionIndex(Pin) : INDEX_NONE;
	if (Option == INDEX_NONE)
	{
		return SNullWidget::NullWidget;
	}
	return MakeOptionLabelBox(Switch, Option);
}

// ---------------------------------------------------------------- texture switch

void SSPToggleGraphNode_TextureSwitch::Construct(const FArguments& InArgs, USPToggleGraphNode_TextureSwitch* InNode)
{
	SSPToggleGraphNode::Construct(SSPToggleGraphNode::FArguments(), InNode);
}

USPToggleGraphNode_TextureSwitch* SSPToggleGraphNode_TextureSwitch::GetTextureSwitch() const
{
	return Cast<USPToggleGraphNode_TextureSwitch>(GraphNode);
}

TSharedRef<SWidget> SSPToggleGraphNode_TextureSwitch::MakeParameterMenu() const
{
	USPToggleGraphNode_TextureSwitch* Node = GetTextureSwitch();
	const TArray<FName> Candidates = Node ? Node->GetCandidateParameters() : TArray<FName>();
	if (Candidates.IsEmpty())
	{
		return SNew(SBox)
			.Padding(8.0f)
			.MaxDesiredWidth(320.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(LOCTEXT("NoParameters", "Connect parts to the Target inputs to list the texture parameters their materials share, or type a parameter name."))
			];
	}
	TWeakObjectPtr<USPToggleGraphNode_TextureSwitch> WeakNode = Node;
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	for (const FName Candidate : Candidates)
	{
		Rows->AddSlot()
			.AutoHeight()
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.OnClicked_Lambda([WeakNode, Candidate]()
				{
					if (WeakNode.IsValid())
					{
						WeakNode->SetParameterNameInline(Candidate.ToString());
					}
					FSlateApplication::Get().DismissAllMenus();
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(FieldFont())
					.Text(FText::FromName(Candidate))
				]
			];
	}
	return SNew(SBox)
		.MaxDesiredHeight(360.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				Rows
			]
		];
}

TSharedRef<SWidget> SSPToggleGraphNode_TextureSwitch::CreateFieldsArea()
{
	USPToggleGraphNode_TextureSwitch* Node = GetTextureSwitch();
	TWeakObjectPtr<USPToggleGraphNode_TextureSwitch> WeakNode = Node;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeSwitchHeader(Node)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 3.0f, 0.0f, 1.0f))
		[
			MakeMaterialPartButton()
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 3.0f, 0.0f, 1.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				MakeTextField(
					LOCTEXT("ParameterField", "Parameter:"),
					TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->ParameterName) : FText::GetEmpty(); }),
					LOCTEXT("ParameterHint", "e.g. BaseColor"),
					[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetParameterNameInline(Value); } },
					LOCTEXT("ParameterTooltip", "Texture parameter set on every target. The list shows the texture parameters all connected materials have."))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(FMargin(2.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(SComboButton)
				.ContentPadding(FMargin(2.0f, 1.0f))
				.ToolTipText(LOCTEXT("ParameterListTooltip", "Pick a texture parameter of the target materials."))
				.OnGetMenuContent(this, &SSPToggleGraphNode_TextureSwitch::MakeParameterMenu)
			]
		];
	for (int32 Option = 0; Node && Option < Node->OptionCount; ++Option)
	{
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 1.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(SPToggleGraphNodeWidgets::FieldLabelWidth)
					[
						SNew(STextBlock)
						.Font(FieldFont())
						.Text(FText::Format(LOCTEXT("OptionRow", "Option {0}:"), FText::AsNumber(Option + 1)))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					MakeOptionLabelBox(Node, Option)
				]
			];
	}
	return Box;
}

TSharedRef<SWidget> SSPToggleGraphNode_TextureSwitch::CreateInputPinExtra(UEdGraphPin* Pin)
{
	USPToggleGraphNode_TextureSwitch* Node = GetTextureSwitch();
	const int32 Target = GetDynamicInputIndex(Pin);
	if (!Node || Target == INDEX_NONE)
	{
		return SNullWidget::NullWidget;
	}
	TWeakObjectPtr<USPToggleGraphNode_TextureSwitch> WeakNode = Node;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.Text_Lambda([WeakNode, Target]() { return WeakNode.IsValid() ? MakeConnectedPartText(WeakNode->GetTargetPart(Target)) : FText::GetEmpty(); })
		];
	if (!Node->GetTargetPart(Target))
	{
		return Box;
	}
	for (int32 Option = 0; Option < Node->OptionCount; ++Option)
	{
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 1.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(STextBlock)
					.Font(FieldFont())
					.Text(FText::AsNumber(Option + 1))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					MakeAssetPicker(
						UTexture::StaticClass(),
						[WeakNode, Target, Option]() { return WeakNode.IsValid() ? WeakNode->GetTargetTexture(Target, Option).ToSoftObjectPath().ToString() : FString(); },
						[WeakNode, Target, Option](UObject* Picked) { if (WeakNode.IsValid()) { WeakNode->SetTargetTextureInline(Target, Option, Cast<UTexture>(Picked)); } },
						FText::Format(LOCTEXT("TargetTextureTooltip", "Texture for option {0}. Empty keeps the material's own texture."), FText::AsNumber(Option + 1)))
				]
			];
	}
	return Box;
}

// ---------------------------------------------------------------- material switch

void SSPToggleGraphNode_MaterialSwitch::Construct(const FArguments& InArgs, USPToggleGraphNode_MaterialSwitch* InNode)
{
	SSPToggleGraphNode::Construct(SSPToggleGraphNode::FArguments(), InNode);
}

USPToggleGraphNode_MaterialSwitch* SSPToggleGraphNode_MaterialSwitch::GetMaterialSwitch() const
{
	return Cast<USPToggleGraphNode_MaterialSwitch>(GraphNode);
}

TSharedRef<SWidget> SSPToggleGraphNode_MaterialSwitch::CreateFieldsArea()
{
	USPToggleGraphNode_MaterialSwitch* Node = GetMaterialSwitch();
	TWeakObjectPtr<USPToggleGraphNode_MaterialSwitch> WeakNode = Node;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeSwitchHeader(Node)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 3.0f, 0.0f, 1.0f))
		[
			MakeMaterialPartButton()
		];
	for (int32 Option = 0; Node && Option < Node->OptionCount; ++Option)
	{
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 2.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(SPToggleGraphNodeWidgets::FieldLabelWidth)
						[
							SNew(STextBlock)
							.Font(FieldFont())
							.Text(FText::Format(LOCTEXT("MaterialOptionRow", "Option {0}:"), FText::AsNumber(Option + 1)))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						MakeOptionLabelBox(Node, Option)
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
				[
					MakeAssetPicker(
						UMaterialInterface::StaticClass(),
						[WeakNode, Option]() { return WeakNode.IsValid() ? WeakNode->GetOptionMaterial(Option).ToSoftObjectPath().ToString() : FString(); },
						[WeakNode, Option](UObject* Picked) { if (WeakNode.IsValid()) { WeakNode->SetOptionMaterialInline(Option, Cast<UMaterialInterface>(Picked)); } },
						FText::Format(LOCTEXT("OptionMaterialTooltip", "Material for option {0}. Empty restores each slot's original material."), FText::AsNumber(Option + 1)))
				]
			];
	}
	return Box;
}

TSharedRef<SWidget> SSPToggleGraphNode_MaterialSwitch::CreateInputPinExtra(UEdGraphPin* Pin)
{
	USPToggleGraphNode_MaterialSwitch* Node = GetMaterialSwitch();
	const int32 Input = GetDynamicInputIndex(Pin);
	if (!Node || Input == INDEX_NONE)
	{
		return SNullWidget::NullWidget;
	}
	TWeakObjectPtr<USPToggleGraphNode_MaterialSwitch> WeakNode = Node;
	return SNew(STextBlock)
		.Font(FieldFont())
		.Text_Lambda([WeakNode, Input]() { return WeakNode.IsValid() ? MakeConnectedPartText(WeakNode->GetSlotsPart(Input)) : FText::GetEmpty(); });
}

// ---------------------------------------------------------------- part

void SSPToggleGraphNode_Part::Construct(const FArguments& InArgs, USPToggleGraphNode_Part* InNode)
{
	SSPToggleGraphNode::Construct(SSPToggleGraphNode::FArguments(), InNode);
}

USPToggleGraphNode_Part* SSPToggleGraphNode_Part::GetPart() const
{
	return Cast<USPToggleGraphNode_Part>(GraphNode);
}

TSharedRef<SWidget> SSPToggleGraphNode_Part::CreateFieldsArea()
{
	TWeakObjectPtr<USPToggleGraphNode_Part> WeakNode = GetPart();
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("PartCommentField", "Comment:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->Label) : FText::GetEmpty(); }),
				FText::GetEmpty(),
				[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetLabelInline(Value); } })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("MaterialIDsField", "Material IDs:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->GetMaterialIDsText()) : FText::GetEmpty(); }),
				LOCTEXT("MaterialIDsHint", "e.g. 1, 2, 12"),
				[WeakNode](const FString& Value)
				{
					TArray<int32> IDs;
					if (WeakNode.IsValid() && USPToggleGraphNode_Part::ParseMaterialIDs(Value, IDs))
					{
						WeakNode->SetMaterialIDsInline(IDs);
					}
				},
				LOCTEXT("MaterialIDsTooltip", "Material slot indices. Typing IDs by hand stops following the material the part was made from."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 2.0f, 0.0f, 1.0f))
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.78f))
			.Visibility_Lambda([WeakNode]() { return WeakNode.IsValid() && WeakNode->HasSlotNames() ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text_Lambda([WeakNode]()
			{
				return WeakNode.IsValid()
					? FText::Format(LOCTEXT("SlotNames", "Slots: {0}"), FText::FromString(WeakNode->GetSlotNamesText()))
					: FText::GetEmpty();
			})
			.ToolTipText(LOCTEXT("SlotNamesTooltip", "The preview mesh's slot name of each Material ID. If slots are added or removed on the mesh, press Refresh to move the IDs back onto these slots."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 2.0f, 0.0f, 1.0f))
		[
			SNew(STextBlock)
			.Font(FieldFont())
			.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.78f))
			.Visibility_Lambda([WeakNode]() { return WeakNode.IsValid() && !WeakNode->SourceMaterial.IsNull() ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text_Lambda([WeakNode]()
			{
				return WeakNode.IsValid()
					? FText::Format(LOCTEXT("FromMaterial", "From material {0}"), FText::FromString(WeakNode->SourceMaterial.GetAssetName()))
					: FText::GetEmpty();
			})
			.ToolTipText(LOCTEXT("FromMaterialTooltip", "The slots are looked up on the preview mesh again on compile."))
		];
}

// ---------------------------------------------------------------- group

void SSPToggleGraphNode_Group::Construct(const FArguments& InArgs, USPToggleGraphNode_Group* InNode)
{
	SSPToggleGraphNode::Construct(SSPToggleGraphNode::FArguments(), InNode);
}

USPToggleGraphNode_Group* SSPToggleGraphNode_Group::GetGroup() const
{
	return Cast<USPToggleGraphNode_Group>(GraphNode);
}

TSharedRef<SWidget> SSPToggleGraphNode_Group::CreateFieldsArea()
{
	TWeakObjectPtr<USPToggleGraphNode_Group> WeakNode = GetGroup();
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 1.0f))
		[
			MakeTextField(
				LOCTEXT("GroupCommentField", "Comment:"),
				TAttribute<FText>::CreateLambda([WeakNode]() { return WeakNode.IsValid() ? FText::FromString(WeakNode->Label) : FText::GetEmpty(); }),
				FText::GetEmpty(),
				[WeakNode](const FString& Value) { if (WeakNode.IsValid()) { WeakNode->SetLabelInline(Value); } })
		];
}

// ---------------------------------------------------------------- factory

TSharedPtr<SGraphNode> FSPToggleGraphNodeFactory::CreateNode(UEdGraphNode* Node) const
{
	if (USPToggleGraphNode_Switch* Switch = Cast<USPToggleGraphNode_Switch>(Node))
	{
		return SNew(SSPToggleGraphNode_Switch, Switch);
	}
	if (USPToggleGraphNode_TextureSwitch* TextureSwitch = Cast<USPToggleGraphNode_TextureSwitch>(Node))
	{
		return SNew(SSPToggleGraphNode_TextureSwitch, TextureSwitch);
	}
	if (USPToggleGraphNode_MaterialSwitch* MaterialSwitch = Cast<USPToggleGraphNode_MaterialSwitch>(Node))
	{
		return SNew(SSPToggleGraphNode_MaterialSwitch, MaterialSwitch);
	}
	if (USPToggleGraphNode_Part* Part = Cast<USPToggleGraphNode_Part>(Node))
	{
		return SNew(SSPToggleGraphNode_Part, Part);
	}
	if (USPToggleGraphNode_Group* Group = Cast<USPToggleGraphNode_Group>(Node))
	{
		return SNew(SSPToggleGraphNode_Group, Group);
	}
	if (USPToggleGraphNode* ToggleNode = Cast<USPToggleGraphNode>(Node))
	{
		return SNew(SSPToggleGraphNode, ToggleNode);
	}
	return nullptr;
}

#undef LOCTEXT_NAMESPACE
