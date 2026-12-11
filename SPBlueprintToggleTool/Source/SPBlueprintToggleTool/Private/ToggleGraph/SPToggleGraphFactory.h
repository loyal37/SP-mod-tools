#pragma once

#include "CoreMinimal.h"
#include "AssetDefinitionDefault.h"
#include "Factories/Factory.h"
#include "SPToggleGraphFactory.generated.h"

class UAnimBlueprint;
class USPToggleGraph;

UCLASS()
class USPToggleGraphFactory : public UFactory
{
	GENERATED_BODY()

public:
	USPToggleGraphFactory();

	//~ UFactory
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool CanCreateNew() const override { return true; }
	virtual FText GetDisplayName() const override;

	// Finds the graph asset bound to an Animation Blueprint (TG_<AnimBP> next to it) or creates it.
	static USPToggleGraph* FindOrCreateForAnimBlueprint(UAnimBlueprint* AnimBlueprint, const FString& SaveGameBlueprintPath, const FString& CharacterName, FString& OutError);
};

UCLASS()
class UAssetDefinition_SPToggleGraph : public UAssetDefinitionDefault
{
	GENERATED_BODY()

protected:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};
