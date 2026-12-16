#pragma once

#include "CoreMinimal.h"

class UEdGraph;
class UEdGraphNode;
class UEdGraphNode_Comment;
class UEdGraphPin;
class UK2Node_CallFunction;
class UK2Node_CommutativeAssociativeBinaryOperator;
class UK2Node_ExecutionSequence;
class UK2Node_IfThenElse;
class UK2Node_VariableGet;
class UK2Node_VariableSet;
class UK2Node_CustomEvent;
struct FSPBlueprintToggleGeneratorResult;

// Shared K2 node creation, layout and pin wiring for the editor generators.
namespace SPToggleGenerator
{
	UK2Node_CustomEvent* SpawnCustomEvent(UEdGraph* Graph, FName EventName, FVector2D Position);
	UK2Node_VariableSet* SpawnVariableSet(UEdGraph* Graph, FName VariableName, UClass* SourceClass, FVector2D Position);
	UEdGraphPin* FindAvailableThenPin(UK2Node_ExecutionSequence* Sequence);
	bool Connect(UEdGraphPin* A, UEdGraphPin* B, FSPBlueprintToggleGeneratorResult& Result, const FString& Label);
	void RestorePanelTreeRows(UEdGraph* Graph, const TMap<FName, UEdGraphPin*>& KeyHandlerInputs,
		const FString& PreviousMetadata, const FString& Metadata, FSPBlueprintToggleGeneratorResult& Result);
	int32 FindNextLayoutBaseY(UEdGraph* Graph, TConstArrayView<UEdGraphNode*> Exclude = {});
	UEdGraphNode_Comment* SpawnCommentBox(
		UEdGraph* Graph,
		const FString& Label,
		const FVector2D Position,
		const FVector2D Size,
		const FLinearColor Color);
	void AddNodesToComment(UEdGraphNode_Comment* Comment, const TArray<UEdGraphNode*>& Nodes);
	void SetDefaultValue(UEdGraphPin* Pin, const FString& Value);
	UK2Node_CallFunction* SpawnCall(UEdGraph* Graph, UClass* OwnerClass, const FName FunctionName, const FVector2D Position, FSPBlueprintToggleGeneratorResult& Result);
	UK2Node_VariableGet* SpawnVariableGet(UEdGraph* Graph, const FName VariableName, UClass* SourceClass, const FVector2D Position);
	UK2Node_IfThenElse* SpawnBranch(UEdGraph* Graph, const FVector2D Position);
	UK2Node_ExecutionSequence* SpawnSequence(UEdGraph* Graph, const FVector2D Position, const int32 ThenCount);
	UEdGraphPin* GetEventExecutionEntry(UEdGraph* Graph, const FName EventName, const FVector2D EventPosition, FSPBlueprintToggleGeneratorResult& Result);
	UK2Node_CommutativeAssociativeBinaryOperator* SpawnBooleanOperator(UEdGraph* Graph, const FName FunctionName, const FVector2D Position, const int32 InputCount, FSPBlueprintToggleGeneratorResult& Result);
	UEdGraphPin* FindSelfPin(UEdGraphNode* Node);
}
