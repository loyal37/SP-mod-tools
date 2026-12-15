#pragma once

#include "CoreMinimal.h"

class UEdGraph;

namespace SPSlotVisibilitySource
{
	struct FTerm
	{
		FName Variable;
		int32 Option = 0;

		bool operator==(const FTerm& Other) const { return Variable == Other.Variable && Option == Other.Option; }
	};

	// Scan the graph once. Missing IDs have no source. Empty conditions mean a
	// part connected directly to Generate. All terms of a condition must hold.
	bool Collect(UEdGraph* Graph, const TSet<int32>& MaterialIDs, TMap<int32, TArray<FTerm>>& OutConditions, FString& Error);
}
