// Per-slot rules are edited against the selected AnimBP's preview mesh.
// The modal window stages changes until Apply. Cancel never touches the asset.
#include "SSPBlueprintToggleToolPanel.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInterface.h"
#include "Misc/MessageDialog.h"
#include "SPSlotVisibility.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/STextComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SSPSlotVisibilityDialog"

namespace SPSlotVisibilityDialog
{
	struct FDialog
	{
		TWeakObjectPtr<UAnimBlueprint> Blueprint;
		TWeakObjectPtr<USkeletalMesh> Mesh;
		TWeakPtr<SWindow> Window;
		TSharedPtr<STextBlock> Feedback;
		TArray<TSharedPtr<FString>> Options;
		TArray<TSharedPtr<STextComboBox>> Boxes;
		TSet<int32> ShowAllSlots;
		TArray<FName> Names;
		TArray<FString> Missing;
		bool bApplied = false;

		bool CheckSlots()
		{
			if (!Blueprint.IsValid() || !Mesh.IsValid() || FSPSlotVisibility::PreviewMesh(Blueprint.Get()) != Mesh.Get()
				|| Mesh->GetMaterials().Num() != Names.Num())
			{
				Feedback->SetText(LOCTEXT("MeshChanged", "预览网格已变更，请重新打开槽位显隐。"));
				return false;
			}
			for (int32 ID = 0; ID < Names.Num(); ++ID)
			{
				if (Mesh->GetMaterials()[ID].MaterialSlotName != Names[ID])
				{
					Feedback->SetText(LOCTEXT("SlotsChanged", "槽位已变更，请重新打开槽位显隐。"));
					return false;
				}
			}
			return true;
		}

		FReply ShowAll()
		{
			if (!CheckSlots())
			{
				return FReply::Handled();
			}
			TArray<FSPSlotVisibilityRule> Rules;
			FString Error;
			if (!FSPSlotVisibility::BuildShowAllRules(Blueprint.Get(), Rules, Error))
			{
				Feedback->SetText(FText::FromString(Error));
				return FReply::Handled();
			}
			for (const FSPSlotVisibilityRule& Rule : Rules)
			{
				Boxes[Rule.MaterialID]->SetSelectedItem(Options[static_cast<int32>(Rule.Mode)]);
				// SetSelectedItem can fire OnSelectionChanged, so mark the slot afterwards.
				ShowAllSlots.Add(Rule.MaterialID);
			}
			Feedback->SetText(FText::GetEmpty());
			return FReply::Handled();
		}

		FReply Apply()
		{
			if (!CheckSlots())
			{
				return FReply::Handled();
			}
			TArray<FSPSlotVisibilityRule> Rules;
			for (int32 ID = 0; ID < Boxes.Num(); ++ID)
			{
				const int32 Choice = Options.IndexOfByKey(Boxes[ID]->GetSelectedItem());
				if (Choice == INDEX_NONE)
				{
					Feedback->SetText(LOCTEXT("MissingChoice", "请为每个槽位选择控制模式。"));
					return FReply::Handled();
				}
				if (Choice > 0)
				{
					Rules.Add(FSPSlotVisibilityRule{ Names[ID], ID, static_cast<ESPSlotVisibilityMode>(Choice), ShowAllSlots.Contains(ID) });
				}
			}
			if (!Missing.IsEmpty() && FMessageDialog::Open(EAppMsgType::YesNo, FText::Format(
				LOCTEXT("DropRules", "以下槽名已丢失或重名，无法恢复原规则。要移除这些规则并应用当前设置吗？\n{0}"),
				FText::FromString(FString::Join(Missing, TEXT(", "))))) != EAppReturnType::Yes)
			{
				return FReply::Handled();
			}
			FString Error;
			if (!FSPSlotVisibility::Apply(Blueprint.Get(), Rules, Error))
			{
				Feedback->SetText(FText::FromString(Error));
				return FReply::Handled();
			}
			bApplied = true;
			if (TSharedPtr<SWindow> Dialog = Window.Pin())
			{
				Dialog->RequestDestroyWindow();
			}
			return FReply::Handled();
		}
	};
}

FReply SSPBlueprintToggleToolPanel::OnOpenSlotVisibilityClicked()
{
	UAnimBlueprint* Anim = AnimBlueprintPath.IsEmpty() ? nullptr : LoadObject<UAnimBlueprint>(nullptr, *AnimBlueprintPath);
	USkeletalMesh* Mesh = Anim ? FSPSlotVisibility::PreviewMesh(Anim) : nullptr;
	if (!Anim || !Mesh)
	{
		ShowPanelError(Anim ? LOCTEXT("NoMesh", "请先在动画蓝图中选择预览网格（Preview Mesh）。")
			: LOCTEXT("NoAnim", "请先在 Settings 中选择动画蓝图（Anim Blueprint）。"));
		return FReply::Handled();
	}
	TArray<FSPSlotVisibilityRule> Stored;
	FString Error;
	if (!FSPSlotVisibility::Read(Anim, Stored, Error))
	{
		ShowPanelError(FText::FromString(Error));
		return FReply::Handled();
	}

	const auto State = MakeShared<SPSlotVisibilityDialog::FDialog>();
	State->Blueprint = Anim;
	State->Mesh = Mesh;
	// The order here mirrors ESPSlotVisibilityMode.
	State->Options = {
		MakeShared<FString>(LOCTEXT("Game", "游戏控制 / Game").ToString()),
		MakeShared<FString>(LOCTEXT("Show", "始终显示 / Always show").ToString()),
		MakeShared<FString>(LOCTEXT("Hide", "始终隐藏 / Always hide").ToString()),
		MakeShared<FString>(LOCTEXT("Follow", "跟随切换 / Follow toggle").ToString())
	};

	const TArray<FSkeletalMaterial>& Slots = Mesh->GetMaterials();
	for (const FSkeletalMaterial& Slot : Slots)
	{
		State->Names.Add(Slot.MaterialSlotName);
	}

	// Never transfer a rule to a different slot simply because it inherited the same ID.
	TMap<int32, ESPSlotVisibilityMode> Selected;
	bool bMoved = false;
	for (const FSPSlotVisibilityRule& Rule : Stored)
	{
		const int32 ID = State->Names.IndexOfByKey(Rule.SlotName);
		if (ID == INDEX_NONE || ID != State->Names.FindLast(Rule.SlotName)
			|| !State->Options.IsValidIndex(static_cast<int32>(Rule.Mode)))
		{
			State->Missing.Add(Rule.SlotName.ToString());
			continue;
		}
		bMoved |= ID != Rule.MaterialID;
		Selected.Add(ID, Rule.Mode);
		if (Rule.bFromShowAll)
		{
			State->ShowAllSlots.Add(ID);
		}
	}

	TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(1, 0.4f).FillColumn(2, 0.6f);
	auto Label = [&Grid](int32 Column, int32 Row, const FText& Text)
	{
		Grid->AddSlot(Column, Row).Padding(5, 4).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Text).ToolTipText(Text).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		];
	};
	Label(0, 0, LOCTEXT("ID", "ID"));
	Label(1, 0, LOCTEXT("Name", "槽名 / Slot"));
	Label(2, 0, LOCTEXT("Material", "材质 / Material"));
	Label(3, 0, LOCTEXT("Mode", "控制模式 / Mode"));

	for (int32 ID = 0; ID < Slots.Num(); ++ID)
	{
		Label(0, ID + 1, FText::AsNumber(ID));
		Label(1, ID + 1, FText::FromName(Slots[ID].MaterialSlotName));
		Label(2, ID + 1, FText::FromString(GetNameSafe(Slots[ID].MaterialInterface.Get())));
		TSharedPtr<STextComboBox> Box;
		Grid->AddSlot(3, ID + 1).Padding(5, 3)
		[
			SNew(SBox).WidthOverride(216)
			[
				SAssignNew(Box, STextComboBox)
				.OptionsSource(&State->Options)
				.InitiallySelectedItem(State->Options[static_cast<int32>(Selected.FindRef(ID))])
				.ToolTipText_Lambda([WeakState = State.ToWeakPtr(), ID]()
				{
					const auto Dialog = WeakState.Pin();
					return Dialog && Dialog->ShowAllSlots.Contains(ID)
						? LOCTEXT("AutoMode", "该槽由“全部始终显示”自动管理。更改此选项后，该槽将改用手动设置。")
						: FText::GetEmpty();
				})
				.OnSelectionChanged_Lambda([WeakState = State.ToWeakPtr(), ID](TSharedPtr<FString>, ESelectInfo::Type)
				{
					if (const auto Dialog = WeakState.Pin())
					{
						Dialog->ShowAllSlots.Remove(ID);
					}
				})
			]
		];
		State->Boxes.Add(Box);
	}

	TArray<FString> Notes;
	if (!Anim->GeneratedClass || Mesh->GetPostProcessAnimBlueprint().Get() != Anim->GeneratedClass.Get())
	{
		Notes.Add(LOCTEXT("Unbound", "该网格尚未将此动画蓝图设为 Post Process Anim Blueprint，绑定后才能在游戏中生效。").ToString());
	}
	if (bMoved)
	{
		Notes.Add(LOCTEXT("Moved", "已按槽名匹配新的 ID。若使用跟随切换，请先刷新或重建对应的切换逻辑。").ToString());
	}
	if (!State->Missing.IsEmpty())
	{
		Notes.Add(FText::Format(LOCTEXT("Lost", "无法匹配的旧规则：{0}"), FText::FromString(FString::Join(State->Missing, TEXT(", ")))).ToString());
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("Title", "SP Slot Visibility / 槽位显隐"))
		.ClientSize(FVector2D(840, 580)).MinWidth(680).MinHeight(360)
		.SupportsMinimize(false).SupportsMaximize(true);
	State->Window = Window;
	Window->SetContent(
		SNew(SBorder).Padding(14).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
				.Text(FText::Format(LOCTEXT("Assets", "{0}   /   {1}"), FText::FromString(Anim->GetName()), FText::FromString(Mesh->GetName())))
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text(LOCTEXT("Hint", "“全部始终显示”会让有显隐切换的槽自动跟随切换，其余槽始终显示。之后生成或重编切换时会自动更新。可单独调整各槽，应用后请保存动画蓝图。"))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.0f, 0.69f, 0.2f))
				.Text(FText::FromString(FString::Join(Notes, TEXT("\n"))))
				.Visibility(Notes.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
			]
			+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0, 10)
			[
				SNew(SScrollBox) + SScrollBox::Slot()[ Grid ]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(State->Feedback, STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.0f, 0.36f, 0.24f))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(LOCTEXT("Clear", "全部交给游戏 / Reset all"))
					.OnClicked_Lambda([State]()
					{
						State->ShowAllSlots.Reset();
						for (const TSharedPtr<STextComboBox>& Box : State->Boxes)
						{
							Box->SetSelectedItem(State->Options[0]);
						}
						State->Feedback->SetText(FText::GetEmpty());
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
				[
					SNew(SButton).Text(LOCTEXT("ShowAll", "全部始终显示 / Show all"))
					.ToolTipText(LOCTEXT("ShowAllTip", "覆盖当前所有槽位的选择，保留普通显隐开关和切换树的控制。点击“应用并编译”后生效。"))
					.OnClicked_Lambda([State]() { return State->ShowAll(); })
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).Padding(0, 0, 8, 0)
				[
					SNew(SButton).Text(LOCTEXT("Cancel", "取消 / Cancel"))
					.OnClicked_Lambda([State]()
					{
						if (TSharedPtr<SWindow> Dialog = State->Window.Pin())
						{
							Dialog->RequestDestroyWindow();
						}
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(LOCTEXT("Apply", "应用并编译 / Apply"))
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.OnClicked_Lambda([State]() { return State->Apply(); })
				]
			]
		]);
	FSlateApplication::Get().AddModalWindow(Window, SharedThis(this));
	if (State->bApplied && StatusText.IsValid())
	{
		StatusText->SetText(LOCTEXT("Applied", "槽位显隐已应用并编译，请保存动画蓝图。"));
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
