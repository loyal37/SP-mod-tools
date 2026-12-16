#pragma once

#include "CoreMinimal.h"

class UAnimBlueprint;
class UBlueprint;
class UEdGraphPin;
class UEdGraphNode;
struct FSPBlueprintToggleGeneratorResult;

namespace SPPlotClock
{
	// Each owning Animation Blueprint uses one component class. The controller owns
	// its lifetime, and only the elected instance receives its frame notifications.
	bool Attach(UAnimBlueprint* BP, UEdGraphPin* Exec, UEdGraphPin* Controller,
		TArray<UEdGraphNode*>& Nodes, FVector2D Pos, FSPBlueprintToggleGeneratorResult& Result);
	UBlueprint* Find(UAnimBlueprint* BP);
}
