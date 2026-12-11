#include "SPToggleGraphFactory.h"

#include "Animation/AnimBlueprint.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "SPToggleGraph.h"
#include "SPToggleGraphEditor.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "SPToggleGraphFactory"

USPToggleGraphFactory::USPToggleGraphFactory()
{
	SupportedClass = USPToggleGraph::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* USPToggleGraphFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	USPToggleGraph* Asset = NewObject<USPToggleGraph>(InParent, Class, Name, Flags | RF_Transactional);
	Asset->EnsureGraph();
	return Asset;
}

FText USPToggleGraphFactory::GetDisplayName() const
{
	return LOCTEXT("FactoryName", "SP Toggle Graph");
}

USPToggleGraph* USPToggleGraphFactory::FindOrCreateForAnimBlueprint(UAnimBlueprint* AnimBlueprint, const FString& SaveGameBlueprintPath, const FString& CharacterName, FString& OutError)
{
	if (!AnimBlueprint)
	{
		OutError = TEXT("Choose an Animation Blueprint first.");
		return nullptr;
	}
	const FString PackagePath = FPackageName::GetLongPackagePath(AnimBlueprint->GetOutermost()->GetName());
	const FString AssetName = TEXT("TG_") + AnimBlueprint->GetName();
	const FString ObjectPath = PackagePath / AssetName + TEXT(".") + AssetName;
	if (USPToggleGraph* Existing = LoadObject<USPToggleGraph>(nullptr, *ObjectPath))
	{
		Existing->EnsureGraph();
		return Existing;
	}

	FAssetToolsModule& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	USPToggleGraph* Asset = Cast<USPToggleGraph>(AssetTools.Get().CreateAsset(AssetName, PackagePath, USPToggleGraph::StaticClass(), NewObject<USPToggleGraphFactory>()));
	if (!Asset)
	{
		OutError = FString::Printf(TEXT("Could not create %s."), *ObjectPath);
		return nullptr;
	}
	Asset->AnimBlueprint = AnimBlueprint;
	if (!SaveGameBlueprintPath.TrimStartAndEnd().IsEmpty())
	{
		Asset->SaveGameBlueprint = TSoftObjectPtr<UBlueprint>(FSoftObjectPath(SaveGameBlueprintPath.TrimStartAndEnd()));
	}
	Asset->CharacterName = CharacterName.TrimStartAndEnd();
	Asset->TreeName = Asset->CharacterName.IsEmpty() ? AssetName : Asset->CharacterName;
	Asset->EnsureGraph();
	Asset->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Asset);
	TArray<UPackage*> Packages = { Asset->GetOutermost() };
	UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
	return Asset;
}

FText UAssetDefinition_SPToggleGraph::GetAssetDisplayName() const
{
	return LOCTEXT("AssetName", "SP Toggle Graph");
}

FLinearColor UAssetDefinition_SPToggleGraph::GetAssetColor() const
{
	return FLinearColor(0.95f, 0.55f, 0.15f);
}

TSoftClassPtr<UObject> UAssetDefinition_SPToggleGraph::GetAssetClass() const
{
	return USPToggleGraph::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_SPToggleGraph::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { FAssetCategoryPath(LOCTEXT("Category", "SP")) };
	return Categories;
}

EAssetCommandResult UAssetDefinition_SPToggleGraph::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	for (USPToggleGraph* Asset : OpenArgs.LoadObjects<USPToggleGraph>())
	{
		TSharedRef<FSPToggleGraphEditor> Editor = MakeShared<FSPToggleGraphEditor>();
		Editor->InitEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Asset);
	}
	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
