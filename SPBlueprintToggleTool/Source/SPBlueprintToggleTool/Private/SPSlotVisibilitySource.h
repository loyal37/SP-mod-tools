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

	// Read the existing toggle without changing its pins. All terms must hold.
	// Success with no terms denotes a tree part attached directly to Generate.
	bool Resolve(UEdGraph* Graph, int32 MaterialID, TArray<FTerm>& OutTerms, FString& Error);
}
