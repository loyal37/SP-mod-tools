#pragma once

#include "CoreMinimal.h"

class UAnimBlueprint;
class USkeletalMesh;

enum class ESPSlotVisibilityMode : uint8
{
	Game,
	AlwaysShow,
	AlwaysHide,
	FollowToggle
};

struct FSPSlotVisibilityRule
{
	FName SlotName;
	int32 MaterialID = INDEX_NONE;
	ESPSlotVisibilityMode Mode = ESPSlotVisibilityMode::Game;
};

// Editor only. Generated graphs use stock Engine calls on their owning mesh.
class FSPSlotVisibility
{
public:
	static USkeletalMesh* PreviewMesh(UAnimBlueprint* Blueprint);
	static bool Read(UAnimBlueprint* Blueprint, TArray<FSPSlotVisibilityRule>& OutRules, FString& Error,
		bool* bOutEnableFormation = nullptr);
	static bool Apply(UAnimBlueprint* Blueprint, const TArray<FSPSlotVisibilityRule>& Rules, FString& Error,
		bool bEnableFormation = false);

	// Called inside an existing generator transaction, before its final compile.
	static bool RefreshBindings(UAnimBlueprint* Blueprint, FString& Error);
};
