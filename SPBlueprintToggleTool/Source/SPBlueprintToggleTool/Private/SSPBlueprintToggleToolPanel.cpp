// The main SP Blueprint Toggle Tool window: settings, Function Switch modes, slot analysis and generation.

#include "SSPBlueprintToggleToolPanel.h"

#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToggleGraph/SPToggleGraph.h"
#include "ToggleGraph/SPToggleGraphFactory.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "AnimationGraphSchema.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimGraphNode_Root.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetToolsModule.h"
#include "ContentBrowserModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/Texture2D.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/BlueprintFactory.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameFramework/SaveGame.h"
#include "SPBlueprintToggleGenerator.h"
#include "SPCharacterPaths.h"
#include "SPMaterialVisibilityInput.h"
#include "SPTextureParameterMenu.h"
#include "IContentBrowserSingleton.h"
#include "IAssetTools.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Materials/MaterialInterface.h"
#include "MaterialTypes.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/ConfigCacheIni.h"
#include "ObjectTools.h"
#include "PropertyCustomizationHelpers.h"
#include "Rendering/RenderingCommon.h"
#include "RenderingThread.h"
#include "ScopedTransaction.h"
#include "SSPCookedAssetExporter.h"
#include "SSPMaterialInstanceCreator.h"
#include "SSPMaterialSlotMapper.h"
#include "Styling/AppStyle.h"
#include "Slate/SlateTextures.h"
#include "Textures/SlateTextureData.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "SSPBlueprintToggleToolPanel"

namespace SPTogglePanel
{
	static const TCHAR* SettingsSection = TEXT("SPBlueprintToggleTool.BlueprintSettings");
	static const TCHAR* AnimBlueprintKey = TEXT("AnimBlueprintPath");
	static const TCHAR* SaveGameBlueprintKey = TEXT("SaveGameBlueprintPath");
	static const TCHAR* CharacterFolderKey = TEXT("CharacterFolderPath");

	static FString TextBoxString(const TSharedPtr<SEditableTextBox>& TextBox)
	{
		return TextBox.IsValid() ? TextBox->GetText().ToString() : FString();
	}

	static bool IsChecked(const TSharedPtr<SCheckBox>& CheckBox)
	{
		return CheckBox.IsValid() && CheckBox->IsChecked();
	}

	static FString JoinSlotIndices(const TArray<int32>& SlotIndices, const FString& Separator = TEXT(","))
	{
		TArray<FString> Values;
		Values.Reserve(SlotIndices.Num());
		for (const int32 SlotIndex : SlotIndices)
		{
			Values.Add(FString::FromInt(SlotIndex));
		}
		return FString::Join(Values, *Separator);
	}

	static FString NormalizeObjectPath(FString Path)
	{
		Path.TrimStartAndEndInline();
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (!Path.IsEmpty() && !Path.Contains(TEXT(".")))
		{
			Path += TEXT(".") + FPackageName::GetLongPackageAssetName(Path);
		}
		return Path;
	}

	static FString MakeObjectPath(const FString& PackagePath, const FString& AssetName)
	{
		return PackagePath / AssetName + TEXT(".") + AssetName;
	}

	template <typename ObjectType>
	static ObjectType* LoadAsset(const FString& RawPath)
	{
		return LoadObject<ObjectType>(nullptr, *NormalizeObjectPath(RawPath));
	}

	static void ShowNotification(const FText& Text, SNotificationItem::ECompletionState CompletionState, float ExpireDuration = 5.0f)
	{
		FNotificationInfo Info(Text);
		Info.ExpireDuration = ExpireDuration;
		TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification.IsValid())
		{
			Notification->SetCompletionState(CompletionState);
		}
	}

	static UEdGraph* FindBlueprintGraph(UBlueprint* Blueprint, const FName GraphName)
	{
		if (!Blueprint)
		{
			return nullptr;
		}

		auto FindInGraphs = [GraphName](const TArray<TObjectPtr<UEdGraph>>& Graphs) -> UEdGraph*
		{
			for (UEdGraph* Graph : Graphs)
			{
				if (Graph && Graph->GetFName() == GraphName)
				{
					return Graph;
				}
			}
			return nullptr;
		};

		if (UEdGraph* Graph = FindInGraphs(Blueprint->FunctionGraphs))
		{
			return Graph;
		}
		if (UEdGraph* Graph = FindInGraphs(Blueprint->UbergraphPages))
		{
			return Graph;
		}
		if (UEdGraph* Graph = FindInGraphs(Blueprint->MacroGraphs))
		{
			return Graph;
		}
		if (UEdGraph* Graph = FindInGraphs(Blueprint->DelegateSignatureGraphs))
		{
			return Graph;
		}
		return nullptr;
	}

	static UEdGraphPin* FindPosePin(UEdGraphNode* Node, EEdGraphPinDirection Direction)
	{
		if (!Node)
		{
			return nullptr;
		}

		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bOrphanedPin && Pin->Direction == Direction && UAnimationGraphSchema::IsPosePin(Pin->PinType))
			{
				return Pin;
			}
		}
		return nullptr;
	}

	static bool EnsureInputPoseGraph(UAnimBlueprint* AnimBlueprint, FString& OutError)
	{
		UEdGraph* AnimGraph = FindBlueprintGraph(AnimBlueprint, TEXT("AnimGraph"));
		if (!AnimGraph)
		{
			OutError = TEXT("The created Anim Blueprint does not contain an AnimGraph.");
			return false;
		}

		TArray<UAnimGraphNode_Root*> RootNodes;
		AnimGraph->GetNodesOfClass(RootNodes);

		UAnimGraphNode_Root* RootNode = RootNodes.Num() > 0 ? RootNodes[0] : nullptr;
		if (!RootNode)
		{
			FGraphNodeCreator<UAnimGraphNode_Root> RootCreator(*AnimGraph);
			RootNode = RootCreator.CreateNode();
			RootNode->NodePosX = 300;
			RootNode->NodePosY = 0;
			RootCreator.Finalize();
		}

		TArray<UAnimGraphNode_LinkedInputPose*> InputPoseNodes;
		AnimGraph->GetNodesOfClass(InputPoseNodes);

		UAnimGraphNode_LinkedInputPose* InputPoseNode = InputPoseNodes.Num() > 0 ? InputPoseNodes[0] : nullptr;
		if (!InputPoseNode)
		{
			FGraphNodeCreator<UAnimGraphNode_LinkedInputPose> InputCreator(*AnimGraph);
			InputPoseNode = InputCreator.CreateNode();
			InputPoseNode->NodePosX = RootNode->NodePosX - 360;
			InputPoseNode->NodePosY = RootNode->NodePosY;
			InputCreator.Finalize();
			InputPoseNode->ReconstructNode();
		}

		UEdGraphPin* InputPosePin = FindPosePin(InputPoseNode, EGPD_Output);
		UEdGraphPin* RootPosePin = FindPosePin(RootNode, EGPD_Input);
		if (!InputPosePin || !RootPosePin)
		{
			OutError = TEXT("Could not find the Input Pose or Output Pose pin in AnimGraph.");
			return false;
		}

		RootPosePin->BreakAllPinLinks();
		const UEdGraphSchema* Schema = AnimGraph->GetSchema();
		if (!Schema || (!Schema->TryCreateConnection(InputPosePin, RootPosePin) && !Schema->TryCreateConnection(RootPosePin, InputPosePin)))
		{
			OutError = TEXT("Could not connect Input Pose to Output Pose.");
			return false;
		}

		AnimGraph->NotifyGraphChanged();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBlueprint);
		return true;
	}

	class FRenderedMaterialThumbnailViewport final : public ISlateViewport
	{
	public:
		FRenderedMaterialThumbnailViewport(UObject* MaterialAsset, const uint32 InSize)
			: Size(static_cast<int32>(InSize), static_cast<int32>(InSize))
		{
			if (!MaterialAsset)
			{
				return;
			}

			FObjectThumbnail ObjectThumbnail;
			ThumbnailTools::RenderThumbnail(
				MaterialAsset,
				InSize,
				InSize,
				ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush,
				nullptr,
				&ObjectThumbnail);

			const int32 Width = ObjectThumbnail.GetImageWidth();
			const int32 Height = ObjectThumbnail.GetImageHeight();
			const TArray<uint8>& ImageData = ObjectThumbnail.GetUncompressedImageData();
			if (Width <= 0 || Height <= 0 || ImageData.Num() != static_cast<int64>(Width) * Height * 4)
			{
				return;
			}

			TSharedPtr<FSlateTextureData, ESPMode::ThreadSafe> TextureData = MakeShared<FSlateTextureData, ESPMode::ThreadSafe>(Width, Height, 4, ImageData);
			Texture = MakeUnique<FSlateTexture2DRHIRef>(
				TextureData->GetWidth(),
				TextureData->GetHeight(),
				PF_B8G8R8A8,
				TextureData,
				TexCreate_SRGB);
			BeginInitResource(Texture.Get());
			FlushRenderingCommands();
		}

		virtual ~FRenderedMaterialThumbnailViewport() override
		{
			if (Texture)
			{
				BeginReleaseResource(Texture.Get());
				FlushRenderingCommands();
				Texture.Reset();
			}
		}

		virtual FIntPoint GetSize() const override
		{
			return Size;
		}

		virtual FSlateShaderResource* GetViewportRenderTargetTexture() const override
		{
			return Texture && Texture->IsValid() ? Texture.Get() : nullptr;
		}

		virtual bool RequiresVsync() const override
		{
			return false;
		}

	private:
		FIntPoint Size;
		TUniquePtr<FSlateTexture2DRHIRef> Texture;
	};
}

void SSPBlueprintToggleToolPanel::Construct(const FArguments& InArgs)
{
	LoadBlueprintSettings();
	if (CharacterFolderPath.IsEmpty())
	{
		CharacterFolderPath = InferCharacterFolderFromAnimBlueprint();
		SaveBlueprintSettings();
	}
	MaterialInterfacePaths.SetNum(2);
	TextureMaterialGroups.Reset();
	EnsureTextureGroupDefaults(TextureMaterialGroups.AddDefaulted_GetRef());

	ChildSlot
	[
		SNew(SBorder)
		.Padding(14)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SScrollBox)

			+ SScrollBox::Slot()
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 8)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("Title", "SP Blueprint Toggle Tool"))
						.Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0, 0, 6, 0)
					[
						SNew(SButton)
						.Text(LOCTEXT("SlotVisibilityButton", "Slot Visibility / 槽位显隐"))
						.ToolTipText(LOCTEXT("SlotVisibilityTip", "Keep selected mesh slots visible, hidden, or synchronized with an existing toggle on the selected Anim Blueprint."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenSlotVisibilityClicked)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0, 0, 6, 0)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ToolTipText(LOCTEXT("CookedAssetsTooltip", "Select cooked assets and copy them to an external packager directory."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenCookedAssetExporterClicked)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0, 0, 4, 0)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("Icons.Package"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("CookedAssetsButton", "Cooked Assets"))
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ToolTipText(LOCTEXT("SettingsTooltip", "Select the Anim Blueprint and SaveGame Blueprint assets."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenSettingsClicked)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0, 0, 4, 0)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("Icons.Settings"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("SettingsButton", "Settings"))
							]
						]
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 8)
				[
					SAssignNew(AssetSummaryText, STextBlock)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 12)
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner
							? LOCTEXT("TextureTunerSubtitle", "Analyze a material to find all matching slots and its LightMap/ID_Tex textures. Tuner Name is filled automatically.")
							: LOCTEXT("Subtitle", "Generate material visibility or multi-slot, multi-texture toggle nodes. Save Variable is derived from Anim Variable; Save Slot also includes the character name.");
					})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 10)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(150)
						[
							SNew(STextBlock).Text(LOCTEXT("FunctionSwitch", "Function Switch"))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SSegmentedControl<ESPBlueprintToggleMode>)
						.Value_Lambda([this]() { return ToggleMode; })
						.OnValueChanged(this, &SSPBlueprintToggleToolPanel::OnToggleModeChanged)
						+ SSegmentedControl<ESPBlueprintToggleMode>::Slot(ESPBlueprintToggleMode::MaterialSection)
						.Text(LOCTEXT("MaterialMode", "Material visibility"))
						+ SSegmentedControl<ESPBlueprintToggleMode>::Slot(ESPBlueprintToggleMode::Texture)
						.Text(LOCTEXT("TextureMode", "Texture switch"))
						+ SSegmentedControl<ESPBlueprintToggleMode>::Slot(ESPBlueprintToggleMode::MaterialInterface)
						.Text(LOCTEXT("MaterialInterfaceMode", "Material switch"))
						+ SSegmentedControl<ESPBlueprintToggleMode>::Slot(ESPBlueprintToggleMode::TextureChannelTuner)
						.Text(LOCTEXT("TextureChannelTunerMode", "RGB tuner"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(8, 0, 0, 0)
					[
						SNew(SButton)
						.ToolTipText(LOCTEXT("MaterialInstanceTooltip", "Rebuild a material graph and create a four-texture material instance."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenMaterialInstanceCreatorClicked)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0, 0, 4, 0)
							[
								SNew(SImage).Image(FAppStyle::GetBrush("ClassIcon.MaterialInstanceConstant"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(LOCTEXT("MaterialInstanceButton", "Material Instance"))
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(8, 0, 0, 0)
					[
						SNew(SButton)
						.ToolTipText(LOCTEXT("MaterialSlotMapperTooltip", "Assign materials to Skeletal Mesh material slots by exact matching or batch mappings."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenMaterialSlotMapperClicked)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0, 0, 4, 0)
							[
								SNew(SImage).Image(FAppStyle::GetBrush("ClassIcon.SkeletalMesh"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(LOCTEXT("MaterialSlotMapperButton", "Slot Materials"))
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(8, 0, 0, 0)
					[
						SNew(SButton)
						.ToolTipText(LOCTEXT("ToggleGraphTooltip", "Open the nested toggle graph bound to the selected Animation Blueprint (created next to it as TG_<AnimBP>)."))
						.OnClicked(this, &SSPBlueprintToggleToolPanel::OnOpenToggleGraphClicked)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0, 0, 4, 0)
							[
								SNew(SImage).Image(FAppStyle::GetBrush("GraphEditor.EventGraph_16x"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(LOCTEXT("ToggleGraphButton", "Open Blueprint"))
							]
						]
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 8, 0, 8)
				[
					SNew(SSeparator)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(150)
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner
									? LOCTEXT("TextureTunerName", "Tuner Name")
									: LOCTEXT("ToggleVar", "Anim Variable");
							})
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SAssignNew(ToggleVariableBox, SEditableTextBox)
						.HintText_Lambda([this]()
						{
							return ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner
								? LOCTEXT("TextureTunerNameHint", "Filled automatically after material analysis")
								: LOCTEXT("ToggleVarHint", "Example: Glove");
						})
						.ToolTipText_Lambda([this]()
						{
							return ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner
								? LOCTEXT("TextureTunerNameTooltip", "Internal identifier for generated tuner variables and events. Material analysis fills it automatically.")
								: LOCTEXT("ToggleVarTooltip", "Save Variable will be AnimVariable + Save. Save Slot will be AnimVariable + character name.");
						})
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 6)
				[
					SNew(SBox)
					.Visibility_Lambda([this]()
					{
						return ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner ? EVisibility::Collapsed : EVisibility::Visible;
					})
					[
						MakeTextRow(
							LOCTEXT("KeyName", "Key"),
							SAssignNew(KeyNameBox, SEditableTextBox)
							.HintText(LOCTEXT("KeyHint", "Examples: 9, =, ctrl 6, shift 6, alt 6")))
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(ModeOptionsSwitcher, SWidgetSwitcher)
					.WidgetIndex_Lambda([this]()
					{
						if (ToggleMode == ESPBlueprintToggleMode::Texture)
						{
							return 1;
						}
						if (ToggleMode == ESPBlueprintToggleMode::MaterialInterface)
						{
							return 2;
						}
						if (ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner)
						{
							return 3;
						}
						return 0;
					})

					+ SWidgetSwitcher::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeTextRow(
								LOCTEXT("MaterialIDs", "Material ID(s)"),
								SAssignNew(MaterialIDsBox, SEditableTextBox)
								.HintText(LOCTEXT("MaterialIDsHint", "Groups only: 5+6;8+10+12    With hide-all: 5+6,8+10+12"))
								.ToolTipText(LOCTEXT("MaterialIDsTooltip", "Join IDs in a group with +. Separate groups with ; or Chinese semicolons to cycle only those groups; group sizes may differ. Commas add a final hide-all state. Example: 5+6;8+10+12 has two states.")))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.WidthOverride(150)
								[
									SNew(STextBlock).Text(LOCTEXT("InitialState", "Initial State"))
								]
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							[
								SAssignNew(InitialStateSpinBox, SSpinBox<int32>)
								.MinValue(0)
								.MaxValue_Lambda([this]()
								{
									TArray<FSPMaterialVisibilityGroup> Groups;
									FString ParseError;
									return ParseMaterialVisibilityGroups(Groups, ParseError)
										? Groups.Num() - (SPMaterialVisibilityInput::IsGroupCycle(SPTogglePanel::TextBoxString(MaterialIDsBox)) ? 1 : 0)
										: 0;
								})
								.Delta(1)
								.Value(0)
								.ToolTipText(LOCTEXT("InitialStateTooltip", "Default state used when this SaveGame slot does not exist. Groups are numbered from 0. Semicolon cycles have no hide-all state; comma cycles keep hide-all last."))
							]
						]
					]

					+ SWidgetSwitcher::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f)
							[
								MakeTextRow(
									LOCTEXT("TextureParameter", "Texture Parameter"),
									SAssignNew(TextureParameterBox, SEditableTextBox)
									.Text(FText::FromString(SPTextureParameterMenu::Presets()[0]))
									.HintText(LOCTEXT("TextureParameterHint", "e.g. BaseMap")))
							]
							+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0, 0, 0)
							[
								SNew(SComboButton)
								.ToolTipText(LOCTEXT("TextureParameterPresets", "Choose a common texture parameter."))
								.OnGetMenuContent_Lambda([this]()
								{
									TWeakPtr<SEditableTextBox> Field = TextureParameterBox;
									return SPTextureParameterMenu::Make({}, SPTogglePanel::TextBoxString(TextureParameterBox),
										[Field](const FString& Name)
										{
											if (const TSharedPtr<SEditableTextBox> Box = Field.Pin())
											{
												Box->SetText(FText::FromString(Name));
											}
										});
								})
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeTextureMaterialGroupsHeaderRow()
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 8)
						[
							SAssignNew(TextureMaterialGroupRowsBox, SVerticalBox)
						]
					]

					+ SWidgetSwitcher::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeMaterialSlotsRow(MaterialInterfaceSlotsBox)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SBox).WidthOverride(150)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SButton)
								.ToolTipText(LOCTEXT("AddMaterialInterfaceTooltip", "Add another material state."))
								.OnClicked(this, &SSPBlueprintToggleToolPanel::OnAddMaterialInterfaceClicked)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(0, 0, 4, 0)
									[
										SNew(SImage).Image(FAppStyle::GetBrush("Icons.Plus"))
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock).Text(LOCTEXT("AddMaterialInterface", "Add material"))
									]
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(MaterialInterfaceRowsBox, SVerticalBox)
						]
					]

					+ SWidgetSwitcher::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeMaterialSlotsRow(TextureTunerSlotsBox)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBox).WidthOverride(150)
								[
									SNew(STextBlock).Text(LOCTEXT("TextureTunerSourceMaterial", "Source Material"))
								]
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							[
								SNew(SObjectPropertyEntryBox)
								.AllowedClass(UMaterialInterface::StaticClass())
								.AllowClear(false)
								.DisplayThumbnail(true)
								.ObjectPath_Lambda([this]() { return TextureTunerSourceMaterialPath; })
								.OnObjectChanged(this, &SSPBlueprintToggleToolPanel::OnTextureTunerSourceMaterialChanged)
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeTextureTunerTextureRow(LOCTEXT("TextureTunerLightMap", "LightMap (M map)"), true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0, 0, 0, 6)
						[
							MakeTextureTunerTextureRow(LOCTEXT("TextureTunerIDTex", "ID_Tex"), false)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(150, 2, 0, 0)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TextureTunerWarning", "RGB values are linear channel multipliers. 1.0 keeps the original value. ID_Tex.R may change material-region classification."))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.AutoWrapText(true)
						]
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 8, 0, 8)
				[
					SNew(SSeparator)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 0, 0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0, 0, 18, 0)
					[
						SAssignNew(InitGraphCheckBox, SCheckBox)
						.IsChecked(ECheckBoxState::Checked)
						[
							SNew(STextBlock).Text(LOCTEXT("GenerateInit", "Initialize graph"))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0, 0, 18, 0)
					[
						SAssignNew(UpdateGraphCheckBox, SCheckBox)
						.IsChecked(ECheckBoxState::Checked)
						[
							SNew(STextBlock).Text(LOCTEXT("GenerateUpdate", "Update graph"))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SAssignNew(SaveAssetsCheckBox, SCheckBox)
						.IsChecked(ECheckBoxState::Checked)
						[
							SNew(STextBlock).Text(LOCTEXT("SaveAssets", "Save assets"))
						]
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 10, 0, 10)
				[
					SNew(SButton)
					.Text(LOCTEXT("GenerateButton", "Generate Toggle Nodes"))
					.HAlign(HAlign_Center)
					.OnClicked(this, &SSPBlueprintToggleToolPanel::OnGenerateClicked)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 6, 0, 0)
				[
					SNew(SBorder)
					.Padding(10)
					.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
					[
						SAssignNew(StatusText, STextBlock)
						.AutoWrapText(true)
						.Text(LOCTEXT("InitialStatus", "Ready."))
					]
				]
			]
		]
	];

	UpdateAssetSummaryText();
	RebuildTextureMaterialGroupRows();
	RebuildMaterialInterfaceRows();
}

void SSPBlueprintToggleToolPanel::OpenMaterialAnalysisFromCommand()
{
	OnToggleModeChanged(ESPBlueprintToggleMode::Texture);
	OnAnalyzeMaterialsClicked();
}

void SSPBlueprintToggleToolPanel::OpenMaterialSlotMapperFromCommand()
{
	OnOpenMaterialSlotMapperClicked();
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeTextRow(const FText& Label, const TSharedRef<SEditableTextBox>& TextBox) const
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(Label)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			TextBox
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeBlueprintPickerRow(const FText& Label, bool bAnimBlueprint)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(Label)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UBlueprint::StaticClass())
			.AllowClear(false)
			.DisplayThumbnail(false)
			.ObjectPath(bAnimBlueprint ? TAttribute<FString>(this, &SSPBlueprintToggleToolPanel::GetAnimBlueprintPath) : TAttribute<FString>(this, &SSPBlueprintToggleToolPanel::GetSaveGameBlueprintPath))
			.OnObjectChanged(bAnimBlueprint ? FOnSetObject::CreateSP(this, &SSPBlueprintToggleToolPanel::OnAnimBlueprintChanged) : FOnSetObject::CreateSP(this, &SSPBlueprintToggleToolPanel::OnSaveGameBlueprintChanged))
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeCharacterFolderPickerRow()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(LOCTEXT("CharacterFolder", "Character Folder"))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SAssignNew(CharacterFolderBox, SEditableTextBox)
			.Text_Lambda([this]() { return FText::FromString(CharacterFolderPath); })
			.HintText(LOCTEXT("CharacterFolderHint", "/Game/ArtRes/CharRes/Hero/Rosy/Default/Role"))
			.OnTextCommitted(this, &SSPBlueprintToggleToolPanel::OnCharacterFolderCommitted)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0, 0, 0)
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("BrowseCharacterFolderTooltip", "Choose the character folder from the current project."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnBrowseCharacterFolderClicked)
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Icons.FolderOpen"))
			]
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeMaterialSlotsRow(TSharedPtr<SEditableTextBox>& OutMaterialSlotsBox)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(LOCTEXT("MaterialElementIndices", "Material Slot(s)"))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SAssignNew(OutMaterialSlotsBox, SEditableTextBox)
			.Text(FText::FromString(TEXT("0")))
			.HintText(LOCTEXT("MaterialElementIndicesHint", "Single: 12    Multiple: 12,13"))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0, 0, 0)
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("AnalyzeMaterialsTooltip", "Group the selected Anim Blueprint preview mesh slots by material."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnAnalyzeMaterialsClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 4, 0)
				[
					SNew(SImage).Image(FAppStyle::GetBrush("Icons.Search"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(LOCTEXT("AnalyzeMaterials", "Analyze"))
				]
			]
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeTextureMaterialGroupsHeaderRow()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(LOCTEXT("TextureMaterialGroups", "Material Groups"))
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0, 0, 6, 0)
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("AddTextureMaterialGroupTooltip", "Add another Source Material and Material Slot(s) group."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnAddTextureMaterialGroupClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 4, 0)
				[
					SNew(SImage).Image(FAppStyle::GetBrush("Icons.Plus"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(LOCTEXT("AddMaterialGroup", "Add material group"))
				]
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("AnalyzeTextureMaterialGroupsTooltip", "Analyze the selected Anim Blueprint preview mesh and add material groups."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnAnalyzeMaterialsClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 4, 0)
				[
					SNew(SImage).Image(FAppStyle::GetBrush("Icons.Search"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(LOCTEXT("AnalyzeMaterials", "Analyze"))
				]
			]
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeTextureMaterialGroupRow(const int32 GroupIndex)
{
	EnsureTextureGroupDefaults(TextureMaterialGroups[GroupIndex]);
	TSharedRef<SEditableTextBox> SlotsTextBox = SNew(SEditableTextBox)
		.Text(FText::FromString(TextureMaterialGroups[GroupIndex].SlotList.IsEmpty() ? FString(TEXT("0")) : TextureMaterialGroups[GroupIndex].SlotList))
		.HintText(LOCTEXT("TextureGroupSlotsHint", "Single: 12    Multiple: 12,13"));
	TextureMaterialGroups[GroupIndex].SlotsBox = SlotsTextBox;

	TSharedRef<SVerticalBox> GroupTextureRows = SNew(SVerticalBox);
	for (int32 TextureIndex = 0; TextureIndex < TextureMaterialGroups[GroupIndex].TexturePaths.Num(); ++TextureIndex)
	{
		GroupTextureRows->AddSlot()
		.AutoHeight()
		.Padding(0, 0, 0, 6)
		[
			MakeTexturePickerRow(GroupIndex, TextureIndex)
		];
	}

	return SNew(SBorder)
		.Padding(8)
		.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::Format(LOCTEXT("TextureMaterialGroupTitle", "Material Group {0}"), FText::AsNumber(GroupIndex + 1)))
					.Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Visibility_Lambda([this]() { return TextureMaterialGroups.Num() > 1 ? EVisibility::Visible : EVisibility::Collapsed; })
					.ToolTipText(LOCTEXT("RemoveTextureMaterialGroupTooltip", "Remove this material group."))
					.OnClicked(this, &SSPBlueprintToggleToolPanel::OnRemoveTextureMaterialGroupClicked, GroupIndex)
					[
						SNew(SImage).Image(FAppStyle::GetBrush("Icons.Delete"))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(130)
					[
						SNew(STextBlock).Text(LOCTEXT("TextureGroupSlots", "Material Slot(s)"))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SlotsTextBox
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(130)
					[
						SNew(STextBlock).Text(LOCTEXT("TextureGroupSourceMaterial", "Source Material"))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(UMaterialInterface::StaticClass())
					.AllowClear(false)
					.DisplayThumbnail(true)
					.ObjectPath_Lambda([this, GroupIndex]()
					{
						return TextureMaterialGroups.IsValidIndex(GroupIndex) ? TextureMaterialGroups[GroupIndex].SourceMaterialPath : FString();
					})
					.OnObjectChanged(this, &SSPBlueprintToggleToolPanel::OnTextureGroupSourceMaterialChanged, GroupIndex)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(130, 0, 0, 6)
			[
				SNew(SButton)
				.ToolTipText(LOCTEXT("AddGroupTextureTooltip", "Add another texture state for this material group. All material groups must have the same number of texture states before generation."))
				.OnClicked(this, &SSPBlueprintToggleToolPanel::OnAddTextureClicked, GroupIndex)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0, 0, 4, 0)
					[
						SNew(SImage).Image(FAppStyle::GetBrush("Icons.Plus"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(LOCTEXT("AddGroupTexture", "Add texture state"))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				GroupTextureRows
			]
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeMaterialPickerRow()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock).Text(LOCTEXT("SourceMaterial", "Source Material"))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UMaterialInterface::StaticClass())
			.AllowClear(false)
			.DisplayThumbnail(true)
			.ObjectPath(this, &SSPBlueprintToggleToolPanel::GetSourceMaterialPath)
			.OnObjectChanged(this, &SSPBlueprintToggleToolPanel::OnSourceMaterialChanged)
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeTextureTunerTextureRow(const FText& Label, const bool bLightMap)
{
	TSharedPtr<SCheckBox>& CheckBox = bLightMap ? TuneLightMapCheckBox : TuneIDTextureCheckBox;
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SAssignNew(CheckBox, SCheckBox)
			.IsChecked(ECheckBoxState::Unchecked)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(6, 0, 8, 0)
		[
			SNew(SBox).WidthOverride(128)
			[
				SNew(STextBlock).Text(Label)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UTexture2D::StaticClass())
			.AllowClear(false)
			.DisplayThumbnail(true)
			.OnShouldFilterAsset(this, &SSPBlueprintToggleToolPanel::ShouldFilterTextureAsset)
			.ObjectPath_Lambda([this, bLightMap]()
			{
				return bLightMap ? TextureTunerLightMapPath : TextureTunerIDTexturePath;
			})
			.OnObjectChanged(this, &SSPBlueprintToggleToolPanel::OnTextureTunerTextureChanged, bLightMap)
		];
}

bool SSPBlueprintToggleToolPanel::BuildMaterialSlotGroups(FString& OutMeshName, FString& OutError)
{
	MaterialSlotGroups.Reset();

	UAnimBlueprint* AnimBlueprint = LoadObject<UAnimBlueprint>(nullptr, *AnimBlueprintPath);
	if (!AnimBlueprint)
	{
		OutError = TEXT("The selected Anim Blueprint could not be loaded.");
		return false;
	}

	USkeletalMesh* SkeletalMesh = AnimBlueprint->GetPreviewMesh(false);
	if (!SkeletalMesh && AnimBlueprint->TargetSkeleton)
	{
		SkeletalMesh = AnimBlueprint->TargetSkeleton->GetPreviewMesh(true);
	}
	if (!SkeletalMesh)
	{
		OutError = TEXT("The selected Anim Blueprint has no preview Skeletal Mesh. Set a Preview Mesh in the Animation Blueprint editor first.");
		return false;
	}

	OutMeshName = SkeletalMesh->GetName();
	TMap<UMaterialInterface*, int32> GroupByMaterial;
	const TArray<FSkeletalMaterial>& Materials = SkeletalMesh->GetMaterials();
	for (int32 SlotIndex = 0; SlotIndex < Materials.Num(); ++SlotIndex)
	{
		UMaterialInterface* Material = Materials[SlotIndex].MaterialInterface;
		if (!Material)
		{
			continue;
		}

		int32* ExistingGroupIndex = GroupByMaterial.Find(Material);
		if (!ExistingGroupIndex)
		{
			FMaterialSlotGroup& NewGroup = MaterialSlotGroups.AddDefaulted_GetRef();
			NewGroup.Material = Material;
			const int32 NewGroupIndex = MaterialSlotGroups.Num() - 1;
			GroupByMaterial.Add(Material, NewGroupIndex);
			ExistingGroupIndex = GroupByMaterial.Find(Material);
		}
		MaterialSlotGroups[*ExistingGroupIndex].SlotIndices.Add(SlotIndex);
	}

	if (MaterialSlotGroups.IsEmpty())
	{
		OutError = FString::Printf(TEXT("Skeletal Mesh %s has no assigned materials."), *OutMeshName);
		return false;
	}
	return true;
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeMaterialGroupRow(const int32 GroupIndex)
{
	const FMaterialSlotGroup& Group = MaterialSlotGroups[GroupIndex];
	UMaterialInterface* Material = Group.Material.Get();
	const FString MaterialName = GetNameSafe(Material);
	const FString MaterialPath = Material ? Material->GetPathName() : FString(TEXT("None"));
	const FString SlotList = SPTogglePanel::JoinSlotIndices(Group.SlotIndices, TEXT(", "));
	constexpr uint32 ThumbnailSize = 64;
	TSharedPtr<ISlateViewport> ThumbnailViewport = MakeShared<SPTogglePanel::FRenderedMaterialThumbnailViewport>(Material, ThumbnailSize);
	MaterialGroupRenderedThumbnails.Add(ThumbnailViewport);

	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ToolTipText(FText::Format(LOCTEXT("SelectMaterialGroupTooltip", "Use slots {0} and material {1}."), FText::FromString(SlotList), FText::FromString(MaterialName)))
		.OnClicked(this, &SSPBlueprintToggleToolPanel::OnSelectMaterialGroupClicked, GroupIndex)
		.ContentPadding(FMargin(8, 5))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0, 0, 10, 0)
			[
				SNew(SBox)
				.WidthOverride(64)
				.HeightOverride(64)
				[
					SNew(SViewport)
					.EnableGammaCorrection(true)
					.IgnoreTextureAlpha(false)
					.ViewportSize(FVector2D(ThumbnailSize, ThumbnailSize))
					.ViewportInterface(ThumbnailViewport)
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
					.Text(FText::FromString(MaterialName))
					.Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 2, 0, 0)
				[
					SNew(STextBlock)
					.Text(FText::Format(LOCTEXT("MaterialGroupSlots", "Slots: {0}"), FText::FromString(SlotList)))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 2, 0, 0)
				[
					SNew(STextBlock)
					.Text(FText::FromString(MaterialPath))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
		];
}

FReply SSPBlueprintToggleToolPanel::OnAnalyzeMaterialsClicked()
{
	FString MeshName;
	FString Error;
	if (!BuildMaterialSlotGroups(MeshName, Error))
	{
		ShowPanelError(FText::FromString(Error));
		return FReply::Handled();
	}

	MaterialGroupRenderedThumbnails.Reset();
	MaterialAnalysisFeedbackText.Reset();
	TSharedRef<SVerticalBox> GroupList = SNew(SVerticalBox);
	for (int32 GroupIndex = 0; GroupIndex < MaterialSlotGroups.Num(); ++GroupIndex)
	{
		GroupList->AddSlot()
		.AutoHeight()
		.Padding(0, 0, 0, 3)
		[
			MakeMaterialGroupRow(GroupIndex)
		];
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("MaterialAnalysisTitle", "SP Material Slot Analysis"))
		.ClientSize(FVector2D(760.0f, 620.0f))
		.SupportsMaximize(true)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);
	MaterialAnalysisWindow = Window;
	Window->SetContent(
		SNew(SBorder)
		.Padding(14)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 4)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("AnalyzedMesh", "Skeletal Mesh: {0}"), FText::FromString(MeshName)))
				.Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 10)
			[
				SNew(STextBlock)
				.Text(ToggleMode == ESPBlueprintToggleMode::Texture
					? FText::Format(LOCTEXT("TextureMaterialGroupCount", "{0} material groups. Select each group you want to add."), FText::AsNumber(MaterialSlotGroups.Num()))
					: FText::Format(LOCTEXT("MaterialGroupCount", "{0} material groups. Select one to fill Material Slot(s)."), FText::AsNumber(MaterialSlotGroups.Num())))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					GroupList
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 10, 0, 0)
			[
				SAssignNew(MaterialAnalysisFeedbackText, STextBlock)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			]
		]);

	FSlateApplication::Get().AddModalWindow(Window, SharedThis(this));
	MaterialAnalysisWindow.Reset();
	MaterialGroupRenderedThumbnails.Reset();
	MaterialAnalysisFeedbackText.Reset();
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnSelectMaterialGroupClicked(const int32 GroupIndex)
{
	if (!MaterialSlotGroups.IsValidIndex(GroupIndex))
	{
		return FReply::Handled();
	}

	const FMaterialSlotGroup& Group = MaterialSlotGroups[GroupIndex];
	UMaterialInterface* Material = Group.Material.Get();
	if (!Material)
	{
		ShowPanelError(LOCTEXT("MaterialGroupMissing", "The selected material is no longer available."));
		return FReply::Handled();
	}

	const FString SlotList = SPTogglePanel::JoinSlotIndices(Group.SlotIndices);
	if (ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner)
	{
		TextureTunerSourceMaterialPath = Material->GetPathName();
		if (TextureTunerSlotsBox.IsValid())
		{
			TextureTunerSlotsBox->SetText(FText::FromString(SlotList));
		}
		PopulateTextureTunerFromMaterial(Material);
		if (ToggleVariableBox.IsValid())
		{
			ToggleVariableBox->SetText(FText::FromString(Material->GetName() + TEXT("_Tuner")));
		}

		const FText SelectedText = FText::Format(
			LOCTEXT("TextureTunerMaterialSelected", "Selected {0}; slots: {1}. LightMap and ID_Tex were detected from the effective material parameters."),
			FText::FromString(Material->GetName()),
			FText::FromString(SlotList));
		if (StatusText.IsValid())
		{
			StatusText->SetText(SelectedText);
		}
		if (MaterialAnalysisWindow.IsValid())
		{
			MaterialAnalysisWindow.Pin()->RequestDestroyWindow();
		}
		return FReply::Handled();
	}

	if (ToggleMode == ESPBlueprintToggleMode::Texture)
	{
		CaptureTextureMaterialGroupRows();
		const FString MaterialPath = Material->GetPathName();
		int32 ExistingIndex = INDEX_NONE;
		int32 EmptyIndex = INDEX_NONE;
		for (int32 InputIndex = 0; InputIndex < TextureMaterialGroups.Num(); ++InputIndex)
		{
			if (TextureMaterialGroups[InputIndex].SourceMaterialPath == MaterialPath)
			{
				ExistingIndex = InputIndex;
				break;
			}
			if (EmptyIndex == INDEX_NONE && TextureMaterialGroups[InputIndex].SourceMaterialPath.IsEmpty())
			{
				EmptyIndex = InputIndex;
			}
		}

		const bool bUsingEmptyGroup = ExistingIndex == INDEX_NONE && EmptyIndex != INDEX_NONE;
		if (ExistingIndex == INDEX_NONE)
		{
			ExistingIndex = EmptyIndex == INDEX_NONE ? TextureMaterialGroups.AddDefaulted() : EmptyIndex;
			EnsureTextureGroupDefaults(TextureMaterialGroups[ExistingIndex]);
			const int32 DesiredTextureCount = TextureMaterialGroups.Num() > 0 ? FMath::Max(2, TextureMaterialGroups[0].TexturePaths.Num()) : 2;
			TextureMaterialGroups[ExistingIndex].TexturePaths.SetNum(DesiredTextureCount);
			TextureMaterialGroups[ExistingIndex].SourceMaterialPath = MaterialPath;
		}

		TArray<int32> ExistingSlots;
		FString ParseError;
		if (!bUsingEmptyGroup)
		{
			ParseMaterialSlotsText(TextureMaterialGroups[ExistingIndex].SlotList, ExistingSlots, ParseError);
		}
		for (const int32 SlotIndex : Group.SlotIndices)
		{
			ExistingSlots.AddUnique(SlotIndex);
		}
		ExistingSlots.Sort();
		TextureMaterialGroups[ExistingIndex].SlotList = SPTogglePanel::JoinSlotIndices(ExistingSlots);
		SourceMaterialPath = MaterialPath;
		RebuildTextureMaterialGroupRows();

		const FText AddedText = FText::Format(
			LOCTEXT("TextureMaterialGroupAdded", "Added material group {0}; slots: {1}. Choose this group's textures in the main panel."),
			FText::FromString(Material->GetName()),
			FText::FromString(SPTogglePanel::JoinSlotIndices(Group.SlotIndices)));
		if (MaterialAnalysisFeedbackText.IsValid())
		{
			MaterialAnalysisFeedbackText->SetText(AddedText);
		}
		if (StatusText.IsValid())
		{
			StatusText->SetText(AddedText);
		}
		FNotificationInfo Info(AddedText);
		Info.ExpireDuration = 2.0f;
		TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification.IsValid())
		{
			Notification->SetCompletionState(SNotificationItem::CS_Success);
		}
		return FReply::Handled();
	}

	const TSharedPtr<SEditableTextBox> ActiveMaterialSlotsBox = GetActiveMaterialSlotsBox();
	if (!ActiveMaterialSlotsBox.IsValid())
	{
		return FReply::Handled();
	}

	ActiveMaterialSlotsBox->SetText(FText::FromString(SlotList));
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::Format(
			LOCTEXT("MaterialGroupSelected", "Selected material {0}; slots: {1}"),
			FText::FromString(Material->GetName()),
			FText::FromString(SlotList)));
	}
	if (MaterialAnalysisWindow.IsValid())
	{
		MaterialAnalysisWindow.Pin()->RequestDestroyWindow();
	}
	return FReply::Handled();
}

void SSPBlueprintToggleToolPanel::CaptureTextureMaterialGroupRows()
{
	for (FTextureMaterialGroupInput& Group : TextureMaterialGroups)
	{
		if (Group.SlotsBox.IsValid())
		{
			Group.SlotList = Group.SlotsBox->GetText().ToString();
		}
	}
}

void SSPBlueprintToggleToolPanel::RebuildTextureMaterialGroupRows()
{
	if (!TextureMaterialGroupRowsBox.IsValid())
	{
		return;
	}

	TextureMaterialGroupRowsBox->ClearChildren();
	for (int32 GroupIndex = 0; GroupIndex < TextureMaterialGroups.Num(); ++GroupIndex)
	{
		TextureMaterialGroupRowsBox->AddSlot()
		.AutoHeight()
		.Padding(0, 0, 0, 6)
		[
			MakeTextureMaterialGroupRow(GroupIndex)
		];
	}
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeTexturePickerRow(const int32 GroupIndex, const int32 TextureIndex)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(130)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("TextureStateLabel", "Texture {0} (State {1})"), FText::AsNumber(TextureIndex + 1), FText::AsNumber(TextureIndex)))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UTexture2D::StaticClass())
			.AllowClear(false)
			.DisplayThumbnail(true)
			.OnShouldFilterAsset(this, &SSPBlueprintToggleToolPanel::ShouldFilterTextureAsset)
			.ObjectPath(TAttribute<FString>::CreateLambda([this, GroupIndex, TextureIndex]()
			{
				return TextureMaterialGroups.IsValidIndex(GroupIndex) && TextureMaterialGroups[GroupIndex].TexturePaths.IsValidIndex(TextureIndex)
					? TextureMaterialGroups[GroupIndex].TexturePaths[TextureIndex]
					: FString();
			}))
			.OnObjectChanged(FOnSetObject::CreateLambda([this, GroupIndex, TextureIndex](const FAssetData& AssetData)
			{
				OnTextureChanged(AssetData, GroupIndex, TextureIndex);
			}))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0, 0, 0)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.Visibility_Lambda([this, GroupIndex]() { return TextureMaterialGroups.IsValidIndex(GroupIndex) && TextureMaterialGroups[GroupIndex].TexturePaths.Num() > 2 ? EVisibility::Visible : EVisibility::Collapsed; })
			.ToolTipText(LOCTEXT("RemoveTextureTooltip", "Remove this texture state."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnRemoveTextureClicked, GroupIndex, TextureIndex)
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Icons.Delete"))
			]
		];
}

TSharedRef<SWidget> SSPBlueprintToggleToolPanel::MakeMaterialInterfacePickerRow(int32 MaterialIndex)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(150)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("MaterialInterfaceStateLabel", "Material {0} (State {1})"), FText::AsNumber(MaterialIndex + 1), FText::AsNumber(MaterialIndex)))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UMaterialInterface::StaticClass())
			.AllowClear(false)
			.DisplayThumbnail(true)
			.OnShouldFilterAsset(this, &SSPBlueprintToggleToolPanel::ShouldFilterMaterialInterfaceAsset)
			.ObjectPath(TAttribute<FString>::CreateLambda([this, MaterialIndex]()
			{
				return MaterialInterfacePaths.IsValidIndex(MaterialIndex) ? MaterialInterfacePaths[MaterialIndex] : FString();
			}))
			.OnObjectChanged(FOnSetObject::CreateLambda([this, MaterialIndex](const FAssetData& AssetData)
			{
				OnMaterialInterfaceChanged(AssetData, MaterialIndex);
			}))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0, 0, 0)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.Visibility_Lambda([this]() { return MaterialInterfacePaths.Num() > 2 ? EVisibility::Visible : EVisibility::Collapsed; })
			.ToolTipText(LOCTEXT("RemoveMaterialInterfaceTooltip", "Remove this material state."))
			.OnClicked(this, &SSPBlueprintToggleToolPanel::OnRemoveMaterialInterfaceClicked, MaterialIndex)
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Icons.Delete"))
			]
		];
}

void SSPBlueprintToggleToolPanel::RebuildMaterialInterfaceRows()
{
	if (!MaterialInterfaceRowsBox.IsValid())
	{
		return;
	}

	MaterialInterfaceRowsBox->ClearChildren();
	for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfacePaths.Num(); ++MaterialIndex)
	{
		MaterialInterfaceRowsBox->AddSlot()
		.AutoHeight()
		.Padding(0, 0, 0, 6)
		[
			MakeMaterialInterfacePickerRow(MaterialIndex)
		];
	}
}

void SSPBlueprintToggleToolPanel::EnsureTextureGroupDefaults(FTextureMaterialGroupInput& Group) const
{
	while (Group.TexturePaths.Num() < 2)
	{
		Group.TexturePaths.AddDefaulted();
	}
}

FReply SSPBlueprintToggleToolPanel::OnAddTextureClicked(const int32 GroupIndex)
{
	CaptureTextureMaterialGroupRows();
	if (TextureMaterialGroups.IsValidIndex(GroupIndex))
	{
		TextureMaterialGroups[GroupIndex].TexturePaths.AddDefaulted();
		RebuildTextureMaterialGroupRows();
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnAddTextureMaterialGroupClicked()
{
	CaptureTextureMaterialGroupRows();
	const int32 DesiredTextureCount = TextureMaterialGroups.Num() > 0 ? FMath::Max(2, TextureMaterialGroups[0].TexturePaths.Num()) : 2;
	FTextureMaterialGroupInput& NewGroup = TextureMaterialGroups.AddDefaulted_GetRef();
	EnsureTextureGroupDefaults(NewGroup);
	NewGroup.TexturePaths.SetNum(DesiredTextureCount);
	RebuildTextureMaterialGroupRows();
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnRemoveTextureMaterialGroupClicked(const int32 GroupIndex)
{
	CaptureTextureMaterialGroupRows();
	if (TextureMaterialGroups.Num() > 1 && TextureMaterialGroups.IsValidIndex(GroupIndex))
	{
		TextureMaterialGroups.RemoveAt(GroupIndex);
		RebuildTextureMaterialGroupRows();
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnRemoveTextureClicked(const int32 GroupIndex, const int32 TextureIndex)
{
	CaptureTextureMaterialGroupRows();
	if (TextureMaterialGroups.IsValidIndex(GroupIndex) &&
		TextureMaterialGroups[GroupIndex].TexturePaths.Num() > 2 &&
		TextureMaterialGroups[GroupIndex].TexturePaths.IsValidIndex(TextureIndex))
	{
		TextureMaterialGroups[GroupIndex].TexturePaths.RemoveAt(TextureIndex);
		RebuildTextureMaterialGroupRows();
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnAddMaterialInterfaceClicked()
{
	MaterialInterfacePaths.AddDefaulted();
	RebuildMaterialInterfaceRows();
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnRemoveMaterialInterfaceClicked(int32 MaterialIndex)
{
	if (MaterialInterfacePaths.Num() > 2 && MaterialInterfacePaths.IsValidIndex(MaterialIndex))
	{
		MaterialInterfacePaths.RemoveAt(MaterialIndex);
		RebuildMaterialInterfaceRows();
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnOpenMaterialInstanceCreatorClicked()
{
	if (MaterialInstanceCreatorWindow.IsValid())
	{
		MaterialInstanceCreatorWindow.Pin()->BringToFront();
		return FReply::Handled();
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("MaterialInstanceCreatorTitle", "SP Material Instance Creator"))
		.ClientSize(FVector2D(760.0f, 600.0f))
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);

	MaterialInstanceCreatorWindow = Window;
	Window->SetContent(SNew(SSPMaterialInstanceCreator));
	FSlateApplication::Get().AddWindow(Window);
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnOpenMaterialSlotMapperClicked()
{
	if (MaterialSlotMapperWindow.IsValid())
	{
		MaterialSlotMapperWindow.Pin()->BringToFront();
		return FReply::Handled();
	}

	if (CharacterFolderPath.IsEmpty())
	{
		CharacterFolderPath = InferCharacterFolderFromAnimBlueprint();
		SaveBlueprintSettings();
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("MaterialSlotMapperTitle", "SP Material Slot Mapper"))
		.ClientSize(FVector2D(1180.0f, 720.0f))
		.AutoCenter(EAutoCenter::PreferredWorkArea)
		.SupportsMaximize(true)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);

	MaterialSlotMapperWindow = Window;
	Window->SetContent(
		SNew(SSPMaterialSlotMapper)
		.AnimBlueprintPath(AnimBlueprintPath)
		.CharacterFolderPath(CharacterFolderPath));
	FSlateApplication::Get().AddWindow(Window);
	const FSlateRect WorkArea = FSlateApplication::Get().GetPreferredWorkArea();
	const FVector2D DesiredWindowSize(1180.0f, 720.0f);
	const float WorkAreaWidth = WorkArea.Right - WorkArea.Left;
	const float WorkAreaHeight = WorkArea.Bottom - WorkArea.Top;
	const float WindowX = WorkArea.Left + FMath::Max(0.0f, (WorkAreaWidth - DesiredWindowSize.X) * 0.5f);
	const float WindowY = WorkArea.Top + FMath::Max(0.0f, (WorkAreaHeight - DesiredWindowSize.Y) * 0.5f);
	Window->MoveWindowTo(FVector2D(WindowX, WindowY));
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnOpenToggleGraphClicked()
{
	using namespace SPTogglePanel;
	UAnimBlueprint* AnimBlueprint = LoadAsset<UAnimBlueprint>(AnimBlueprintPath);
	if (!AnimBlueprint)
	{
		ShowPanelError(LOCTEXT("ToggleGraphNoAnimBP", "Choose an Animation Blueprint in Settings first."));
		return FReply::Handled();
	}
	if (CharacterFolderPath.IsEmpty())
	{
		CharacterFolderPath = InferCharacterFolderFromAnimBlueprint();
		SaveBlueprintSettings();
	}
	FString Error;
	USPToggleGraph* Asset = USPToggleGraphFactory::FindOrCreateForAnimBlueprint(
		AnimBlueprint,
		SaveGameBlueprintPath,
		SPCharacterPaths::GetCharacterName(CharacterFolderPath),
		Error);
	if (!Asset)
	{
		ShowPanelError(FText::FromString(Error));
		return FReply::Handled();
	}
	if (UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
	{
		AssetEditors->OpenEditorForAsset(Asset);
	}
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("Toggle graph: %s"), *Asset->GetPathName())));
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnOpenCookedAssetExporterClicked()
{
	if (CookedAssetExporterWindow.IsValid())
	{
		CookedAssetExporterWindow.Pin()->BringToFront();
		return FReply::Handled();
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("CookedAssetExporterTitle", "SP Cooked Asset Exporter"))
		.ClientSize(FVector2D(920.0f, 680.0f))
		.SupportsMaximize(true)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);

	CookedAssetExporterWindow = Window;
	Window->SetContent(SNew(SSPCookedAssetExporter));
	FSlateApplication::Get().AddWindow(Window);
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnOpenSettingsClicked()
{
	if (SettingsWindow.IsValid())
	{
		SettingsWindow.Pin()->BringToFront();
		return FReply::Handled();
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("SettingsTitle", "SP Toggle Tool Settings"))
		.ClientSize(FVector2D(760.0f, 340.0f))
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::FixedSize);

	SettingsWindow = Window;

	Window->SetContent(
		SNew(SBorder)
		.Padding(14)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 12)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("SettingsHelp", "Select Blueprint assets from the current project."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				MakeBlueprintPickerRow(LOCTEXT("AnimBP", "Anim Blueprint"), true)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				MakeBlueprintPickerRow(LOCTEXT("SaveBP", "SaveGame Blueprint"), false)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 10)
			[
				MakeCharacterFolderPickerRow()
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 14)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(150)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("CreateBlueprintsLabel", "Create Blueprints"))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("CreateCharacterBlueprints", "Create AnimBP + SaveGame and bind Skeletal Mesh"))
					.HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("CreateCharacterBlueprintsTooltip", "Creates character AnimBP and SaveGame Blueprint in Character Folder, connects Input Pose to Output Pose, assigns the AnimBP as the Skeletal Mesh post-process Anim Blueprint, and fills the paths above."))
					.OnClicked(this, &SSPBlueprintToggleToolPanel::OnCreateCharacterBlueprintsClicked)
				]
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SBox)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			[
				SNew(SUniformGridPanel)
				.SlotPadding(FMargin(8, 0, 0, 0))
				+ SUniformGridPanel::Slot(0, 0)
				[
					SNew(SButton)
					.Text(LOCTEXT("CloseSettings", "Close"))
					.HAlign(HAlign_Center)
					.OnClicked(this, &SSPBlueprintToggleToolPanel::OnCloseSettingsClicked)
				]
			]
		]);

	FSlateApplication::Get().AddModalWindow(Window, SharedThis(this));
	SettingsWindow.Reset();
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnCloseSettingsClicked()
{
	if (SettingsWindow.IsValid())
	{
		SettingsWindow.Pin()->RequestDestroyWindow();
		SettingsWindow.Reset();
	}
	return FReply::Handled();
}

FReply SSPBlueprintToggleToolPanel::OnBrowseCharacterFolderClicked()
{
	if (CharacterFolderPickerWindow.IsValid())
	{
		CharacterFolderPickerWindow.Pin()->BringToFront();
		return FReply::Handled();
	}

	FPathPickerConfig PathPickerConfig;
	PathPickerConfig.DefaultPath = CharacterFolderPath.IsEmpty() ? InferCharacterFolderFromAnimBlueprint() : CharacterFolderPath;
	PathPickerConfig.bAllowContextMenu = false;
	PathPickerConfig.bShowFavorites = false;
	PathPickerConfig.OnPathSelected = FOnPathSelected::CreateSP(this, &SSPBlueprintToggleToolPanel::OnCharacterFolderPicked);

	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("CharacterFolderPickerTitle", "Select Character Folder"))
		.ClientSize(FVector2D(420.0f, 500.0f))
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);

	CharacterFolderPickerWindow = Window;
	Window->SetContent(
		SNew(SBorder)
		.Padding(8)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			ContentBrowserModule.Get().CreatePathPicker(PathPickerConfig)
		]);
	if (SettingsWindow.IsValid())
	{
		FSlateApplication::Get().AddWindowAsNativeChild(Window, SettingsWindow.Pin().ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(Window);
	}
	return FReply::Handled();
}

void SSPBlueprintToggleToolPanel::OnCharacterFolderCommitted(const FText& Text, ETextCommit::Type)
{
	CharacterFolderPath = Text.ToString().TrimStartAndEnd();
	FPaths::NormalizeDirectoryName(CharacterFolderPath);
	SyncBlueprintPathsFromCharacterFolder();
	SaveBlueprintSettings();
	UpdateAssetSummaryText();
}

void SSPBlueprintToggleToolPanel::OnCharacterFolderPicked(const FString& NewPath)
{
	CharacterFolderPath = NewPath;
	FPaths::NormalizeDirectoryName(CharacterFolderPath);
	SyncBlueprintPathsFromCharacterFolder();
	if (CharacterFolderBox.IsValid())
	{
		CharacterFolderBox->SetText(FText::FromString(CharacterFolderPath));
	}
	SaveBlueprintSettings();
	UpdateAssetSummaryText();
	if (CharacterFolderPickerWindow.IsValid())
	{
		CharacterFolderPickerWindow.Pin()->RequestDestroyWindow();
		CharacterFolderPickerWindow.Reset();
	}
}

FReply SSPBlueprintToggleToolPanel::OnCreateCharacterBlueprintsClicked()
{
	FString Message;
	if (!CreateCharacterBlueprintAssets(Message))
	{
		ShowPanelError(FText::FromString(Message));
		return FReply::Handled();
	}

	if (CharacterFolderBox.IsValid())
	{
		CharacterFolderBox->SetText(FText::FromString(CharacterFolderPath));
	}

	UpdateAssetSummaryText();
	SPTogglePanel::ShowNotification(FText::FromString(Message), SNotificationItem::CS_Success);
	return FReply::Handled();
}

bool SSPBlueprintToggleToolPanel::CreateCharacterBlueprintAssets(FString& OutMessage)
{
	using namespace SPTogglePanel;

	if (CharacterFolderPath.IsEmpty())
	{
		CharacterFolderPath = InferCharacterFolderFromAnimBlueprint();
	}
	CharacterFolderPath.TrimStartAndEndInline();
	FPaths::NormalizeDirectoryName(CharacterFolderPath);

	if (!FPackageName::IsValidLongPackageName(CharacterFolderPath))
	{
		OutMessage = TEXT("Please choose a valid Character Folder under /Game.");
		return false;
	}

	const FString BaseName = SPCharacterPaths::GetCharacterName(CharacterFolderPath);
	if (BaseName.IsEmpty())
	{
		OutMessage = TEXT("Choose a character folder, for example /Game/ArtRes/CharRes/Hero/Rosy/Default/Role.");
		return false;
	}

	FString MeshError;
	USkeletalMesh* SkeletalMesh = SPCharacterPaths::FindSkeletalMesh(CharacterFolderPath, MeshError);
	if (!SkeletalMesh)
	{
		OutMessage = MeshError;
		return false;
	}

	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	if (!Skeleton)
	{
		OutMessage = FString::Printf(TEXT("Skeletal Mesh %s does not have a Skeleton."), *SkeletalMesh->GetName());
		return false;
	}

	const FString AnimAssetName = BaseName + TEXT("_animbp");
	const FString SaveAssetName = BaseName + TEXT("_save");
	const FString AnimObjectPath = MakeObjectPath(CharacterFolderPath, AnimAssetName);
	const FString SaveObjectPath = MakeObjectPath(CharacterFolderPath, SaveAssetName);

	FScopedTransaction Transaction(LOCTEXT("CreateCharacterBlueprintAssetsTransaction", "Create character Blueprints"));
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));

	UAnimBlueprint* AnimBlueprint = LoadAsset<UAnimBlueprint>(AnimObjectPath);
	if (!AnimBlueprint)
	{
		if (UObject* ExistingObject = LoadAsset<UObject>(AnimObjectPath))
		{
			OutMessage = FString::Printf(TEXT("Asset %s already exists but is not an Anim Blueprint."), *AnimObjectPath);
			return false;
		}

		UAnimBlueprintFactory* AnimFactory = NewObject<UAnimBlueprintFactory>();
		AnimFactory->BlueprintType = BPTYPE_Normal;
		AnimFactory->ParentClass = UAnimInstance::StaticClass();
		AnimFactory->TargetSkeleton = Skeleton;
		AnimFactory->PreviewSkeletalMesh = SkeletalMesh;
		AnimFactory->bTemplate = false;

		AnimBlueprint = Cast<UAnimBlueprint>(AssetToolsModule.Get().CreateAsset(AnimAssetName, CharacterFolderPath, UAnimBlueprint::StaticClass(), AnimFactory));
		if (!AnimBlueprint)
		{
			OutMessage = FString::Printf(TEXT("Failed to create Anim Blueprint: %s."), *AnimObjectPath);
			return false;
		}
	}

	UBlueprint* SaveBlueprint = LoadAsset<UBlueprint>(SaveObjectPath);
	if (!SaveBlueprint)
	{
		if (UObject* ExistingObject = LoadAsset<UObject>(SaveObjectPath))
		{
			OutMessage = FString::Printf(TEXT("Asset %s already exists but is not a Blueprint."), *SaveObjectPath);
			return false;
		}

		UBlueprintFactory* SaveFactory = NewObject<UBlueprintFactory>();
		SaveFactory->ParentClass = USaveGame::StaticClass();
		SaveFactory->BlueprintType = BPTYPE_Normal;
		SaveFactory->bSkipClassPicker = true;

		SaveBlueprint = Cast<UBlueprint>(AssetToolsModule.Get().CreateAsset(SaveAssetName, CharacterFolderPath, UBlueprint::StaticClass(), SaveFactory));
		if (!SaveBlueprint)
		{
			OutMessage = FString::Printf(TEXT("Failed to create SaveGame Blueprint: %s."), *SaveObjectPath);
			return false;
		}
	}

	AnimBlueprint->Modify();
	AnimBlueprint->TargetSkeleton = Skeleton;
	AnimBlueprint->SetPreviewMesh(SkeletalMesh, true);

	FString GraphError;
	if (!EnsureInputPoseGraph(AnimBlueprint, GraphError))
	{
		OutMessage = GraphError;
		return false;
	}

	FBlueprintEditorUtils::MarkBlueprintAsModified(SaveBlueprint);
	FKismetEditorUtilities::CompileBlueprint(SaveBlueprint);
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
	if (SaveBlueprint->Status == BS_Error)
	{
		OutMessage = TEXT("The created SaveGame Blueprint has compile errors.");
		return false;
	}
	if (AnimBlueprint->Status == BS_Error)
	{
		OutMessage = TEXT("The created Anim Blueprint has compile errors.");
		return false;
	}
	if (!AnimBlueprint->GeneratedClass || !AnimBlueprint->GeneratedClass->IsChildOf(UAnimInstance::StaticClass()))
	{
		OutMessage = TEXT("The created Anim Blueprint does not have a valid generated AnimInstance class.");
		return false;
	}

	SkeletalMesh->Modify();
	SkeletalMesh->SetPostProcessAnimBlueprint(AnimBlueprint->GeneratedClass.Get());
	SkeletalMesh->MarkPackageDirty();

	AnimBlueprintPath = AnimBlueprint->GetPathName();
	SaveGameBlueprintPath = SaveBlueprint->GetPathName();
	SaveBlueprintSettings();

	TArray<UPackage*> PackagesToSave;
	PackagesToSave.AddUnique(AnimBlueprint->GetOutermost());
	PackagesToSave.AddUnique(SaveBlueprint->GetOutermost());
	PackagesToSave.AddUnique(SkeletalMesh->GetOutermost());
	if (!UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, true))
	{
		OutMessage = TEXT("Blueprints were created, but one or more assets could not be saved.");
		return false;
	}

	OutMessage = FString::Printf(
		TEXT("Created/updated %s and %s, then assigned %s as the Skeletal Mesh post-process Anim Blueprint."),
		*AnimAssetName,
		*SaveAssetName,
		*AnimAssetName);
	return true;
}

FString SSPBlueprintToggleToolPanel::GetAnimBlueprintPath() const
{
	return AnimBlueprintPath;
}

FString SSPBlueprintToggleToolPanel::GetSaveGameBlueprintPath() const
{
	return SaveGameBlueprintPath;
}

FString SSPBlueprintToggleToolPanel::GetCharacterFolderPath() const
{
	return CharacterFolderPath;
}

FString SSPBlueprintToggleToolPanel::GetSourceMaterialPath() const
{
	return SourceMaterialPath;
}

void SSPBlueprintToggleToolPanel::OnToggleModeChanged(ESPBlueprintToggleMode NewMode)
{
	ToggleMode = NewMode;
	Invalidate(EInvalidateWidgetReason::Layout);
	if (ModeOptionsSwitcher.IsValid())
	{
		ModeOptionsSwitcher->Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SSPBlueprintToggleToolPanel::OnAnimBlueprintChanged(const FAssetData& AssetData)
{
	if (AssetData.IsValid())
	{
		AnimBlueprintPath = AssetData.GetSoftObjectPath().ToString();
		if (CharacterFolderPath.IsEmpty())
		{
			CharacterFolderPath = InferCharacterFolderFromAnimBlueprint();
		}
		SaveBlueprintSettings();
		UpdateAssetSummaryText();
	}
}

void SSPBlueprintToggleToolPanel::OnSaveGameBlueprintChanged(const FAssetData& AssetData)
{
	if (AssetData.IsValid())
	{
		SaveGameBlueprintPath = AssetData.GetSoftObjectPath().ToString();
		SaveBlueprintSettings();
		UpdateAssetSummaryText();
	}
}

void SSPBlueprintToggleToolPanel::LoadBlueprintSettings()
{
	if (!GConfig)
	{
		return;
	}

	FString SavedPath;
	if (GConfig->GetString(SPTogglePanel::SettingsSection, SPTogglePanel::AnimBlueprintKey, SavedPath, GEditorPerProjectIni) && !SavedPath.IsEmpty())
	{
		AnimBlueprintPath = MoveTemp(SavedPath);
	}
	if (GConfig->GetString(SPTogglePanel::SettingsSection, SPTogglePanel::SaveGameBlueprintKey, SavedPath, GEditorPerProjectIni) && !SavedPath.IsEmpty())
	{
		SaveGameBlueprintPath = MoveTemp(SavedPath);
	}
	if (GConfig->GetString(SPTogglePanel::SettingsSection, SPTogglePanel::CharacterFolderKey, SavedPath, GEditorPerProjectIni) && !SavedPath.IsEmpty())
	{
		CharacterFolderPath = MoveTemp(SavedPath);
	}
}

void SSPBlueprintToggleToolPanel::SaveBlueprintSettings() const
{
	if (!GConfig)
	{
		return;
	}

	GConfig->SetString(SPTogglePanel::SettingsSection, SPTogglePanel::AnimBlueprintKey, *AnimBlueprintPath, GEditorPerProjectIni);
	GConfig->SetString(SPTogglePanel::SettingsSection, SPTogglePanel::SaveGameBlueprintKey, *SaveGameBlueprintPath, GEditorPerProjectIni);
	GConfig->SetString(SPTogglePanel::SettingsSection, SPTogglePanel::CharacterFolderKey, *CharacterFolderPath, GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);
}

void SSPBlueprintToggleToolPanel::OnSourceMaterialChanged(const FAssetData& AssetData)
{
	if (AssetData.IsValid())
	{
		SourceMaterialPath = AssetData.GetSoftObjectPath().ToString();
	}
}

void SSPBlueprintToggleToolPanel::OnTextureGroupSourceMaterialChanged(const FAssetData& AssetData, const int32 GroupIndex)
{
	if (AssetData.IsValid() && TextureMaterialGroups.IsValidIndex(GroupIndex))
	{
		TextureMaterialGroups[GroupIndex].SourceMaterialPath = AssetData.GetSoftObjectPath().ToString();
		SourceMaterialPath = TextureMaterialGroups[GroupIndex].SourceMaterialPath;
	}
}

void SSPBlueprintToggleToolPanel::OnTextureChanged(const FAssetData& AssetData, const int32 GroupIndex, const int32 TextureIndex)
{
	if (AssetData.IsValid() &&
		TextureMaterialGroups.IsValidIndex(GroupIndex) &&
		TextureMaterialGroups[GroupIndex].TexturePaths.IsValidIndex(TextureIndex))
	{
		if (ShouldFilterTextureAsset(AssetData))
		{
			ShowPanelError(LOCTEXT("TextureOutsideCharacterFolder", "Choose a texture inside the selected Character Folder."));
			return;
		}
		TextureMaterialGroups[GroupIndex].TexturePaths[TextureIndex] = AssetData.GetSoftObjectPath().ToString();
	}
}

void SSPBlueprintToggleToolPanel::OnMaterialInterfaceChanged(const FAssetData& AssetData, int32 MaterialIndex)
{
	if (AssetData.IsValid() && MaterialInterfacePaths.IsValidIndex(MaterialIndex))
	{
		if (ShouldFilterMaterialInterfaceAsset(AssetData))
		{
			ShowPanelError(LOCTEXT("MaterialInterfaceOutsideCharacterFolder", "Choose a material inside the selected Character Folder."));
			return;
		}
		MaterialInterfacePaths[MaterialIndex] = AssetData.GetSoftObjectPath().ToString();
	}
}

void SSPBlueprintToggleToolPanel::OnTextureTunerSourceMaterialChanged(const FAssetData& AssetData)
{
	if (!AssetData.IsValid())
	{
		return;
	}

	UMaterialInterface* Material = Cast<UMaterialInterface>(AssetData.GetAsset());
	if (!Material)
	{
		ShowPanelError(LOCTEXT("InvalidTextureTunerMaterial", "Choose a valid Source Material."));
		return;
	}

	TextureTunerSourceMaterialPath = AssetData.GetSoftObjectPath().ToString();
	PopulateTextureTunerFromMaterial(Material);
}

void SSPBlueprintToggleToolPanel::OnTextureTunerTextureChanged(const FAssetData& AssetData, const bool bLightMap)
{
	if (!AssetData.IsValid())
	{
		return;
	}
	if (ShouldFilterTextureAsset(AssetData))
	{
		ShowPanelError(LOCTEXT("TextureTunerTextureOutsideCharacterFolder", "Choose a texture inside the selected Character Folder."));
		return;
	}

	if (bLightMap)
	{
		TextureTunerLightMapPath = AssetData.GetSoftObjectPath().ToString();
		if (TuneLightMapCheckBox.IsValid())
		{
			TuneLightMapCheckBox->SetIsChecked(ECheckBoxState::Checked);
		}
	}
	else
	{
		TextureTunerIDTexturePath = AssetData.GetSoftObjectPath().ToString();
		if (TuneIDTextureCheckBox.IsValid())
		{
			TuneIDTextureCheckBox->SetIsChecked(ECheckBoxState::Checked);
		}
	}
}

void SSPBlueprintToggleToolPanel::PopulateTextureTunerFromMaterial(UMaterialInterface* Material)
{
	if (!Material)
	{
		return;
	}

	auto ReadTextureParameter = [Material](const FName ParameterName) -> UTexture*
	{
		UTexture* Texture = nullptr;
		Material->GetTextureParameterValue(FMaterialParameterInfo(ParameterName), Texture);
		return Texture;
	};

	if (UTexture* LightMap = ReadTextureParameter(TEXT("LightMap")))
	{
		TextureTunerLightMapPath = LightMap->GetPathName();
		if (TuneLightMapCheckBox.IsValid())
		{
			TuneLightMapCheckBox->SetIsChecked(ECheckBoxState::Checked);
		}
	}
	else
	{
		TextureTunerLightMapPath.Empty();
		if (TuneLightMapCheckBox.IsValid())
		{
			TuneLightMapCheckBox->SetIsChecked(ECheckBoxState::Unchecked);
		}
	}

	if (UTexture* IDTexture = ReadTextureParameter(TEXT("ID_Tex")))
	{
		TextureTunerIDTexturePath = IDTexture->GetPathName();
		if (TuneIDTextureCheckBox.IsValid())
		{
			TuneIDTextureCheckBox->SetIsChecked(ECheckBoxState::Checked);
		}
	}
	else
	{
		TextureTunerIDTexturePath.Empty();
		if (TuneIDTextureCheckBox.IsValid())
		{
			TuneIDTextureCheckBox->SetIsChecked(ECheckBoxState::Unchecked);
		}
	}
}

bool SSPBlueprintToggleToolPanel::ShouldFilterTextureAsset(const FAssetData& AssetData) const
{
	if (!AssetData.IsValid())
	{
		return false;
	}

	FString FilterRoot = CharacterFolderPath.IsEmpty() ? InferCharacterFolderFromAnimBlueprint() : CharacterFolderPath;
	FilterRoot.TrimStartAndEndInline();
	FilterRoot.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (!FPackageName::IsValidLongPackageName(FilterRoot))
	{
		return false;
	}

	FString PackagePath = AssetData.PackagePath.ToString();
	PackagePath.ReplaceInline(TEXT("\\"), TEXT("/"));
	FString FilterPrefix = FilterRoot;
	if (!FilterPrefix.EndsWith(TEXT("/")))
	{
		FilterPrefix += TEXT("/");
	}
	return PackagePath != FilterRoot && !PackagePath.StartsWith(FilterPrefix);
}

bool SSPBlueprintToggleToolPanel::ShouldFilterMaterialInterfaceAsset(const FAssetData& AssetData) const
{
	if (!AssetData.IsValid())
	{
		return false;
	}

	FString FilterRoot = CharacterFolderPath.IsEmpty() ? InferCharacterFolderFromAnimBlueprint() : CharacterFolderPath;
	FilterRoot.TrimStartAndEndInline();
	FilterRoot.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (!FPackageName::IsValidLongPackageName(FilterRoot))
	{
		return false;
	}

	FString PackagePath = AssetData.PackagePath.ToString();
	PackagePath.ReplaceInline(TEXT("\\"), TEXT("/"));
	FString FilterPrefix = FilterRoot;
	if (!FilterPrefix.EndsWith(TEXT("/")))
	{
		FilterPrefix += TEXT("/");
	}
	return PackagePath != FilterRoot && !PackagePath.StartsWith(FilterPrefix);
}

void SSPBlueprintToggleToolPanel::UpdateAssetSummaryText() const
{
	if (AssetSummaryText.IsValid())
	{
		AssetSummaryText->SetText(FText::Format(
			LOCTEXT("AssetSummary", "AnimBP: {0}    SaveGame: {1}    Character Folder: {2}"),
			FText::FromString(GetShortAssetName(AnimBlueprintPath)),
			FText::FromString(GetShortAssetName(SaveGameBlueprintPath)),
			FText::FromString(CharacterFolderPath)));
	}
}

FString SSPBlueprintToggleToolPanel::GetShortAssetName(const FString& ObjectPath) const
{
	int32 DotIndex = INDEX_NONE;
	if (ObjectPath.FindLastChar(TEXT('.'), DotIndex))
	{
		return ObjectPath.Mid(DotIndex + 1);
	}

	int32 SlashIndex = INDEX_NONE;
	if (ObjectPath.FindLastChar(TEXT('/'), SlashIndex))
	{
		return ObjectPath.Mid(SlashIndex + 1);
	}

	return ObjectPath;
}

FString SSPBlueprintToggleToolPanel::InferCharacterFolderFromAnimBlueprint() const
{
	FString PackageName = AnimBlueprintPath;
	const int32 DotIndex = PackageName.Find(TEXT("."));
	if (DotIndex != INDEX_NONE)
	{
		PackageName.LeftInline(DotIndex);
	}
	if (FPackageName::IsValidLongPackageName(PackageName))
	{
		return FPackageName::GetLongPackagePath(PackageName);
	}
	return SPCharacterPaths::HeroRoot;
}

bool SSPBlueprintToggleToolPanel::SyncBlueprintPathsFromCharacterFolder()
{
	CharacterFolderPath.TrimStartAndEndInline();
	FPaths::NormalizeDirectoryName(CharacterFolderPath);
	if (!FPackageName::IsValidLongPackageName(CharacterFolderPath))
	{
		return false;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> Assets;
	AssetRegistryModule.Get().GetAssetsByPath(FName(*CharacterFolderPath), Assets, true);

	const FString BaseName = SPCharacterPaths::GetCharacterName(CharacterFolderPath).ToLower();
	FString BestAnimPath;
	FString BestSavePath;
	int32 BestAnimScore = MIN_int32;
	int32 BestSaveScore = MIN_int32;
	const TArray<FString> AnimKeywords = { TEXT("animbp"), TEXT("animblueprint"), TEXT("anim_blueprint") };
	const TArray<FString> SaveKeywords = { TEXT("savegame"), TEXT("saved"), TEXT("save") };

	auto ScoreAssetName = [&BaseName, this](const FAssetData& AssetData, const TArray<FString>& Keywords)
	{
		const FString LowerName = AssetData.AssetName.ToString().ToLower();
		int32 Score = AssetData.PackagePath.ToString() == CharacterFolderPath ? 100 : 0;
		if (!BaseName.IsEmpty() && LowerName.Contains(BaseName))
		{
			Score += 30;
		}
		for (const FString& Keyword : Keywords)
		{
			if (LowerName.Contains(Keyword))
			{
				Score += 20;
			}
		}
		if (LowerName == BaseName || LowerName.StartsWith(BaseName + TEXT("_")))
		{
			Score += 10;
		}
		return Score;
	};

	for (const FAssetData& AssetData : Assets)
	{
		if (AssetData.AssetClassPath == UAnimBlueprint::StaticClass()->GetClassPathName())
		{
			const int32 Score = ScoreAssetName(AssetData, AnimKeywords);
			if (Score > BestAnimScore)
			{
				BestAnimScore = Score;
				BestAnimPath = AssetData.GetSoftObjectPath().ToString();
			}
			continue;
		}

		if (AssetData.AssetClassPath != UBlueprint::StaticClass()->GetClassPathName())
		{
			continue;
		}

		const FString LowerName = AssetData.AssetName.ToString().ToLower();
		bool bIsSaveGameBlueprint = LowerName.Contains(TEXT("save"));
		if (UBlueprint* Blueprint = Cast<UBlueprint>(AssetData.GetAsset()))
		{
			bIsSaveGameBlueprint =
				bIsSaveGameBlueprint ||
				(Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(USaveGame::StaticClass())) ||
				(Blueprint->GeneratedClass && Blueprint->GeneratedClass->IsChildOf(USaveGame::StaticClass()));
		}

		if (bIsSaveGameBlueprint)
		{
			const int32 Score = ScoreAssetName(AssetData, SaveKeywords);
			if (Score > BestSaveScore)
			{
				BestSaveScore = Score;
				BestSavePath = AssetData.GetSoftObjectPath().ToString();
			}
		}
	}

	bool bChanged = false;
	if (!BestAnimPath.IsEmpty() && AnimBlueprintPath != BestAnimPath)
	{
		AnimBlueprintPath = MoveTemp(BestAnimPath);
		bChanged = true;
	}
	if (!BestSavePath.IsEmpty() && SaveGameBlueprintPath != BestSavePath)
	{
		SaveGameBlueprintPath = MoveTemp(BestSavePath);
		bChanged = true;
	}
	return bChanged;
}

bool SSPBlueprintToggleToolPanel::ParseMaterialVisibilityGroups(TArray<FSPMaterialVisibilityGroup>& OutGroups, FString& OutError) const
{
	return SPMaterialVisibilityInput::Parse(SPTogglePanel::TextBoxString(MaterialIDsBox), OutGroups, OutError);
}

bool SSPBlueprintToggleToolPanel::ParseTextureMaterialSlots(TArray<int32>& OutMaterialSlots, FString& OutError) const
{
	return ParseMaterialSlotsText(SPTogglePanel::TextBoxString(GetActiveMaterialSlotsBox()), OutMaterialSlots, OutError);
}

bool SSPBlueprintToggleToolPanel::ParseMaterialSlotsText(const FString& RawText, TArray<int32>& OutMaterialSlots, FString& OutError) const
{
	OutMaterialSlots.Reset();

	FString RawValue = RawText;
	RawValue.TrimStartAndEndInline();
	RawValue.ReplaceInline(TEXT(";"), TEXT(","));
	RawValue.ReplaceInline(TEXT(" "), TEXT(","));
	RawValue.ReplaceInline(TEXT("\r"), TEXT(","));
	RawValue.ReplaceInline(TEXT("\n"), TEXT(","));
	RawValue.ReplaceInline(TEXT("\t"), TEXT(","));

	if (RawValue.IsEmpty())
	{
		OutError = TEXT("Enter at least one Material Slot, for example 12 or 12,13.");
		return false;
	}

	TArray<FString> Parts;
	RawValue.ParseIntoArray(Parts, TEXT(","), true);
	for (FString Part : Parts)
	{
		Part.TrimStartAndEndInline();
		if (Part.IsEmpty())
		{
			continue;
		}

		int32 MaterialSlot = INDEX_NONE;
		if (!LexTryParseString(MaterialSlot, *Part) || MaterialSlot < 0)
		{
			OutError = FString::Printf(TEXT("Invalid Material Slot: %s"), *Part);
			return false;
		}

		OutMaterialSlots.AddUnique(MaterialSlot);
	}

	if (OutMaterialSlots.Num() == 0)
	{
		OutError = TEXT("Enter at least one valid Material Slot.");
		return false;
	}

	return true;
}

bool SSPBlueprintToggleToolPanel::ParseTextureMaterialGroups(TArray<FSPTextureMaterialSlotGroup>& OutGroups, FString& OutError) const
{
	OutGroups.Reset();

	TSet<int32> UsedSlots;
	for (int32 GroupIndex = 0; GroupIndex < TextureMaterialGroups.Num(); ++GroupIndex)
	{
		const FTextureMaterialGroupInput& InputGroup = TextureMaterialGroups[GroupIndex];
		const FString SlotText = InputGroup.SlotsBox.IsValid() ? InputGroup.SlotsBox->GetText().ToString() : InputGroup.SlotList;

		FSPTextureMaterialSlotGroup& OutputGroup = OutGroups.AddDefaulted_GetRef();
		OutputGroup.SourceMaterialPath = InputGroup.SourceMaterialPath;
		OutputGroup.SourceMaterialPath.TrimStartAndEndInline();
		OutputGroup.TexturePaths = InputGroup.TexturePaths;

		if (OutputGroup.SourceMaterialPath.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Choose Source Material for Material Group %d."), GroupIndex + 1);
			return false;
		}

		FString SlotError;
		if (!ParseMaterialSlotsText(SlotText, OutputGroup.MaterialElementIndices, SlotError))
		{
			OutError = FString::Printf(TEXT("Material Group %d: %s"), GroupIndex + 1, *SlotError);
			return false;
		}

		for (const int32 SlotIndex : OutputGroup.MaterialElementIndices)
		{
			if (UsedSlots.Contains(SlotIndex))
			{
				OutError = FString::Printf(TEXT("Material Slot %d is assigned to more than one Source Material group."), SlotIndex);
				return false;
			}
			UsedSlots.Add(SlotIndex);
		}

		for (FString& TexturePath : OutputGroup.TexturePaths)
		{
			TexturePath.TrimStartAndEndInline();
		}
		if (OutputGroup.TexturePaths.Num() < 2)
		{
			OutError = FString::Printf(TEXT("Material Group %d needs at least two textures."), GroupIndex + 1);
			return false;
		}
		for (int32 TextureIndex = 0; TextureIndex < OutputGroup.TexturePaths.Num(); ++TextureIndex)
		{
			if (OutputGroup.TexturePaths[TextureIndex].IsEmpty())
			{
				OutError = FString::Printf(TEXT("Material Group %d: choose Texture %d."), GroupIndex + 1, TextureIndex + 1);
				return false;
			}
		}
	}

	OutGroups.RemoveAll([](const FSPTextureMaterialSlotGroup& Group)
	{
		return Group.SourceMaterialPath.IsEmpty() || Group.MaterialElementIndices.IsEmpty();
	});

	if (OutGroups.IsEmpty())
	{
		OutError = TEXT("Add at least one Source Material and Material Slot(s) group.");
		return false;
	}

	const int32 ExpectedTextureCount = OutGroups[0].TexturePaths.Num();
	for (int32 GroupIndex = 1; GroupIndex < OutGroups.Num(); ++GroupIndex)
	{
		if (OutGroups[GroupIndex].TexturePaths.Num() != ExpectedTextureCount)
		{
			OutError = FString::Printf(
				TEXT("Material Group %d has %d textures, but Material Group 1 has %d. All groups must have the same number of texture states."),
				GroupIndex + 1,
				OutGroups[GroupIndex].TexturePaths.Num(),
				ExpectedTextureCount);
			return false;
		}
	}

	return true;
}

TSharedPtr<SEditableTextBox> SSPBlueprintToggleToolPanel::GetActiveMaterialSlotsBox() const
{
	if (ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner)
	{
		return TextureTunerSlotsBox;
	}
	return MaterialInterfaceSlotsBox;
}

void SSPBlueprintToggleToolPanel::ShowPanelError(const FText& ErrorText) const
{
	if (StatusText.IsValid())
	{
		StatusText->SetText(ErrorText);
	}

	FNotificationInfo Info(ErrorText);
	Info.ExpireDuration = 6.0f;
	TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
	if (Notification.IsValid())
	{
		Notification->SetCompletionState(SNotificationItem::CS_Fail);
	}
}

FReply SSPBlueprintToggleToolPanel::OnGenerateClicked()
{
	using namespace SPTogglePanel;

	const FString ToggleVariableName = TextBoxString(ToggleVariableBox).TrimStartAndEnd();
	const FString KeyName = TextBoxString(KeyNameBox).TrimStartAndEnd();
	if (ToggleVariableName.IsEmpty())
	{
		ShowPanelError(LOCTEXT("MissingAnimVariable", "Fill in Anim Variable."));
		return FReply::Handled();
	}

	if (KeyName.IsEmpty() && ToggleMode != ESPBlueprintToggleMode::TextureChannelTuner)
	{
		ShowPanelError(LOCTEXT("MissingKey", "Fill in Key."));
		return FReply::Handled();
	}

	TArray<FSPMaterialVisibilityGroup> MaterialVisibilityGroups;
	TArray<int32> MaterialIDs;
	TArray<int32> TextureMaterialSlots;
	TArray<FSPTextureMaterialSlotGroup> TextureMaterialGroupsForGeneration;
	if (ToggleMode == ESPBlueprintToggleMode::MaterialSection)
	{
		FString MaterialIDError;
		if (!ParseMaterialVisibilityGroups(MaterialVisibilityGroups, MaterialIDError))
		{
			ShowPanelError(FText::FromString(MaterialIDError));
			return FReply::Handled();
		}
		for (const FSPMaterialVisibilityGroup& Group : MaterialVisibilityGroups)
		{
			MaterialIDs.Append(Group.MaterialIDs);
		}

		const int32 InitialState = InitialStateSpinBox.IsValid() ? InitialStateSpinBox->GetValue() : 0;
		const int32 StateCount = MaterialVisibilityGroups.Num() + (SPMaterialVisibilityInput::IsGroupCycle(TextBoxString(MaterialIDsBox)) ? 0 : 1);
		if (InitialState < 0 || InitialState >= StateCount)
		{
			ShowPanelError(FText::Format(
				LOCTEXT("InvalidInitialState", "Initial State must be between 0 and {0} for the current Material ID groups."),
				FText::AsNumber(StateCount - 1)));
			return FReply::Handled();
		}
	}
	else if (ToggleMode == ESPBlueprintToggleMode::Texture)
	{
		FString MaterialSlotError;
		if (!ParseTextureMaterialGroups(TextureMaterialGroupsForGeneration, MaterialSlotError))
		{
			ShowPanelError(FText::FromString(MaterialSlotError));
			return FReply::Handled();
		}
		for (const FSPTextureMaterialSlotGroup& Group : TextureMaterialGroupsForGeneration)
		{
			for (const int32 SlotIndex : Group.MaterialElementIndices)
			{
				TextureMaterialSlots.AddUnique(SlotIndex);
			}
		}
		if (!IsChecked(InitGraphCheckBox))
		{
			ShowPanelError(LOCTEXT("TextureNeedsInit", "Texture switch mode requires Initialize graph so the dynamic material instance can be created."));
			return FReply::Handled();
		}
		if (TextBoxString(TextureParameterBox).TrimStartAndEnd().IsEmpty())
		{
			ShowPanelError(LOCTEXT("MissingTextureParameter", "Select a texture parameter or enter a name such as BaseMap."));
			return FReply::Handled();
		}
	}
	else if (ToggleMode == ESPBlueprintToggleMode::MaterialInterface)
	{
		FString MaterialSlotError;
		if (!ParseTextureMaterialSlots(TextureMaterialSlots, MaterialSlotError))
		{
			ShowPanelError(FText::FromString(MaterialSlotError));
			return FReply::Handled();
		}
		if (MaterialInterfacePaths.Num() < 2)
		{
			ShowPanelError(LOCTEXT("TooFewMaterialInterfaces", "Material switch mode requires at least two materials."));
			return FReply::Handled();
		}
		for (int32 MaterialIndex = 0; MaterialIndex < MaterialInterfacePaths.Num(); ++MaterialIndex)
		{
			if (MaterialInterfacePaths[MaterialIndex].IsEmpty())
			{
				ShowPanelError(FText::Format(LOCTEXT("MissingMaterialAtIndex", "Choose Material {0}."), FText::AsNumber(MaterialIndex + 1)));
				return FReply::Handled();
			}
		}
	}
	else if (ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner)
	{
		FString MaterialSlotError;
		if (!ParseTextureMaterialSlots(TextureMaterialSlots, MaterialSlotError))
		{
			ShowPanelError(FText::FromString(MaterialSlotError));
			return FReply::Handled();
		}
		if (TextureTunerSourceMaterialPath.TrimStartAndEnd().IsEmpty())
		{
			ShowPanelError(LOCTEXT("TextureTunerMissingMaterial", "Analyze and choose a Source Material first."));
			return FReply::Handled();
		}

		const bool bTuneLightMap = IsChecked(TuneLightMapCheckBox);
		const bool bTuneIDTexture = IsChecked(TuneIDTextureCheckBox);
		if (!bTuneLightMap && !bTuneIDTexture)
		{
			ShowPanelError(LOCTEXT("TextureTunerNoMaps", "Enable LightMap, ID_Tex, or both."));
			return FReply::Handled();
		}
		if (bTuneLightMap && TextureTunerLightMapPath.TrimStartAndEnd().IsEmpty())
		{
			ShowPanelError(LOCTEXT("TextureTunerMissingLightMap", "Choose the material's LightMap texture."));
			return FReply::Handled();
		}
		if (bTuneIDTexture && TextureTunerIDTexturePath.TrimStartAndEnd().IsEmpty())
		{
			ShowPanelError(LOCTEXT("TextureTunerMissingIDTex", "Choose the material's ID_Tex texture."));
			return FReply::Handled();
		}
	}

	FSPBlueprintToggleGeneratorParams Params;
	Params.Mode = ToggleMode;
	Params.AnimBlueprintPath = AnimBlueprintPath;
	Params.SaveGameBlueprintPath = SaveGameBlueprintPath;
	Params.ToggleVariableName = ToggleVariableName;
	Params.SaveVariableName.Empty();
	FString EffectiveCharacterFolder = CharacterFolderPath.IsEmpty() ? InferCharacterFolderFromAnimBlueprint() : CharacterFolderPath;
	EffectiveCharacterFolder.TrimStartAndEndInline();
	EffectiveCharacterFolder.ReplaceInline(TEXT("\\"), TEXT("/"));
	Params.SlotName = SPCharacterPaths::MakeCharacterScopedSlotName(ToggleVariableName, EffectiveCharacterFolder);
	Params.KeyName = KeyName;
	Params.MaterialIDs = MaterialIDs;
	Params.MaterialID = MaterialIDs.Num() > 0 ? MaterialIDs[0] : 0;
	Params.bToggleMaterialIDsTogether = MaterialVisibilityGroups.Num() == 1 && MaterialVisibilityGroups[0].MaterialIDs.Num() > 1;
	Params.MaterialVisibilityGroups = MaterialVisibilityGroups;
	Params.bIncludeHiddenMaterialState = !SPMaterialVisibilityInput::IsGroupCycle(TextBoxString(MaterialIDsBox));
	Params.InitialState = ToggleMode == ESPBlueprintToggleMode::MaterialSection && InitialStateSpinBox.IsValid()
		? InitialStateSpinBox->GetValue()
		: 0;
	Params.SectionIndex = 0;
	Params.LODIndex = 0;
	Params.MaterialElementIndex = TextureMaterialSlots.Num() > 0 ? TextureMaterialSlots[0] : 0;
	Params.MaterialElementIndices = TextureMaterialSlots;
	Params.SourceMaterialPath = ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner
		? TextureTunerSourceMaterialPath
		: (TextureMaterialGroupsForGeneration.Num() > 0 ? TextureMaterialGroupsForGeneration[0].SourceMaterialPath : SourceMaterialPath);
	Params.TextureMaterialSlotGroups = TextureMaterialGroupsForGeneration;
	Params.TextureParameterName = TextBoxString(TextureParameterBox).TrimStartAndEnd();
	Params.TexturePaths = TextureMaterialGroupsForGeneration.Num() > 0 ? TextureMaterialGroupsForGeneration[0].TexturePaths : TArray<FString>();
	Params.MaterialInterfacePaths = MaterialInterfacePaths;
	Params.bTuneLightMap = IsChecked(TuneLightMapCheckBox);
	Params.bTuneIDTexture = IsChecked(TuneIDTextureCheckBox);
	Params.LightMapTexturePath = TextureTunerLightMapPath;
	Params.IDTexturePath = TextureTunerIDTexturePath;
	Params.bGenerateInitializeGraph = ToggleMode == ESPBlueprintToggleMode::TextureChannelTuner || IsChecked(InitGraphCheckBox);
	Params.bGenerateUpdateGraph = ToggleMode != ESPBlueprintToggleMode::TextureChannelTuner && IsChecked(UpdateGraphCheckBox);
	Params.bSaveAssets = IsChecked(SaveAssetsCheckBox);

	FSPBlueprintToggleGeneratorResult Result = FSPBlueprintToggleGenerator::Generate(Params);
	const FString DisplayText = Result.ToDisplayString();

	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(DisplayText));
	}

	FNotificationInfo Info(Result.bSuccess ? LOCTEXT("GenerateSuccess", "SP toggle nodes generated.") : LOCTEXT("GenerateFailed", "SP toggle node generation failed."));
	Info.ExpireDuration = Result.bSuccess ? 4.0f : 8.0f;
	TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
	if (Notification.IsValid())
	{
		Notification->SetCompletionState(Result.bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
