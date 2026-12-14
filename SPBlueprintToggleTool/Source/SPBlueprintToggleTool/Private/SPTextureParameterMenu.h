#pragma once

#include "CoreMinimal.h"

class SWidget;

// Suggestions only. The compiler still validates the name against the target materials.
namespace SPTextureParameterMenu
{
	const TArray<FString>& Presets();
	TArray<FName> OtherShared(const TArray<FName>& Shared);
	TSharedRef<SWidget> Make(const TArray<FName>& Shared, const FString& Selected, TFunction<void(const FString&)> OnPicked);
}
