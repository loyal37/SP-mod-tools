#include "SPToggleGraphEditor.h"

#include "EdGraph/EdGraph.h"
#include "EdGraphUtilities.h"
#include "Editor.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "SPToggleGraph.h"
#include "SPToggleGraphCompiler.h"
#include "SPToggleGraphNodes.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "SGraphPanel.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SPToggleGraphEditor"

const FName FSPToggleGraphEditor::GraphTabId(TEXT("SPToggleGraphEditor_Graph"));
const FName FSPToggleGraphEditor::DetailsTabId(TEXT("SPToggleGraphEditor_Details"));
const FName FSPToggleGraphEditor::ResultTabId(TEXT("SPToggleGraphEditor_Result"));
const FName FSPToggleGraphEditor::AppIdentifier(TEXT("SPToggleGraphEditorApp"));

FSPToggleGraphZoomLevels::FSPToggleGraphZoomLevels()
{
	auto Add = [this](const float Amount, const TCHAR* Text, const EGraphRenderingLOD::Type LOD)
	{
		Entries.Add({ Amount, FText::FromString(Text), LOD });
	};
	// Below 1:1: the engine's own steps.
	Add(0.100f, TEXT("-12"), EGraphRenderingLOD::LowestDetail);
	Add(0.125f, TEXT("-11"), EGraphRenderingLOD::LowestDetail);
	Add(0.150f, TEXT("-10"), EGraphRenderingLOD::LowestDetail);
	Add(0.175f, TEXT("-9"), EGraphRenderingLOD::LowestDetail);
	Add(0.200f, TEXT("-8"), EGraphRenderingLOD::LowestDetail);
	Add(0.225f, TEXT("-7"), EGraphRenderingLOD::LowDetail);
	Add(0.250f, TEXT("-6"), EGraphRenderingLOD::LowDetail);
	Add(0.375f, TEXT("-5"), EGraphRenderingLOD::MediumDetail);
	Add(0.500f, TEXT("-4"), EGraphRenderingLOD::MediumDetail);
	Add(0.675f, TEXT("-3"), EGraphRenderingLOD::MediumDetail);
	Add(0.750f, TEXT("-2"), EGraphRenderingLOD::DefaultDetail);
	Add(0.875f, TEXT("-1"), EGraphRenderingLOD::DefaultDetail);
	Add(1.000f, TEXT("1:1"), EGraphRenderingLOD::DefaultDetail);
	// Above 1:1: larger steps up to 4x.
	Add(1.250f, TEXT("+1"), EGraphRenderingLOD::DefaultDetail);
	Add(1.500f, TEXT("+2"), EGraphRenderingLOD::FullyZoomedIn);
	Add(1.750f, TEXT("+3"), EGraphRenderingLOD::FullyZoomedIn);
	Add(2.000f, TEXT("+4"), EGraphRenderingLOD::FullyZoomedIn);
	Add(2.500f, TEXT("+5"), EGraphRenderingLOD::FullyZoomedIn);
	Add(3.000f, TEXT("+6"), EGraphRenderingLOD::FullyZoomedIn);
	Add(3.500f, TEXT("+7"), EGraphRenderingLOD::FullyZoomedIn);
	Add(4.000f, TEXT("+8"), EGraphRenderingLOD::FullyZoomedIn);
}

float FSPToggleGraphZoomLevels::GetZoomAmount(const int32 InZoomLevel) const
{
	return Entries[FMath::Clamp(InZoomLevel, 0, Entries.Num() - 1)].Amount;
}

int32 FSPToggleGraphZoomLevels::GetNearestZoomLevel(const float InZoomAmount) const
{
	int32 Nearest = 0;
	for (int32 Level = 1; Level < Entries.Num(); ++Level)
	{
		if (FMath::Abs(Entries[Level].Amount - InZoomAmount) < FMath::Abs(Entries[Nearest].Amount - InZoomAmount))
		{
			Nearest = Level;
		}
	}
	return Nearest;
}

FText FSPToggleGraphZoomLevels::GetZoomText(const int32 InZoomLevel) const
{
	return Entries[FMath::Clamp(InZoomLevel, 0, Entries.Num() - 1)].Text;
}

int32 FSPToggleGraphZoomLevels::GetNumZoomLevels() const
{
	return Entries.Num();
}

int32 FSPToggleGraphZoomLevels::GetDefaultZoomLevel() const
{
	// UE 5.4 also uses this index as the upper limit for an unmodified mouse wheel.
	return Entries.Num() - 1;
}

EGraphRenderingLOD::Type FSPToggleGraphZoomLevels::GetLOD(const int32 InZoomLevel) const
{
	return Entries[FMath::Clamp(InZoomLevel, 0, Entries.Num() - 1)].LOD;
}

void FSPToggleGraphEditor::ApplyZoomLevels(SGraphEditor& Editor)
{
	if (SGraphPanel* Panel = Editor.GetGraphPanel())
	{
		Panel->SetZoomLevelsContainer<FSPToggleGraphZoomLevels>();
		Editor.SetViewLocation(Panel->GetViewOffset(), 1.0f);
	}
}

FSPToggleGraphEditor::~FSPToggleGraphEditor()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

void FSPToggleGraphEditor::PostUndo(bool bSuccess)
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->ClearSelectionSet();
		GraphEditor->NotifyGraphChanged();
	}
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

void FSPToggleGraphEditor::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

void FSPToggleGraphEditor::InitEditor(EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, USPToggleGraph* InAsset)
{
	Asset = InAsset;
	Asset->EnsureGraph();
	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsArgs;
	DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsArgs.bHideSelectionTip = true;
	DetailsView = PropertyModule.CreateDetailView(DetailsArgs);
	DetailsView->SetObject(Asset);

	BindGraphCommands();

	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &FSPToggleGraphEditor::OnSelectedNodesChanged);
	Events.OnNodeDoubleClicked = FSingleNodeEvent::CreateSP(this, &FSPToggleGraphEditor::OnNodeDoubleClicked);
	FGraphAppearanceInfo Appearance;
	Appearance.CornerText = LOCTEXT("GraphCorner", "SP TOGGLE TREE");
	GraphEditor = SNew(SGraphEditor)
		.AdditionalCommands(GraphEditorCommands)
		.Appearance(Appearance)
		.GraphToEdit(Asset->Graph)
		.GraphEvents(Events)
		.AutoExpandActionMenu(true);
	ApplyZoomLevels(*GraphEditor);

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("SPToggleGraphEditor_Layout_v1")
		->AddArea
		(
			FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)
			->Split
			(
				FTabManager::NewStack()
				->SetSizeCoefficient(0.72f)
				->SetHideTabWell(true)
				->AddTab(GraphTabId, ETabState::OpenedTab)
			)
			->Split
			(
				FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.28f)
				->Split(FTabManager::NewStack()->SetSizeCoefficient(0.62f)->AddTab(DetailsTabId, ETabState::OpenedTab))
				->Split(FTabManager::NewStack()->SetSizeCoefficient(0.38f)->AddTab(ResultTabId, ETabState::OpenedTab))
			)
		);

	ExtendToolbar();
	InitAssetEditor(Mode, InitToolkitHost, AppIdentifier, Layout, true, true, Asset);
}

void FSPToggleGraphEditor::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenu", "SP Toggle Graph"));
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	InTabManager->RegisterTabSpawner(GraphTabId, FOnSpawnTab::CreateSP(this, &FSPToggleGraphEditor::SpawnGraphTab))
		.SetDisplayName(LOCTEXT("GraphTab", "Graph"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"));
	InTabManager->RegisterTabSpawner(DetailsTabId, FOnSpawnTab::CreateSP(this, &FSPToggleGraphEditor::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("DetailsTab", "Details"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));
	InTabManager->RegisterTabSpawner(ResultTabId, FOnSpawnTab::CreateSP(this, &FSPToggleGraphEditor::SpawnResultTab))
		.SetDisplayName(LOCTEXT("ResultTab", "Result"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Info"));
}

void FSPToggleGraphEditor::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
	InTabManager->UnregisterTabSpawner(GraphTabId);
	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(ResultTabId);
}

FName FSPToggleGraphEditor::GetToolkitFName() const
{
	return FName("SPToggleGraphEditor");
}

FText FSPToggleGraphEditor::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "SP Toggle Graph");
}

FString FSPToggleGraphEditor::GetWorldCentricTabPrefix() const
{
	return TEXT("SPToggleGraph");
}

FLinearColor FSPToggleGraphEditor::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.9f, 0.6f, 0.2f, 0.5f);
}

TSharedRef<SDockTab> FSPToggleGraphEditor::SpawnGraphTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("GraphTabLabel", "Graph"))
		[
			GraphEditor.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSPToggleGraphEditor::SpawnDetailsTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "Details"))
		[
			DetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSPToggleGraphEditor::SpawnResultTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("ResultTabLabel", "Result"))
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			.Padding(8)
			[
				SAssignNew(ResultText, STextBlock)
				.AutoWrapText(true)
				.Text(LOCTEXT("ResultHint", "Draw the tree, then press Compile to generate the Animation Blueprint nodes."))
			]
		];
}

void FSPToggleGraphEditor::BindGraphCommands()
{
	if (GraphEditorCommands.IsValid())
	{
		return;
	}
	GraphEditorCommands = MakeShared<FUICommandList>();
	GraphEditorCommands->MapAction(FGenericCommands::Get().SelectAll,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::SelectAllNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanSelectAllNodes));
	GraphEditorCommands->MapAction(FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::DeleteSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanDeleteNodes));
	GraphEditorCommands->MapAction(FGenericCommands::Get().Copy,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CopySelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanCopyNodes));
	GraphEditorCommands->MapAction(FGenericCommands::Get().Cut,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CutSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanCutNodes));
	GraphEditorCommands->MapAction(FGenericCommands::Get().Paste,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::PasteNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanPasteNodes));
	GraphEditorCommands->MapAction(FGenericCommands::Get().Duplicate,
		FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::DuplicateNodes),
		FCanExecuteAction::CreateSP(this, &FSPToggleGraphEditor::CanDuplicateNodes));
}

void FSPToggleGraphEditor::ExtendToolbar()
{
	TSharedPtr<FExtender> Extender = MakeShared<FExtender>();
	Extender->AddToolBarExtension(
		"Asset",
		EExtensionHook::After,
		GetToolkitCommands(),
		FToolBarExtensionDelegate::CreateLambda([this](FToolBarBuilder& Builder)
		{
			Builder.BeginSection("SPToggleGraph");
			Builder.AddToolBarButton(
				FUIAction(FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::Compile)),
				NAME_None,
				LOCTEXT("CompileButton", "Compile"),
				LOCTEXT("CompileTooltip", "Convert the tree into Animation Blueprint nodes (replaces the previous tree of the same name)."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"));
			Builder.AddToolBarButton(
				FUIAction(FExecuteAction::CreateSP(this, &FSPToggleGraphEditor::RefreshPartSlots)),
				NAME_None,
				LOCTEXT("RefreshButton", "Refresh"),
				LOCTEXT("RefreshTooltip", "Look every Part's slot names up on the preview mesh and move Material IDs that are out of date (after slots were added or removed) back onto their slots. Parts made before slot names were recorded are bound to the slots their IDs point at now. Lists every change in the Result tab; undo restores the old IDs."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"));
			Builder.EndSection();
		}));
	AddToolbarExtender(Extender);
}

void FSPToggleGraphEditor::OnSelectedNodesChanged(const TSet<UObject*>& Selection)
{
	if (!DetailsView.IsValid())
	{
		return;
	}
	TArray<UObject*> Objects;
	for (UObject* Object : Selection)
	{
		if (Object)
		{
			Objects.Add(Object);
		}
	}
	if (Objects.IsEmpty())
	{
		DetailsView->SetObject(Asset);
	}
	else
	{
		DetailsView->SetObjects(Objects);
	}
}

void FSPToggleGraphEditor::OnNodeDoubleClicked(UEdGraphNode* Node)
{
	if (GraphEditor.IsValid() && Node)
	{
		GraphEditor->JumpToNode(Node, false, true);
	}
}

void FSPToggleGraphEditor::SetResultText(const FString& Text, const bool bError)
{
	if (ResultText.IsValid())
	{
		ResultText->SetText(FText::FromString(Text));
		ResultText->SetColorAndOpacity(bError ? FSlateColor(FLinearColor(1.0f, 0.3f, 0.25f)) : FSlateColor::UseForeground());
	}
}

void FSPToggleGraphEditor::Compile()
{
	if (!Asset)
	{
		return;
	}
	const FSPNestedToggleGeneratorResult Result = FSPToggleGraphCompiler::Generate(Asset, Asset->bSaveBlueprintsAfterCompile);
	// Node ids are readable but the editor can also select the nodes behind the first error.
	if (!Result.bSuccess)
	{
		SelectIssueNodes(Result.Errors);
	}
	SetResultText(Result.ToDisplayString(), !Result.bSuccess);
	Notify(Result.bSuccess
		? LOCTEXT("CompileSucceeded", "SP toggle tree generated.")
		: LOCTEXT("CompileFailed", "SP toggle tree compile failed. See the result tab."), Result.bSuccess);
}

void FSPToggleGraphEditor::RefreshPartSlots()
{
	if (!Asset)
	{
		return;
	}
	const FSPPartSlotReport Report = FSPToggleGraphCompiler::RefreshPartSlots(Asset);
	if (!Report.Errors.IsEmpty())
	{
		SelectIssueNodes(Report.Errors);
	}
	SetResultText(Report.ToDisplayString(), !Report.Errors.IsEmpty());
	Notify(!Report.Errors.IsEmpty()
		? LOCTEXT("RefreshProblems", "Some Part slots could not be found. See the result tab.")
		: Report.ChangedParts > 0
			? FText::Format(LOCTEXT("RefreshChanged", "Refresh updated {0} part(s). See the result tab."), Report.ChangedParts)
			: LOCTEXT("RefreshUnchanged", "Every Part's Material IDs are up to date."),
		Report.Errors.IsEmpty());
}

void FSPToggleGraphEditor::SelectIssueNodes(const TArray<FSPNestedToggleIssue>& Issues)
{
	if (!GraphEditor.IsValid())
	{
		return;
	}
	GraphEditor->ClearSelectionSet();
	UEdGraphNode* FirstNode = nullptr;
	for (const FSPNestedToggleIssue& Issue : Issues)
	{
		for (const FString& NodeId : Issue.NodeIds)
		{
			if (UEdGraphNode* Node = FSPToggleGraphCompiler::FindNodeById(Asset, NodeId))
			{
				GraphEditor->SetNodeSelection(Node, true);
				FirstNode = FirstNode ? FirstNode : Node;
			}
		}
	}
	if (FirstNode)
	{
		GraphEditor->JumpToNode(FirstNode, false, false);
	}
}

void FSPToggleGraphEditor::Notify(const FText& Message, const bool bSuccess)
{
	FNotificationInfo Info(Message);
	Info.ExpireDuration = bSuccess ? 4.0f : 8.0f;
	if (const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info))
	{
		Notification->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}
}

FGraphPanelSelectionSet FSPToggleGraphEditor::GetSelectedNodes() const
{
	return GraphEditor.IsValid() ? GraphEditor->GetSelectedNodes() : FGraphPanelSelectionSet();
}

void FSPToggleGraphEditor::SelectAllNodes()
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->SelectAllNodes();
	}
}

void FSPToggleGraphEditor::DeleteNodesFromGraph(UEdGraph* Graph, const FGraphPanelSelectionSet& Nodes)
{
	if (!Graph)
	{
		return;
	}
	const FScopedTransaction Transaction(FGenericCommands::Get().Delete->GetDescription());
	Graph->Modify();
	for (UObject* Object : Nodes)
	{
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(Object); Node && Node->GetGraph() == Graph && Node->CanUserDeleteNode())
		{
			Node->Modify();
			Node->DestroyNode();
		}
	}
}

void FSPToggleGraphEditor::DeleteSelectedNodes()
{
	if (!GraphEditor.IsValid())
	{
		return;
	}
	const FGraphPanelSelectionSet SelectedNodes = GraphEditor->GetSelectedNodes();
	GraphEditor->ClearSelectionSet();
	DeleteNodesFromGraph(GraphEditor->GetCurrentGraph(), SelectedNodes);
}

bool FSPToggleGraphEditor::CanDeleteNodes() const
{
	for (UObject* Object : GetSelectedNodes())
	{
		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Object); Node && Node->CanUserDeleteNode())
		{
			return true;
		}
	}
	return false;
}

FString FSPToggleGraphEditor::ExportNodesToText(const FGraphPanelSelectionSet& Nodes)
{
	FGraphPanelSelectionSet Exported;
	for (UObject* Object : Nodes)
	{
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(Object); Node && Node->CanDuplicateNode())
		{
			Node->PrepareForCopying();
			Exported.Add(Node);
		}
	}
	FString ExportedText;
	FEdGraphUtilities::ExportNodesToText(Exported, ExportedText);
	return ExportedText;
}

void FSPToggleGraphEditor::CopySelectedNodes()
{
	FPlatformApplicationMisc::ClipboardCopy(*ExportNodesToText(GetSelectedNodes()));
}

bool FSPToggleGraphEditor::CanCopyNodes() const
{
	for (UObject* Object : GetSelectedNodes())
	{
		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Object); Node && Node->CanDuplicateNode())
		{
			return true;
		}
	}
	return false;
}

void FSPToggleGraphEditor::CutSelectedNodes()
{
	CopySelectedNodes();
	DeleteSelectedNodes();
}

bool FSPToggleGraphEditor::CanCutNodes() const
{
	return CanCopyNodes() && CanDeleteNodes();
}

TArray<UEdGraphNode*> FSPToggleGraphEditor::PasteNodesFromText(UEdGraph* Graph, const FString& Text, const FVector2D& Location)
{
	TArray<UEdGraphNode*> Result;
	if (!Graph || !FEdGraphUtilities::CanImportNodesFromText(Graph, Text))
	{
		return Result;
	}
	const FScopedTransaction Transaction(FGenericCommands::Get().Paste->GetDescription());
	Graph->Modify();
	TSet<UEdGraphNode*> PastedNodes;
	FEdGraphUtilities::ImportNodesFromText(Graph, Text, PastedNodes);

	FVector2D Average(0.0f, 0.0f);
	for (const UEdGraphNode* Node : PastedNodes)
	{
		Average.X += Node->NodePosX;
		Average.Y += Node->NodePosY;
	}
	if (!PastedNodes.IsEmpty())
	{
		Average /= static_cast<float>(PastedNodes.Num());
	}
	for (UEdGraphNode* Node : PastedNodes)
	{
		Node->NodePosX = FMath::RoundToInt(Node->NodePosX - Average.X + Location.X);
		Node->NodePosY = FMath::RoundToInt(Node->NodePosY - Average.Y + Location.Y);
		Node->SnapToGrid(16);
		Node->CreateNewGuid();
	}
	// Links to nodes outside the clipboard are only cleared at the very end of the import, so
	// rebuild the pins once more from the links that survived, then keep exactly one empty input.
	for (UEdGraphNode* Node : PastedNodes)
	{
		if (USPToggleGraphNode* ToggleNode = Cast<USPToggleGraphNode>(Node))
		{
			ToggleNode->ReconstructNode();
		}
	}
	for (UEdGraphNode* Node : PastedNodes)
	{
		if (USPToggleGraphNode* ToggleNode = Cast<USPToggleGraphNode>(Node))
		{
			ToggleNode->NormalizeDynamicInputs(true);
		}
	}
	Graph->NotifyGraphChanged();
	Graph->MarkPackageDirty();
	Result = PastedNodes.Array();
	return Result;
}

void FSPToggleGraphEditor::PasteNodes()
{
	if (!GraphEditor.IsValid())
	{
		return;
	}
	FString TextToImport;
	FPlatformApplicationMisc::ClipboardPaste(TextToImport);
	GraphEditor->ClearSelectionSet();
	for (UEdGraphNode* Node : PasteNodesFromText(GraphEditor->GetCurrentGraph(), TextToImport, GraphEditor->GetPasteLocation()))
	{
		GraphEditor->SetNodeSelection(Node, true);
	}
	GraphEditor->NotifyGraphChanged();
}

bool FSPToggleGraphEditor::CanPasteNodes() const
{
	if (!GraphEditor.IsValid())
	{
		return false;
	}
	FString ClipboardContent;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);
	return FEdGraphUtilities::CanImportNodesFromText(GraphEditor->GetCurrentGraph(), ClipboardContent);
}

void FSPToggleGraphEditor::DuplicateNodes()
{
	CopySelectedNodes();
	PasteNodes();
}

bool FSPToggleGraphEditor::CanDuplicateNodes() const
{
	return CanCopyNodes();
}

#undef LOCTEXT_NAMESPACE
