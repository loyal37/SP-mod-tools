#include "SPSlotVisibility.h"

#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "SPSlotVisibilitySource.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/Skeleton.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_VariableGet.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ScopedTransaction.h"

namespace SPSlotVisibility
{
	using namespace SPToggleGenerator;
	using FTerm = SPSlotVisibilitySource::FTerm;
	using FMode = ESPSlotVisibilityMode;

	// NodeComment survives reload and undo. Never infer ownership from position:
	// users may put their own nodes inside the generated comment box.
	static const FString NodeTag(TEXT("SP Slot Visibility (generated)"));
	static const FString RulePrefix(TEXT("SP Slot Visibility | "));

	static const TCHAR* ModeLabel(FMode Mode)
	{
		switch (Mode)
		{
		case FMode::AlwaysShow: return TEXT("Always show");
		case FMode::AlwaysHide: return TEXT("Always hide");
		case FMode::FollowToggle: return TEXT("Follow toggle");
		default: return TEXT("Game");
		}
	}

	static bool ParseRule(FString Label, FSPSlotVisibilityRule& Rule)
	{
		FString ID, Rest, Mode, Name;
		if (Label.RemoveFromStart(RulePrefix) && Label.Split(TEXT(" | "), &ID, &Rest)
			&& Rest.Split(TEXT(" | "), &Mode, &Name) && LexTryParseString(Rule.MaterialID, *ID) && !Name.IsEmpty())
		{
			for (FMode Candidate : { FMode::AlwaysShow, FMode::AlwaysHide, FMode::FollowToggle })
			{
				if (Mode == ModeLabel(Candidate))
				{
					Rule.SlotName = FName(*Name);
					Rule.Mode = Candidate;
					return true;
				}
			}
		}
		return false;
	}

	struct FPlan
	{
		FSPSlotVisibilityRule Rule;
		TArray<FTerm> Conditions;
	};

	static bool PlanRules(UEdGraph* Graph, USkeletalMesh* Mesh, const TArray<FSPSlotVisibilityRule>& Rules,
		TArray<FPlan>& Plans, FString& Error)
	{
		TSet<FName> Seen;
		for (const FSPSlotVisibilityRule& Rule : Rules)
		{
			if (Rule.Mode == FMode::Game)
			{
				continue;
			}
			if (!Mesh || !Mesh->GetMaterials().IsValidIndex(Rule.MaterialID)
				|| Rule.SlotName.IsNone() || Mesh->GetMaterials()[Rule.MaterialID].MaterialSlotName != Rule.SlotName)
			{
				Error = FString::Printf(TEXT("Preview slot %d (%s) changed. Check the mesh and refresh its toggle IDs first."),
					Rule.MaterialID, *Rule.SlotName.ToString());
				return false;
			}
			int32 Matches = 0;
			for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
			{
				Matches += Slot.MaterialSlotName == Rule.SlotName ? 1 : 0;
			}
			if (Matches != 1 || Seen.Contains(Rule.SlotName))
			{
				Error = FString::Printf(TEXT("Slot %s must have a unique name and one visibility rule."), *Rule.SlotName.ToString());
				return false;
			}
			Seen.Add(Rule.SlotName);
			FPlan& Plan = Plans.AddDefaulted_GetRef();
			Plan.Rule = Rule;
			if (Rule.Mode == FMode::FollowToggle && !SPSlotVisibilitySource::Resolve(Graph, Rule.MaterialID, Plan.Conditions, Error))
			{
				return false;
			}
		}
		return true;
	}

	struct FBuilder
	{
		UEdGraph* Graph;
		FSPBlueprintToggleGeneratorResult Result;
		TArray<UEdGraphNode*> Created;
		TArray<UEdGraphPin*> Entries;

		explicit FBuilder(UEdGraph* InGraph) : Graph(InGraph) {}

		template<typename T>
		T* Track(T* Node)
		{
			if (Node)
			{
				Node->NodeComment = NodeTag;
				Node->bCommentBubbleVisible = false;
				Created.Add(Node);
			}
			else
			{
				Result.Errors.Add(TEXT("Could not create a visibility node."));
			}
			return Node;
		}

		UK2Node_CallFunction* Call(UClass* Class, FName Name, int32 X, int32 Y)
		{
			return Track(SpawnCall(Graph, Class, Name, FVector2D(X, Y), Result));
		}

		static UEdGraphPin* Pin(UEdGraphNode* Node, FName Name = UEdGraphSchema_K2::PN_ReturnValue)
		{
			return Node ? Node->FindPin(Name) : nullptr;
		}

		void Wire(UEdGraphPin* Output, UEdGraphNode* Node, FName Name)
		{
			Connect(Output, Pin(Node, Name), Result, Name.ToString());
		}

		void Target(UEdGraphPin* Owner, UEdGraphNode* Node)
		{
			Connect(Owner, FindSelfPin(Node), Result, TEXT("Slot visibility target"));
		}

		// Classic groups have one equality. Nested parts require the complete
		// parent path, not just the last switch or a second copy of its state.
		UEdGraphPin* Desired(const FPlan& Plan, int32 Y)
		{
			UK2Node_CommutativeAssociativeBinaryOperator* And = nullptr;
			if (Plan.Conditions.Num() > 1)
			{
				And = Track(SpawnBooleanOperator(Graph, TEXT("BooleanAND"), FVector2D(1840, Y), Plan.Conditions.Num(), Result));
			}
			UEdGraphPin* Value = nullptr;
			for (int32 Index = 0; Index < Plan.Conditions.Num(); ++Index)
			{
				const FTerm& Term = Plan.Conditions[Index];
				auto* Get = Track(SpawnVariableGet(Graph, Term.Variable, nullptr, FVector2D(1140, Y + 45)));
				auto* Equals = Call(UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_IntInt"), 1450, Y);
				Wire(Pin(Get, Term.Variable), Equals, TEXT("A"));
				SetDefaultValue(Pin(Equals, TEXT("B")), FString::FromInt(Term.Option));
				Value = Pin(Equals);
				if (And)
				{
					Connect(Value, And->GetInputPin(Index), Result, TEXT("Slot visibility condition"));
				}
				Y += 170;
			}
			return And ? Pin(And) : Value;
		}

		void SetDesired(UEdGraphPin* Value, UEdGraphPin* Input, FMode Mode)
		{
			if (Value)
			{
				Connect(Value, Input, Result, TEXT("Desired visibility"));
			}
			else
			{
				SetDefaultValue(Input, Mode == FMode::AlwaysHide ? TEXT("false") : TEXT("true"));
			}
		}

		// Both reads and writes address the material, not a potentially different
		// section index. Guard missing names and LODs on the actual owning mesh.
		void BuildLOD(UEdGraphPin* Exec, UEdGraphPin* Owner, UEdGraphPin* ID, UEdGraphPin* LODCount,
			UEdGraphPin* Want, FMode Mode, int32 LOD, int32 Y)
		{
			auto* ValidIndex = Call(UKismetMathLibrary::StaticClass(), TEXT("Greater_IntInt"), 840, Y + 200);
			Wire(ID, ValidIndex, TEXT("A"));
			SetDefaultValue(Pin(ValidIndex, TEXT("B")), TEXT("-1"));
			auto* ValidLOD = Call(UKismetMathLibrary::StaticClass(), TEXT("Greater_IntInt"), 840, Y + 350);
			Wire(LODCount, ValidLOD, TEXT("A"));
			SetDefaultValue(Pin(ValidLOD, TEXT("B")), FString::FromInt(LOD));
			auto* Both = Call(UKismetMathLibrary::StaticClass(), TEXT("BooleanAND"), 1170, Y + 240);
			Wire(Pin(ValidIndex), Both, TEXT("A"));
			Wire(Pin(ValidLOD), Both, TEXT("B"));
			auto* Guard = Track(SpawnBranch(Graph, FVector2D(1410, Y)));
			Wire(Exec, Guard, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(Both), Guard, UEdGraphSchema_K2::PN_Condition);

			auto* Check = Call(USkinnedMeshComponent::StaticClass(), TEXT("IsMaterialSectionShown"), 1720, Y);
			auto* Differs = Call(UKismetMathLibrary::StaticClass(), TEXT("NotEqual_BoolBool"), 2170, Y + 190);
			auto* Update = Track(SpawnBranch(Graph, FVector2D(2460, Y)));
			auto* Show = Call(USkinnedMeshComponent::StaticClass(), TEXT("ShowMaterialSection"), 2780, Y);
			for (auto* Node : { Check, Show })
			{
				Target(Owner, Node);
				Wire(ID, Node, TEXT("MaterialID"));
				SetDefaultValue(Pin(Node, TEXT("LODIndex")), FString::FromInt(LOD));
			}
			Wire(Pin(Guard, UEdGraphSchema_K2::PN_Then), Check, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(Check), Differs, TEXT("A"));
			SetDesired(Want, Pin(Differs, TEXT("B")), Mode);
			Wire(Pin(Check, UEdGraphSchema_K2::PN_Then), Update, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(Differs), Update, UEdGraphSchema_K2::PN_Condition);
			Wire(Pin(Update, UEdGraphSchema_K2::PN_Then), Show, UEdGraphSchema_K2::PN_Execute);
			SetDefaultValue(Pin(Show, TEXT("SectionIndex")), TEXT("-1"));
			SetDesired(Want, Pin(Show, TEXT("bShow")), Mode);
		}

		int32 BuildRule(const FPlan& Plan, int32 LODs, int32 Y)
		{
			const int32 Start = Created.Num();
			const FSPSlotVisibilityRule& Rule = Plan.Rule;
			auto* Owner = Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), -510, Y + 200);
			auto* IsValid = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), -180, Y + 100);
			Wire(Pin(Owner), IsValid, TEXT("Object"));
			auto* Guard = Track(SpawnBranch(Graph, FVector2D(120, Y)));
			Wire(Pin(IsValid), Guard, UEdGraphSchema_K2::PN_Condition);
			Entries.Add(Pin(Guard, UEdGraphSchema_K2::PN_Execute));

			auto* Slot = Call(UPrimitiveComponent::StaticClass(), TEXT("GetMaterialIndex"), 310, Y + 235);
			auto* Count = Call(USkinnedMeshComponent::StaticClass(), TEXT("GetNumLODs"), 310, Y + 420);
			Target(Pin(Owner), Slot);
			Target(Pin(Owner), Count);
			SetDefaultValue(Pin(Slot, TEXT("MaterialSlotName")), Rule.SlotName.ToString());
			UEdGraphPin* Valid = Pin(Guard, UEdGraphSchema_K2::PN_Then);
			UK2Node_ExecutionSequence* Sequence = nullptr;
			if (LODs > 1)
			{
				Sequence = Track(SpawnSequence(Graph, FVector2D(480, Y), LODs));
				Wire(Valid, Sequence, UEdGraphSchema_K2::PN_Execute);
			}
			UEdGraphPin* Want = Desired(Plan, Y + 540 * LODs);
			for (int32 LOD = 0; LOD < LODs; ++LOD)
			{
				BuildLOD(Sequence ? Sequence->GetThenPinGivenIndex(LOD) : Valid,
					Pin(Owner), Pin(Slot), Pin(Count), Want, Rule.Mode, LOD, Y + 540 * LOD);
			}

			const FString Label = FString::Printf(TEXT("%s%d | %s | %s"), *RulePrefix,
				Rule.MaterialID, ModeLabel(Rule.Mode), *Rule.SlotName.ToString());
			const int32 Height = 540 * LODs + 170 * Plan.Conditions.Num() + 280;
			UEdGraphNode_Comment* Box = SpawnCommentBox(Graph, Label, FVector2D(-610, Y - 130),
				FVector2D(3940, Height), FLinearColor(0.035f, 0.19f, 0.19f, 1.0f));
			if (Box)
			{
				for (int32 I = Start; I < Created.Num(); ++I)
				{
					Box->AddNodeUnderComment(Created[I]);
				}
				Created.Add(Box);
			}
			else
			{
				Result.Errors.Add(TEXT("Could not create the slot visibility comment."));
			}
			return Y + Height + 160;
		}
	};

	static void Remove(UEdGraph* Graph, const TArray<UEdGraphNode*>& Nodes)
	{
		for (UEdGraphNode* Node : Nodes)
		{
			Node->Modify();
			Node->BreakAllNodeLinks();
			Graph->RemoveNode(Node);
		}
	}

	static bool Replace(UAnimBlueprint* Blueprint, const TArray<FSPSlotVisibilityRule>& Rules, FString& Error, bool& bChanged)
	{
		Error.Reset();
		bChanged = false;
		UEdGraph* Graph = Blueprint ? FBlueprintEditorUtils::FindEventGraph(Blueprint) : nullptr;
		if (!Graph)
		{
			Error = TEXT("Select an Animation Blueprint with an Event Graph.");
			return false;
		}
		USkeletalMesh* Mesh = FSPSlotVisibility::PreviewMesh(Blueprint);
		TArray<FPlan> Plans;
		if (!PlanRules(Graph, Mesh, Rules, Plans, Error))
		{
			return false;
		}

		TArray<UEdGraphNode*> Old;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			FSPSlotVisibilityRule Parsed;
			if (Node && (Node->NodeComment == NodeTag ||
				(Node->IsA<UEdGraphNode_Comment>() && ParseRule(Node->NodeComment, Parsed))))
			{
				Old.Add(Node);
			}
		}
		if (Old.IsEmpty() && Plans.IsEmpty())
		{
			return true;
		}
		Blueprint->Modify();
		Graph->Modify();
		FBuilder Builder(Graph);
		int32 Y = FindNextLayoutBaseY(Graph, Old);
		const int32 EntryY = Y;
		for (const FPlan& Plan : Plans)
		{
			Y = Builder.BuildRule(Plan, FMath::Max(1, Mesh->GetLODNum()), Y);
		}
		// Share one dispatch between initialization and updates. Stage all new
		// links before removing the old rules so failed wiring preserves them.
		if (!Builder.Entries.IsEmpty() && Builder.Result.Errors.IsEmpty())
		{
			UEdGraphPin* Entry = Builder.Entries[0];
			if (Builder.Entries.Num() > 1)
			{
				auto* Dispatch = Builder.Track(SpawnSequence(Graph, FVector2D(-900, EntryY), Builder.Entries.Num()));
				Entry = FBuilder::Pin(Dispatch, UEdGraphSchema_K2::PN_Execute);
				for (int32 I = 0; Dispatch && I < Builder.Entries.Num(); ++I)
				{
					Connect(Dispatch->GetThenPinGivenIndex(I), Builder.Entries[I], Builder.Result, TEXT("Dispatch slot visibility"));
				}
			}
			if (Entry && Builder.Result.Errors.IsEmpty())
			{
				auto* Init = GetEventExecutionEntry(Graph, TEXT("BlueprintInitializeAnimation"), FVector2D(-1620, EntryY), Builder.Result);
				auto* Update = GetEventExecutionEntry(Graph, TEXT("BlueprintUpdateAnimation"), FVector2D(-1620, EntryY + 350), Builder.Result);
				Connect(Init, Entry, Builder.Result, TEXT("Initialize slot visibility"));
				Connect(Update, Entry, Builder.Result, TEXT("Update slot visibility"));
			}
		}
		if (!Builder.Result.Errors.IsEmpty())
		{
			Remove(Graph, Builder.Created);
			Error = FString::Join(Builder.Result.Errors, TEXT("\n"));
			return false;
		}
		Remove(Graph, Old);
		bChanged = true;
		return true;
	}
}

USkeletalMesh* FSPSlotVisibility::PreviewMesh(UAnimBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		return nullptr;
	}
	USkeletalMesh* Mesh = Blueprint->GetPreviewMesh(false);
	return !Mesh && Blueprint->TargetSkeleton ? Blueprint->TargetSkeleton->GetPreviewMesh(true) : Mesh;
}

bool FSPSlotVisibility::Read(UAnimBlueprint* Blueprint, TArray<FSPSlotVisibilityRule>& OutRules, FString& Error)
{
	OutRules.Reset();
	Error.Reset();
	UEdGraph* Graph = Blueprint ? FBlueprintEditorUtils::FindEventGraph(Blueprint) : nullptr;
	if (!Graph)
	{
		Error = TEXT("Select an Animation Blueprint with an Event Graph.");
		return false;
	}
	for (const UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && Node->IsA<UEdGraphNode_Comment>() && Node->NodeComment.StartsWith(SPSlotVisibility::RulePrefix))
		{
			if (!SPSlotVisibility::ParseRule(Node->NodeComment, OutRules.AddDefaulted_GetRef()))
			{
				Error = TEXT("Cannot read the SP Slot Visibility rule: ") + Node->NodeComment;
				return false;
			}
		}
	}
	return true;
}

bool FSPSlotVisibility::Apply(UAnimBlueprint* Blueprint, const TArray<FSPSlotVisibilityRule>& Rules, FString& Error)
{
	const FScopedTransaction Transaction(NSLOCTEXT("SPSlotVisibility", "Apply", "Update SP slot visibility"));
	bool bChanged = false;
	if (!SPSlotVisibility::Replace(Blueprint, Rules, Error, bChanged))
	{
		return false;
	}
	if (!bChanged)
	{
		return true;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	if (Blueprint->Status == BS_Error)
	{
		Error = TEXT("Animation Blueprint compile failed. Check Compiler Results or undo the last change.");
		return false;
	}
	return true;
}

bool FSPSlotVisibility::RefreshBindings(UAnimBlueprint* Blueprint, FString& Error)
{
	if (!Blueprint)
	{
		return true;
	}
	TArray<FSPSlotVisibilityRule> Rules;
	if (!Read(Blueprint, Rules, Error))
	{
		return false;
	}
	if (!Rules.ContainsByPredicate([](const FSPSlotVisibilityRule& Rule)
		{ return Rule.Mode == ESPSlotVisibilityMode::FollowToggle; }))
	{
		return true;
	}
	bool bChanged = false;
	return SPSlotVisibility::Replace(Blueprint, Rules, Error, bChanged);
}
