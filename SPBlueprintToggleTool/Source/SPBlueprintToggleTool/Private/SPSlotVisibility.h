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
	// Re-evaluate this slot when a visibility switch is added or removed.
	bool bFromShowAll = false;
};

// Editor only. Generated graphs use stock Engine calls on their owning mesh.
class FSPSlotVisibility
{
public:
	static USkeletalMesh* PreviewMesh(UAnimBlueprint* Blueprint);
	static bool Read(UAnimBlueprint* Blueprint, TArray<FSPSlotVisibilityRule>& OutRules, FString& Error);
	static bool BuildShowAllRules(UAnimBlueprint* Blueprint, TArray<FSPSlotVisibilityRule>& OutRules, FString& Error);
	static bool Apply(UAnimBlueprint* Blueprint, const TArray<FSPSlotVisibilityRule>& Rules, FString& Error);

	// Called inside an existing generator transaction, before its final compile.
	// Only pass slots with a visibility condition in the tree being compiled.
	static bool RefreshBindings(UAnimBlueprint* Blueprint, FString& Error, const TSet<int32>& TreeVisibilitySlots = {});
};
