#include "SPSlotVisibilitySource.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_Variable.h"

namespace SPSlotVisibilitySource
{
	static const UEdGraphPin* Source(const UEdGraphPin* Pin)
	{
		return Pin && Pin->LinkedTo.Num() == 1 ? Pin->LinkedTo[0] : nullptr;
	}

	template <typename T>
	static const T* SourceNode(const UEdGraphPin* Pin)
	{
		const UEdGraphPin* Link = Source(Pin);
		return Link ? Cast<T>(Link->GetOwningNode()) : nullptr;
	}

	// Classic Selection comes from a variable setter's Output_Get. The tree
	// tests the same member via a getter. Never follow the SaveGame object.
	static FName StateVariable(const UEdGraphPin* Pin)
	{
		const UK2Node_Variable* State = SourceNode<UK2Node_Variable>(Pin);
		return State && State->VariableReference.IsSelfContext() ? State->GetVarName() : NAME_None;
	}

	static bool ReadEqual(const UEdGraphPin* Input, TArray<FTerm>& Terms)
	{
		const UK2Node_CallFunction* Equal = SourceNode<UK2Node_CallFunction>(Input);
		if (!Equal || Equal->FunctionReference.GetMemberName() != TEXT("EqualEqual_IntInt"))
		{
			return false;
		}
		const FName Variable = StateVariable(Equal->FindPin(TEXT("A")));
		const UEdGraphPin* Option = Equal->FindPin(TEXT("B"));
		int32 Index = INDEX_NONE;
		if (Variable.IsNone() || !Option || !Option->LinkedTo.IsEmpty() || !LexTryParseString(Index, *Option->DefaultValue) || Index < 0)
		{
			return false;
		}
		Terms.Add({ Variable, Index });
		return true;
	}

	// BuildNestedApplyEvent emits constant true, a single comparison or
	// a flat BooleanAND with one comparison per path step.
	static bool ReadTree(const UEdGraphPin* Show, TArray<FTerm>& Terms)
	{
		if (Show->LinkedTo.IsEmpty())
		{
			return Show->DefaultValue.ToBool();
		}
		const UK2Node_CallFunction* Expr = SourceNode<UK2Node_CallFunction>(Show);
		if (!Expr || Expr->FunctionReference.GetMemberName() != TEXT("BooleanAND"))
		{
			return ReadEqual(Show, Terms);
		}
		for (const UEdGraphPin* Pin : Expr->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Boolean && !ReadEqual(Pin, Terms))
			{
				return false;
			}
		}
		return Terms.Num() >= 2;
	}

	// Comment membership is lost on reload. Use the SP variable labels and
	// reachability from the tree's Apply event, independent of node positions.
	static void FindSources(UEdGraph* Graph, TSet<FName>& Classic, TSet<const UEdGraphNode*>& Tree)
	{
		TArray<const UEdGraphNode*> Pending;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
			{
				FString Label = Comment->NodeComment;
				if (Label.RemoveFromStart(TEXT("SP Init - ")) || Label.RemoveFromStart(TEXT("SP Update - ")))
				{
					Classic.Add(FName(*Label));
				}
			}
			else if (const UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
				Event && Event->CustomFunctionName.ToString().StartsWith(TEXT("SPN_Apply_")))
			{
				Pending.Add(Event);
			}
		}
		while (!Pending.IsEmpty())
		{
			const UEdGraphNode* Node = Pending.Pop(EAllowShrinking::No);
			if (!Node || Tree.Contains(Node))
			{
				continue;
			}
			Tree.Add(Node);
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
				{
					for (const UEdGraphPin* Link : Pin->LinkedTo)
					{
						if (Link)
						{
							Pending.Add(Link->GetOwningNode());
						}
					}
				}
			}
		}
	}

	bool Resolve(UEdGraph* Graph, int32 MaterialID, TArray<FTerm>& OutTerms, FString& Error)
	{
		OutTerms.Reset();
		Error.Reset();
		if (!Graph || MaterialID < 0)
		{
			Error = TEXT("Follow toggle requires an Event Graph and a valid material ID.");
			return false;
		}

		TSet<FName> Classic;
		TSet<const UEdGraphNode*> Tree;
		FindSources(Graph, Classic, Tree);
		const FString ID = FString::FromInt(MaterialID);
		TOptional<TArray<FTerm>> Match;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			if (!Call || Call->FunctionReference.GetMemberName() != TEXT("ShowMaterialSection"))
			{
				continue;
			}
			const UEdGraphPin* Slot = Call->FindPin(TEXT("MaterialID"));
			const UEdGraphPin* Show = Call->FindPin(TEXT("bShow"));
			if (!Slot || !Slot->LinkedTo.IsEmpty() || Slot->DefaultValue != ID || !Show)
			{
				continue;
			}
			const UK2Node_CallFunction* Owner = SourceNode<UK2Node_CallFunction>(Call->FindPin(UEdGraphSchema_K2::PN_Self));
			if (!Owner || Owner->FunctionReference.GetMemberName() != TEXT("GetOwningComponent"))
			{
				continue;
			}

			TArray<FTerm> Terms;
			if (Tree.Contains(Call))
			{
				if (!ReadTree(Show, Terms))
				{
					Error = FString::Printf(TEXT("Cannot read the toggle tree condition for slot %d. Compile the tree again."), MaterialID);
					return false;
				}
			}
			else
			{
				// Each classic slot is shown in exactly one switch case.
				const UK2Node_ExecutionSequence* Sequence = SourceNode<UK2Node_ExecutionSequence>(Call->FindPin(UEdGraphSchema_K2::PN_Execute));
				const UEdGraphPin* Case = Sequence ? Source(Sequence->FindPin(UEdGraphSchema_K2::PN_Execute)) : nullptr;
				const UK2Node_SwitchInteger* Switch = Case ? Cast<UK2Node_SwitchInteger>(Case->GetOwningNode()) : nullptr;
				const FName Variable = Switch ? StateVariable(Switch->FindPin(TEXT("Selection"))) : NAME_None;
				if (Variable.IsNone() || !Classic.Contains(Variable) || !Show->LinkedTo.IsEmpty() || !Show->DefaultValue.ToBool())
				{
					continue;
				}
				int32 Option = INDEX_NONE;
				if (!LexTryParseString(Option, *Case->PinName.ToString()) || Option < 0)
				{
					Error = FString::Printf(TEXT("Invalid toggle case for slot %d."), MaterialID);
					return false;
				}
				Terms.Add({ Variable, Option });
			}

			// The initialize and key handlers normally emit identical cases.
			if (Match.IsSet() && Match.GetValue() != Terms)
			{
				Error = FString::Printf(TEXT("Slot %d has conflicting visibility toggles. Assign it to one switch or tree part."), MaterialID);
				return false;
			}
			Match = MoveTemp(Terms);
		}
		if (!Match.IsSet())
		{
			Error = FString::Printf(TEXT("Slot %d has no SP visibility toggle. Generate a visibility switch or compile a toggle tree part first."), MaterialID);
			return false;
		}
		OutTerms = MoveTemp(Match.GetValue());
		return true;
	}
}
