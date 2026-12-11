#pragma once

#include "SPBlueprintToggleGenerator.h"

namespace SPMaterialVisibilityInput
{
	// Semicolon input cycles only the specified groups; legacy input also hides all.
	bool IsGroupCycle(const FString& RawText);
	bool Parse(const FString& RawText, TArray<FSPMaterialVisibilityGroup>& OutGroups, FString& OutError);
}
