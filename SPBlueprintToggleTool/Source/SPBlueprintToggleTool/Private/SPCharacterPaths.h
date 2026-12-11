#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;

namespace SPCharacterPaths
{
	inline constexpr TCHAR HeroRoot[] = TEXT("/Game/ArtRes/CharRes/Hero");

	USkeletalMesh* FindSkeletalMesh(const FString& CharacterFolder, FString& OutError);
	FString GetCharacterName(const FString& CharacterFolder);
	FString MakeCharacterScopedSlotName(const FString& VariableName, const FString& CharacterFolder);
}
