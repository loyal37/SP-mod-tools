#pragma once

#include "CoreMinimal.h"

class UAnimBlueprint;
class UBlueprint;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
struct FSPBlueprintToggleGeneratorResult;

// Installed once on the data host. Independent generators subscribe to persistent
// event sequences so rebuilding one tree never disconnects another or the panel.
namespace SPPlotDriver
{
	inline const FName Target(TEXT("SP_PlotTarget"));
	inline const FName Mesh(TEXT("SP_PlotMesh"));
	inline const FName Dirty(TEXT("SP_PlotDirty"));
	inline const FName Slots(TEXT("SP_PlotSlots"));
	inline const FName Effects(TEXT("SP_PlotEffects"));
	inline const FName Input(TEXT("SP_PlotInput"));
	bool Install(UAnimBlueprint* BP, FSPBlueprintToggleGeneratorResult& Result);
	UEdGraphPin* Subscribe(UEdGraph* Graph, FName Event);
	void AddSavePackage(UBlueprint* BP, TArray<UPackage*>& Packages);
}
