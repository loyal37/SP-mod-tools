#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"
#include "Templates/SubclassOf.h"
#include "SPToggleGraphSchema.generated.h"

class USPToggleGraphNode;

// Right-click action that places one toggle graph node.
USTRUCT()
struct FSPToggleGraphSchemaAction_NewNode : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<USPToggleGraphNode> NodeClass;

	FSPToggleGraphSchemaAction_NewNode() : FEdGraphSchemaAction() {}
	FSPToggleGraphSchemaAction_NewNode(TSubclassOf<USPToggleGraphNode> InNodeClass, FText InMenuDesc, FText InToolTip)
		: FEdGraphSchemaAction(FText(), MoveTemp(InMenuDesc), MoveTemp(InToolTip), 0)
		, NodeClass(InNodeClass)
	{}

	virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2D Location, bool bSelectNewNode = true) override;

	// Shared by the action, the editor and tests.
	static USPToggleGraphNode* SpawnNode(UEdGraph* ParentGraph, TSubclassOf<USPToggleGraphNode> InNodeClass, const FVector2D& Location, UEdGraphPin* FromPin = nullptr, bool bSelectNewNode = true);
};

// Right-click action on empty graph space: collapse or expand every part and switch.
USTRUCT()
struct FSPToggleGraphSchemaAction_SetCollapsed : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	UPROPERTY()
	bool bCollapse = true;

	FSPToggleGraphSchemaAction_SetCollapsed() : FEdGraphSchemaAction() {}
	FSPToggleGraphSchemaAction_SetCollapsed(const bool bInCollapse, FText InCategory, FText InMenuDesc, FText InToolTip)
		: FEdGraphSchemaAction(MoveTemp(InCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), 0)
		, bCollapse(bInCollapse)
	{}

	virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2D Location, bool bSelectNewNode = true) override;
};

UCLASS()
class USPToggleGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	//~ UEdGraphSchema
	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	// A part keeps its Target / Slots links when its visibility link moves to another input.
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual void CreateDefaultNodesForGraph(UEdGraph& Graph) const override;
	virtual bool ShouldHidePinDefaultValue(UEdGraphPin* Pin) const override { return true; }

	// True when following output links from Start reaches Target (used to refuse cycles).
	static bool ReachesDownstream(const UEdGraphNode* Start, const UEdGraphNode* Target);
	// Target inputs of Texture Switches and Slots inputs of Material Switches: they take parts only.
	static bool IsEffectInput(const UEdGraphPin* Pin);
};
