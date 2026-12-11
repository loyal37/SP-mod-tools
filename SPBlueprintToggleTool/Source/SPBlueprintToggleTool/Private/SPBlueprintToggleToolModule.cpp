#include "SPBlueprintToggleToolModule.h"

#include "Animation/AnimBlueprint.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphUtilities.h"
#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "K2Node_CallFunction.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "SPCharacterPaths.h"
#include "PropertyEditorModule.h"
#include "SSPBlueprintToggleToolPanel.h"
#include "ToggleGraph/SPToggleGraphNodeWidgets.h"
#include "ToggleGraph/SPToggleGraphNodes.h"
#include "ToggleGraph/SPToggleGraphPartDetails.h"
#include "ToolMenus.h"
#include "UObject/Package.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "FSPBlueprintToggleToolModule"

const FName FSPBlueprintToggleToolModule::ToolTabName(TEXT("SPBlueprintToggleTool"));

namespace
{
	static UEdGraphPin* FindPin(UEdGraphNode* Node, const FName PinName)
	{
		if (!Node)
		{
			return nullptr;
		}

		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->PinName == PinName)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	static bool IsSaveSlotFunction(const FName FunctionName)
	{
		return FunctionName == TEXT("DoesSaveGameExist")
			|| FunctionName == TEXT("LoadGameFromSlot")
			|| FunctionName == TEXT("SaveGameToSlot");
	}

	static FString MakeMigratedSlotName(FString CurrentSlotName, const FString& CharacterName)
	{
		CurrentSlotName.TrimStartAndEndInline();
		CurrentSlotName.ReplaceInline(TEXT("\""), TEXT(""));

		if (CurrentSlotName.IsEmpty() || CharacterName.IsEmpty())
		{
			return CurrentSlotName;
		}

		const FString ExpectedSuffix = TEXT(" ") + CharacterName;
		if (CurrentSlotName.EndsWith(ExpectedSuffix, ESearchCase::IgnoreCase) || CurrentSlotName.Contains(TEXT(" ")))
		{
			return CurrentSlotName;
		}

		return CurrentSlotName + ExpectedSuffix;
	}

	static bool MigrateBlueprintSlotNames(UBlueprint* Blueprint, const FString& CharacterName, TArray<FString>& OutChanges)
	{
		if (!Blueprint || CharacterName.IsEmpty())
		{
			return false;
		}

		bool bChanged = false;
		TArray<UEdGraph*> Graphs;
		Blueprint->GetAllGraphs(Graphs);

		for (UEdGraph* Graph : Graphs)
		{
			if (!Graph)
			{
				continue;
			}

			const UEdGraphSchema* Schema = Graph->GetSchema();
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node);
				if (!CallNode || !CallNode->FunctionReference.GetMemberName().IsValid()
					|| !IsSaveSlotFunction(CallNode->FunctionReference.GetMemberName()))
				{
					continue;
				}

				UEdGraphPin* SlotPin = FindPin(CallNode, TEXT("SlotName"));
				if (!SlotPin)
				{
					continue;
				}

				const FString OldSlotName = SlotPin->DefaultValue;
				const FString NewSlotName = MakeMigratedSlotName(OldSlotName, CharacterName);
				if (NewSlotName.IsEmpty() || NewSlotName == OldSlotName)
				{
					continue;
				}

				CallNode->Modify();
				if (Schema)
				{
					Schema->TrySetDefaultValue(*SlotPin, NewSlotName);
				}
				else
				{
					SlotPin->DefaultValue = NewSlotName;
				}
				bChanged = true;
				OutChanges.Add(FString::Printf(
					TEXT("%s :: %s: %s -> %s"),
					*Blueprint->GetPathName(),
					*CallNode->FunctionReference.GetMemberName().ToString(),
					*OldSlotName,
					*NewSlotName));
			}
		}

		return bChanged;
	}
}

void FSPBlueprintToggleToolModule::StartupModule()
{
	// Toggle graph part nodes list the preview mesh material slots in their details panel.
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyModule.RegisterCustomClassLayout(
		USPToggleGraphNode_Part::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FSPToggleGraphPartDetails::MakeInstance));
	// Toggle graph nodes draw their parameters inside the node (LoyalTools style).
	ToggleGraphNodeFactory = MakeShared<FSPToggleGraphNodeFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(ToggleGraphNodeFactory);

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		ToolTabName,
		FOnSpawnTab::CreateRaw(this, &FSPBlueprintToggleToolModule::SpawnPluginTab))
		.SetDisplayName(LOCTEXT("TabTitle", "SP Blueprint Toggle Tool"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);

	OpenWindowConsoleCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("SPBlueprintToggleTool.Open"),
		TEXT("Open the SP Blueprint Toggle Tool window."),
		FConsoleCommandDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::OpenPluginWindow));

	OpenMaterialAnalysisConsoleCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("SPBlueprintToggleTool.OpenMaterialAnalysis"),
		TEXT("Open the SP Blueprint Toggle Tool and run the material slot analysis."),
		FConsoleCommandDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::OpenMaterialAnalysisWindow));

	OpenMaterialSlotMapperConsoleCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("SPBlueprintToggleTool.OpenMaterialSlotMapper"),
		TEXT("Open the SP Blueprint Toggle Tool and the material slot mapper."),
		FConsoleCommandDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::OpenMaterialSlotMapperWindow));

	MigrateSaveSlotNamesConsoleCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("SPBlueprintToggleTool.MigrateSaveSlotNames"),
		TEXT("Append the character name to existing SaveGame SlotName pin defaults under /Game/ArtRes/CharRes/Hero."),
		FConsoleCommandDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::MigrateSaveSlotNames));

	MigrateSaveSlotNamesAndExitConsoleCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("SPBlueprintToggleTool.MigrateSaveSlotNamesAndExit"),
		TEXT("Append character names to character SaveGame SlotName pins, save assets, and exit the editor."),
		FConsoleCommandDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::MigrateSaveSlotNamesAndExit));

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FSPBlueprintToggleToolModule::RegisterMenus));
}

void FSPBlueprintToggleToolModule::ShutdownModule()
{
	if (ToggleGraphNodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(ToggleGraphNodeFactory);
		ToggleGraphNodeFactory.Reset();
	}
	if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		PropertyModule->UnregisterCustomClassLayout(USPToggleGraphNode_Part::StaticClass()->GetFName());
	}

	MigrateSaveSlotNamesAndExitConsoleCommand.Reset();
	MigrateSaveSlotNamesConsoleCommand.Reset();
	OpenMaterialSlotMapperConsoleCommand.Reset();
	OpenMaterialAnalysisConsoleCommand.Reset();
	OpenWindowConsoleCommand.Reset();
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(ToolTabName);
}

void FSPBlueprintToggleToolModule::OpenPluginWindow()
{
	FGlobalTabmanager::Get()->TryInvokeTab(ToolTabName);
}

void FSPBlueprintToggleToolModule::OpenMaterialAnalysisWindow()
{
	OpenPluginWindow();
	if (TSharedPtr<SSPBlueprintToggleToolPanel> Panel = ActivePanel.Pin())
	{
		Panel->OpenMaterialAnalysisFromCommand();
	}
}

void FSPBlueprintToggleToolModule::OpenMaterialSlotMapperWindow()
{
	OpenPluginWindow();
	if (TSharedPtr<SSPBlueprintToggleToolPanel> Panel = ActivePanel.Pin())
	{
		Panel->OpenMaterialSlotMapperFromCommand();
	}
}

void FSPBlueprintToggleToolModule::MigrateSaveSlotNames()
{
	UE_LOG(LogTemp, Display, TEXT("SPBlueprintToggleTool.MigrateSaveSlotNames started."));

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	TArray<FString> CharacterFolders;
	AssetRegistry.GetSubPaths(FString(SPCharacterPaths::HeroRoot), CharacterFolders, false);

	TArray<UPackage*> PackagesToSave;
	TArray<FString> Changes;
	for (const FString& CharacterFolder : CharacterFolders)
	{
		const FString CharacterName = SPCharacterPaths::GetCharacterName(CharacterFolder);
		if (CharacterName.IsEmpty())
		{
			continue;
		}

		UE_LOG(LogTemp, Display, TEXT("Scanning %s for AnimBP SlotName migration (%s)."), *CharacterFolder, *CharacterName);
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPath(FName(*CharacterFolder), Assets, true);
		for (const FAssetData& AssetData : Assets)
		{
			if (AssetData.AssetClassPath != UAnimBlueprint::StaticClass()->GetClassPathName())
			{
				continue;
			}

			UE_LOG(LogTemp, Display, TEXT("Migrating SaveGame SlotName pins for %s (%s)."), *AssetData.GetObjectPathString(), *CharacterName);
			UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(AssetData.GetAsset());
			if (!AnimBlueprint)
			{
				UE_LOG(LogTemp, Warning, TEXT("Could not load Anim Blueprint: %s"), *AssetData.GetObjectPathString());
				continue;
			}

			TArray<FString> BlueprintChanges;
			if (!MigrateBlueprintSlotNames(AnimBlueprint, CharacterName, BlueprintChanges))
			{
				UE_LOG(LogTemp, Display, TEXT("No SlotName changes needed for %s."), *AnimBlueprint->GetPathName());
				continue;
			}

			FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBlueprint);
			UE_LOG(LogTemp, Display, TEXT("Compiling %s after SlotName migration."), *AnimBlueprint->GetPathName());
			FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
			PackagesToSave.AddUnique(AnimBlueprint->GetOutermost());
			Changes.Append(BlueprintChanges);
		}
	}

	if (PackagesToSave.Num() > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("Saving %d migrated AnimBP package(s)."), PackagesToSave.Num());
		UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, true);
	}

	UE_LOG(LogTemp, Display, TEXT("SPBlueprintToggleTool.MigrateSaveSlotNames changed %d SlotName pins in %d packages."), Changes.Num(), PackagesToSave.Num());
	for (const FString& Change : Changes)
	{
		UE_LOG(LogTemp, Display, TEXT("%s"), *Change);
	}
}

void FSPBlueprintToggleToolModule::MigrateSaveSlotNamesAndExit()
{
	MigrateSaveSlotNames();
	FPlatformMisc::RequestExit(false);
}

TSharedRef<SDockTab> FSPBlueprintToggleToolModule::SpawnPluginTab(const FSpawnTabArgs& SpawnTabArgs)
{
	TSharedPtr<SSPBlueprintToggleToolPanel> Panel;
	TSharedRef<SDockTab> Tab = SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SAssignNew(Panel, SSPBlueprintToggleToolPanel)
		];
	ActivePanel = Panel;
	return Tab;
}

void FSPBlueprintToggleToolModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
	FToolMenuSection& Section = Menu->FindOrAddSection("SPTools");
	Section.AddMenuEntry(
		"OpenSPBlueprintToggleTool",
		LOCTEXT("MenuEntryTitle", "SP Blueprint Toggle Tool"),
		LOCTEXT("MenuEntryTooltip", "Open the SP material and texture toggle blueprint generator."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FSPBlueprintToggleToolModule::OpenPluginWindow)));
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSPBlueprintToggleToolModule, SPBlueprintToggleTool)
