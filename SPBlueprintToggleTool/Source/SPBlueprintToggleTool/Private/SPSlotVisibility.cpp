#include "SPSlotVisibility.h"

#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "SPSlotVisibilitySource.h"
#include "SPPlotDriver.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/Skeleton.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphSchema_K2_Actions.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "GameFramework/Character.h"
#include "K2Node_AddPinInterface.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Self.h"
#include "K2Node_VariableGet.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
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
	static const FString PlotTag(TEXT("SP Slot Visibility - Plot target"));
	static const FString RulePrefix(TEXT("SP Slot Visibility | "));
	static const FString ShowAllSuffix(TEXT(" (Show all)"));
	static const FString FormationTag(TEXT("SP Slot Visibility - Formation (SPPresentalRole)"));
	static const FString BodyTag(TEXT("SP Slot Visibility - Character body"));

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
			Rule.bFromShowAll = Mode.RemoveFromEnd(ShowAllSuffix);
			for (FMode Candidate : { FMode::AlwaysShow, FMode::AlwaysHide, FMode::FollowToggle })
			{
				if (Mode == ModeLabel(Candidate) && !(Rule.bFromShowAll && Candidate == FMode::AlwaysHide))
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
		TMap<FName, int32> NameCounts;
		if (Mesh)
		{
			for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
			{
				++NameCounts.FindOrAdd(Slot.MaterialSlotName);
			}
		}
		TSet<FName> Seen;
		TSet<int32> BindingIDs;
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
			if (NameCounts.FindRef(Rule.SlotName) != 1 || Seen.Contains(Rule.SlotName))
			{
				Error = FString::Printf(TEXT("Slot %s must have a unique name and one visibility rule."), *Rule.SlotName.ToString());
				return false;
			}
			Seen.Add(Rule.SlotName);
			FPlan& Plan = Plans.AddDefaulted_GetRef();
			Plan.Rule = Rule;
			if (Rule.Mode == FMode::AlwaysHide)
			{
				Plan.Rule.bFromShowAll = false;
			}
			if (Plan.Rule.bFromShowAll || Rule.Mode == FMode::FollowToggle)
			{
				BindingIDs.Add(Rule.MaterialID);
			}
		}

		TMap<int32, TArray<FTerm>> Conditions;
		if (!SPSlotVisibilitySource::Collect(Graph, BindingIDs, Conditions, Error))
		{
			return false;
		}
		for (FPlan& Plan : Plans)
		{
			FSPSlotVisibilityRule& Rule = Plan.Rule;
			TArray<FTerm>* Terms = Conditions.Find(Rule.MaterialID);
			if (Rule.bFromShowAll)
			{
				// Only a conditional visibility source can hide this slot.
				Rule.Mode = Terms && !Terms->IsEmpty() ? FMode::FollowToggle : FMode::AlwaysShow;
			}
			else if (Rule.Mode == FMode::FollowToggle && !Terms)
			{
				Error = FString::Printf(TEXT("Slot %d has no SP visibility toggle. Generate a visibility switch or compile a toggle tree part first."), Rule.MaterialID);
				return false;
			}
			if (Terms)
			{
				Plan.Conditions = MoveTemp(*Terms);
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
		TArray<UEdGraphPin*> VisibleRequests;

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

			// Reuse the slot and toggle tests. A missing slot or an all-off selection
			// must never be a reason to make the whole component visible.
			if (LOD == 0 && Mode != FMode::AlwaysHide)
			{
				UEdGraphPin* Request = Pin(Both);
				if (Want)
				{
					auto* Wanted = Call(UKismetMathLibrary::StaticClass(), TEXT("BooleanAND"), 1430, Y + 340);
					Wire(Request, Wanted, TEXT("A"));
					Wire(Want, Wanted, TEXT("B"));
					Request = Pin(Wanted);
				}
				VisibleRequests.Add(Request);
			}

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

		static UEdGraph* FindStandardMacro(FName Name)
		{
			UBlueprint* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
			if (Macros)
			{
				for (UEdGraph* Macro : Macros->MacroGraphs)
				{
					if (Macro && Macro->GetFName() == Name)
					{
						return Macro;
					}
				}
			}
			return nullptr;
		}

		// Stock Blueprint nodes only. The cooked AnimBP must run without the editor plugin.
		UEdGraphPin* ReadProperty(UEdGraphPin* TargetPin, UClass* Class, FName Name, int32 X, int32 Y)
		{
			auto* Get = Track(SpawnVariableGet(Graph, Name, Class, FVector2D(X, Y)));
			Target(TargetPin, Get);
			return Pin(Get, Name);
		}

		UEdGraphPin* TestObject(UEdGraphPin* A, UEdGraphPin* B, int32 X, int32 Y)
		{
			auto* Equal = Call(UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_ObjectObject"), X, Y);
			Wire(A, Equal, TEXT("A"));
			Wire(B, Equal, TEXT("B"));
			return Pin(Equal);
		}

		UK2Node_DynamicCast* CastOnSuccess(UEdGraphPin* Exec, UEdGraphPin* Object, UClass* Class, int32 X, int32 Y)
		{
			auto* CastNode = Track(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_DynamicCast>(
				Graph, FVector2D(X, Y), EK2NewNodeFlags::None,
				[Class](UK2Node_DynamicCast* Node) { Node->TargetType = Class; }));
			if (CastNode)
			{
				CastNode->SetPurity(false);
				Wire(Exec, CastNode, UEdGraphSchema_K2::PN_Execute);
				Connect(Object, CastNode->GetCastSourcePin(), Result, TEXT("Visibility cast source"));
			}
			return CastNode;
		}

		UEdGraphPin* Combine(FName Operation, const TArray<UEdGraphPin*>& Inputs, int32 X, int32 Y)
		{
			if (Inputs.Num() == 1)
			{
				return Inputs[0];
			}
			// K2 names variadic inputs with letters and asserts past the pin limit.
			constexpr int32 Limit = IK2Node_AddPinInterface::GetMaxInputPinsNum();
			if (Inputs.Num() > Limit)
			{
				TArray<UEdGraphPin*> Groups;
				for (int32 First = 0; First < Inputs.Num(); First += Limit)
				{
					const TArray<UEdGraphPin*> Batch(Inputs.GetData() + First, FMath::Min(Limit, Inputs.Num() - First));
					Groups.Add(Combine(Operation, Batch, X - 380, Y + First * 36));
				}
				return Combine(Operation, Groups, X, Y);
			}
			auto* Op = Track(SpawnBooleanOperator(Graph, Operation, FVector2D(X, Y), Inputs.Num(), Result));
			for (int32 I = 0; Op && I < Inputs.Num(); ++I)
			{
				Connect(Inputs[I], Op->GetInputPin(I), Result, TEXT("Body visibility condition"));
			}
			return Pin(Op);
		}

		// A character whose slot names are all custom can lose visibility on the
		// entire main mesh. Never change the actor, a follower, or its attachments.
		int32 BuildBodyRecovery(int32 Y)
		{
			UEdGraph* LoopGraph = FindStandardMacro(TEXT("ForEachLoopWithBreak"));
			if (!LoopGraph)
			{
				Result.Errors.Add(TEXT("The engine ForEachLoopWithBreak macro is required for body visibility."));
				return Y;
			}
			const int32 Start = Created.Num();
			auto* Body = Pin(Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), -500, Y + 240));
			auto* Actor = Pin(Call(UAnimInstance::StaticClass(), TEXT("GetOwningActor"), -500, Y + 420));
			auto* BodyValid = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), -170, Y + 200);
			auto* ActorValid = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), -170, Y + 420);
			Wire(Body, BodyValid, TEXT("Object"));
			Wire(Actor, ActorValid, TEXT("Object"));
			auto* Valid = Track(SpawnBranch(Graph, FVector2D(330, Y)));
			Entries.Insert(Pin(Valid, UEdGraphSchema_K2::PN_Execute), 0);
			Wire(Combine(TEXT("BooleanAND"), { Pin(BodyValid), Pin(ActorValid) }, 90, Y + 230), Valid, UEdGraphSchema_K2::PN_Condition);

			// Use a separate branch so visible characters never scan children or
			// evaluate the extra slot expressions. Blueprint AND/OR are eager.
			auto* Visible = Call(USceneComponent::StaticClass(), TEXT("IsVisible"), 330, Y + 210);
			Target(Body, Visible);
			auto* Skip = Track(SpawnBranch(Graph, FVector2D(930, Y)));
			Wire(Pin(Valid, UEdGraphSchema_K2::PN_Then), Skip, UEdGraphSchema_K2::PN_Execute);
			Wire(Combine(TEXT("BooleanOR"), {
				Pin(Visible),
				ReadProperty(Body, USceneComponent::StaticClass(), TEXT("bHiddenInGame"), 330, Y + 430),
				ReadProperty(Actor, AActor::StaticClass(), TEXT("bHidden"), 330, Y + 570)
			}, 690, Y + 235), Skip, UEdGraphSchema_K2::PN_Condition);

			auto* Character = CastOnSuccess(Pin(Skip, UEdGraphSchema_K2::PN_Else), Actor, ACharacter::StaticClass(), 1200, Y);
			if (!Character)
			{
				return Y;
			}
			auto* MainMesh = ReadProperty(Character->GetCastResultPin(), ACharacter::StaticClass(), TEXT("Mesh"), 1550, Y + 240);
			auto* Active = Call(USkeletalMeshComponent::StaticClass(), TEXT("GetPostProcessInstance"), 1460, Y + 410);
			auto* Disabled = Call(USkeletalMeshComponent::StaticClass(), TEXT("GetDisablePostProcessBlueprint"), 1460, Y + 720);
			auto* Enabled = Call(UKismetMathLibrary::StaticClass(), TEXT("Not_PreBool"), 1950, Y + 740);
			Target(Body, Active);
			Target(Body, Disabled);
			Wire(Pin(Disabled), Enabled, TEXT("A"));
			auto* Self = Track(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Self>(Graph, FVector2D(1650, Y + 610), EK2NewNodeFlags::None));
			auto* CanRecover = Track(SpawnBranch(Graph, FVector2D(2570, Y)));
			Wire(Character->GetValidCastPin(), CanRecover, UEdGraphSchema_K2::PN_Execute);
			Wire(Combine(TEXT("BooleanAND"), {
				TestObject(Body, MainMesh, 1950, Y + 240),
				TestObject(Pin(Active), Pin(Self, UEdGraphSchema_K2::PN_Self), 1950, Y + 470),
				Pin(Enabled), Combine(TEXT("BooleanOR"), VisibleRequests, 1940, Y + 900)
			}, 2260, Y + 250), CanRecover, UEdGraphSchema_K2::PN_Condition);

			// The face may be attached to the hair instead of directly to the body.
			auto* Children = Call(USceneComponent::StaticClass(), TEXT("GetChildrenComponents"), 2510, Y + 320);
			Target(Body, Children);
			SetDefaultValue(Pin(Children, TEXT("bIncludeAllDescendants")), TEXT("true"));
			auto* Loop = Track(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_MacroInstance>(
				Graph, FVector2D(2930, Y), EK2NewNodeFlags::None,
				[LoopGraph](UK2Node_MacroInstance* Node) { Node->SetMacroGraph(LoopGraph); }));
			if (!Loop)
			{
				return Y;
			}
			Wire(Pin(Children, TEXT("Children")), Loop, TEXT("Array"));
			Wire(Pin(CanRecover, UEdGraphSchema_K2::PN_Then), Loop, TEXT("Exec"));
			auto* Child = CastOnSuccess(Pin(Loop, TEXT("LoopBody")), Pin(Loop, TEXT("Array Element")),
				USkeletalMeshComponent::StaticClass(), 3280, Y);
			if (!Child)
			{
				return Y;
			}
			auto* ChildOwner = Call(UActorComponent::StaticClass(), TEXT("GetOwner"), 3680, Y + 230);
			auto* ChildVisible = Call(USceneComponent::StaticClass(), TEXT("IsVisible"), 3680, Y + 420);
			auto* Mesh = Call(USkeletalMeshComponent::StaticClass(), TEXT("GetSkeletalMeshAsset"), 3680, Y + 620);
			for (auto* Node : { ChildOwner, ChildVisible, Mesh })
			{
				Target(Child->GetCastResultPin(), Node);
			}
			auto* Name = Call(UKismetSystemLibrary::StaticClass(), TEXT("GetObjectName"), 4110, Y + 610);
			Wire(Pin(Mesh), Name, TEXT("Object"));
			auto HasPart = [&](const TCHAR* Token, int32 Offset)
			{
				auto* Contains = Call(UKismetStringLibrary::StaticClass(), TEXT("Contains"), 4450, Y + Offset);
				Wire(Pin(Name), Contains, TEXT("SearchIn"));
				SetDefaultValue(Pin(Contains, TEXT("Substring")), Token);
				return Pin(Contains);
			};
			auto* HasHead = Track(SpawnBranch(Graph, FVector2D(5360, Y)));
			Wire(Child->GetValidCastPin(), HasHead, UEdGraphSchema_K2::PN_Execute);
			Wire(Combine(TEXT("BooleanAND"), {
				TestObject(Pin(ChildOwner), Actor, 4110, Y + 230), Pin(ChildVisible),
				Combine(TEXT("BooleanOR"), { HasPart(TEXT("_Face"), 510), HasPart(TEXT("_Hair"), 820) }, 4810, Y + 530)
			}, 5070, Y + 240), HasHead, UEdGraphSchema_K2::PN_Condition);
			auto* Show = Call(USceneComponent::StaticClass(), TEXT("SetVisibility"), 5610, Y);
			Target(Body, Show);
			SetDefaultValue(Pin(Show, TEXT("bNewVisibility")), TEXT("true"));
			SetDefaultValue(Pin(Show, TEXT("bPropagateToChildren")), TEXT("false"));
			Wire(Pin(HasHead, UEdGraphSchema_K2::PN_Then), Show, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(Show, UEdGraphSchema_K2::PN_Then), Loop, TEXT("Break"));

			const int32 Height = 1400 + 36 * VisibleRequests.Num();
			auto* Box = SpawnCommentBox(Graph, BodyTag, FVector2D(-610, Y - 130),
				FVector2D(6790, Height), FLinearColor(0.04f, 0.16f, 0.22f, 1.0f));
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
				Result.Errors.Add(TEXT("Could not create the character visibility comment."));
			}
			return Y + Height + 160;
		}

		// This branch must not depend on BlueprintUpdateAnimation. The presentation
		// actor disables post-processing after creating its animation instance.
		void BuildFormation(int32 Y)
		{
			UEdGraph* OnceGraph = FindStandardMacro(TEXT("DoOnce"));
			if (!OnceGraph)
			{
				Result.Errors.Add(TEXT("The engine DoOnce macro is required for the formation fix."));
				return;
			}

			const int32 Start = Created.Num();
			auto* Actor = Call(UAnimInstance::StaticClass(), TEXT("GetOwningActor"), -510, Y + 230);
			auto* Class = Call(UGameplayStatics::StaticClass(), TEXT("GetObjectClass"), -210, Y + 230);
			auto* Name = Call(UKismetSystemLibrary::StaticClass(), TEXT("GetClassDisplayName"), 110, Y + 230);
			auto* Match = Call(UKismetStringLibrary::StaticClass(), TEXT("EqualEqual_StrStr"), 440, Y + 230);
			Wire(Pin(Actor), Class, TEXT("Object"));
			Wire(Pin(Class), Name, TEXT("Class"));
			Wire(Pin(Name), Match, TEXT("A"));
			SetDefaultValue(Pin(Match, TEXT("B")), TEXT("SPPresentalRole"));
			auto* IsFormation = Track(SpawnBranch(Graph, FVector2D(670, Y)));
			Wire(Pin(Match), IsFormation, UEdGraphSchema_K2::PN_Condition);

			// The setter reinitializes this instance before clearing its disabled
			// flag. Close the gate before yielding to prevent nested retries.
			auto* Once = Track(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_MacroInstance>(
				Graph, FVector2D(940, Y), EK2NewNodeFlags::None,
				[OnceGraph](UK2Node_MacroInstance* Node) { Node->SetMacroGraph(OnceGraph); }));
			if (!Once)
			{
				return;
			}
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			Connect(Pin(IsFormation, UEdGraphSchema_K2::PN_Then), Schema->FindExecutionPin(*Once, EGPD_Input), Result, TEXT("Formation DoOnce"));
			auto* Delay = Call(UKismetSystemLibrary::StaticClass(), TEXT("Delay"), 1210, Y);
			Wire(Schema->FindExecutionPin(*Once, EGPD_Output), Delay, UEdGraphSchema_K2::PN_Execute);
			SetDefaultValue(Pin(Delay, TEXT("Duration")), TEXT("0.1"));

			// A menu transition can replace the post-process instance during the delay.
			auto* Component = Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), 930, Y + 425);
			auto* IsValid = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), 1290, Y + 240);
			Wire(Pin(Component), IsValid, TEXT("Object"));
			auto* Valid = Track(SpawnBranch(Graph, FVector2D(1530, Y)));
			Wire(Pin(Delay, UEdGraphSchema_K2::PN_Then), Valid, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(IsValid), Valid, UEdGraphSchema_K2::PN_Condition);
			auto* Active = Call(USkeletalMeshComponent::StaticClass(), TEXT("GetPostProcessInstance"), 1580, Y + 255);
			auto* Self = Track(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Self>(Graph, FVector2D(1650, Y + 415), EK2NewNodeFlags::None));
			auto* Same = Call(UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_ObjectObject"), 2030, Y + 270);
			Wire(Pin(Active), Same, TEXT("A"));
			Wire(Pin(Self, UEdGraphSchema_K2::PN_Self), Same, TEXT("B"));
			auto* Disabled = Call(USkeletalMeshComponent::StaticClass(), TEXT("GetDisablePostProcessBlueprint"), 1580, Y + 535);
			auto* CanEnable = Call(UKismetMathLibrary::StaticClass(), TEXT("BooleanAND"), 2290, Y + 250);
			Wire(Pin(Same), CanEnable, TEXT("A"));
			Wire(Pin(Disabled), CanEnable, TEXT("B"));
			auto* Guard = Track(SpawnBranch(Graph, FVector2D(2520, Y)));
			Wire(Pin(Valid, UEdGraphSchema_K2::PN_Then), Guard, UEdGraphSchema_K2::PN_Execute);
			Wire(Pin(CanEnable), Guard, UEdGraphSchema_K2::PN_Condition);
			auto* Enable = Call(USkeletalMeshComponent::StaticClass(), TEXT("SetDisablePostProcessBlueprint"), 2800, Y);
			Wire(Pin(Guard, UEdGraphSchema_K2::PN_Then), Enable, UEdGraphSchema_K2::PN_Execute);
			SetDefaultValue(Pin(Enable, TEXT("bInDisablePostProcess")), TEXT("false"));
			for (auto* Node : { Active, Disabled, Enable })
			{
				Target(Pin(Component), Node);
			}
			auto* Box = SpawnCommentBox(Graph, FormationTag, FVector2D(-610, Y - 130),
				FVector2D(4140, 920), FLinearColor(0.08f, 0.15f, 0.26f, 1.f));
			if (!Box)
			{
				Result.Errors.Add(TEXT("Could not create the formation comment."));
				return;
			}
			for (int32 I = Start; I < Created.Num(); ++I)
			{
				Box->AddNodeUnderComment(Created[I]);
			}
			Created.Add(Box);
			if (Result.Errors.IsEmpty())
			{
				auto* Init = GetEventExecutionEntry(Graph, TEXT("BlueprintInitializeAnimation"), FVector2D(-1620, Y), Result);
				Wire(Init, IsFormation, UEdGraphSchema_K2::PN_Execute);
			}
		}

		int32 BuildRule(const FPlan& Plan, int32 LODs, int32 Y, bool bPlot = false)
		{
			const int32 Start = Created.Num();
			const FSPSlotVisibilityRule& Rule = Plan.Rule;
			UEdGraphPin* Owner = bPlot
				? Pin(Track(SpawnVariableGet(Graph, SPPlotDriver::Mesh, nullptr, FVector2D(-510, Y + 200))), SPPlotDriver::Mesh)
				: Pin(Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), -510, Y + 200));
			auto* IsValid = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), -180, Y + 100);
			Wire(Owner, IsValid, TEXT("Object"));
			auto* Guard = Track(SpawnBranch(Graph, FVector2D(120, Y)));
			Wire(Pin(IsValid), Guard, UEdGraphSchema_K2::PN_Condition);
			Entries.Add(Pin(Guard, UEdGraphSchema_K2::PN_Execute));

			auto* Slot = Call(UPrimitiveComponent::StaticClass(), TEXT("GetMaterialIndex"), 310, Y + 235);
			auto* Count = Call(USkinnedMeshComponent::StaticClass(), TEXT("GetNumLODs"), 310, Y + 420);
			Target(Owner, Slot);
			Target(Owner, Count);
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
					Owner, Pin(Slot), Pin(Count), Want, Rule.Mode, LOD, Y + 540 * LOD);
			}

			const FString Label = FString::Printf(TEXT("%s%d | %s%s | %s"), *RulePrefix,
				Rule.MaterialID, ModeLabel(Rule.Mode), Rule.bFromShowAll ? *ShowAllSuffix : TEXT(""), *Rule.SlotName.ToString());
			const int32 Height = 540 * LODs + 170 * Plan.Conditions.Num() + 280;
			UEdGraphNode_Comment* Box = SpawnCommentBox(Graph, bPlot ? PlotTag : Label, FVector2D(-610, Y - 130),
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
				(Node->IsA<UEdGraphNode_Comment>() && (Node->NodeComment == FormationTag || Node->NodeComment == BodyTag || Node->NodeComment == PlotTag
					|| ParseRule(Node->NodeComment, Parsed)))))
			{
				Old.Add(Node);
			}
		}
		// The player graph also applies switches without an explicit slot rule.
		// Mirror those conditions on a plot mesh, never its blanket hidden flags.
		TArray<FPlan> PlotPlans;
		UEdGraphPin* PlotExec = Mesh ? SPPlotDriver::Subscribe(Graph, SPPlotDriver::Slots) : nullptr;
		if (PlotExec)
		{
			PlotPlans = Plans;
			TSet<int32> Others;
			for (int32 Index = 0; Index < Mesh->GetMaterials().Num(); ++Index) Others.Add(Index);
			for (const FPlan& Plan : Plans) Others.Remove(Plan.Rule.MaterialID);
			TMap<int32, TArray<FTerm>> Extra;
			if (!SPSlotVisibilitySource::Collect(Graph, Others, Extra, Error)) return false;
			for (const auto& Pair : Extra)
			{
				const FName Name = Mesh->GetMaterials()[Pair.Key].MaterialSlotName;
				if (Name.IsNone()) continue;
				FPlan& Plan = PlotPlans.AddDefaulted_GetRef();
				Plan.Rule = { Name, Pair.Key, Pair.Value.IsEmpty() ? FMode::AlwaysShow : FMode::FollowToggle };
				Plan.Conditions = Pair.Value;
			}
		}
		if (Old.IsEmpty() && Plans.IsEmpty() && PlotPlans.IsEmpty())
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
		if (!Builder.VisibleRequests.IsEmpty() && Builder.Result.Errors.IsEmpty())
		{
			Y = Builder.BuildBodyRecovery(Y);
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
		// One formation branch serves all active slots. Reset removes it with the last rule.
		if (!Plans.IsEmpty() && Builder.Result.Errors.IsEmpty())
		{
			Builder.BuildFormation(Y);
			Y += 2800;
		}
		if (!PlotPlans.IsEmpty() && Builder.Result.Errors.IsEmpty())
		{
			Builder.Entries.Reset();
			auto* Dispatch = Builder.Track(SpawnSequence(Graph, FVector2D(-900, Y), FMath::Max(2, PlotPlans.Num())));
			Builder.Wire(PlotExec, Dispatch, UEdGraphSchema_K2::PN_Execute);
			for (const FPlan& Plan : PlotPlans)
			{
				Y = Builder.BuildRule(Plan, FMath::Max(1, Mesh->GetLODNum()), Y, true);
			}
			for (int32 I = 0; Dispatch && I < Builder.Entries.Num(); ++I)
			{
				Connect(Dispatch->GetThenPinGivenIndex(I), Builder.Entries[I], Builder.Result, TEXT("Apply plot slot"));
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

bool FSPSlotVisibility::BuildShowAllRules(UAnimBlueprint* Blueprint, TArray<FSPSlotVisibilityRule>& OutRules, FString& Error)
{
	OutRules.Reset();
	UEdGraph* Graph = Blueprint ? FBlueprintEditorUtils::FindEventGraph(Blueprint) : nullptr;
	USkeletalMesh* Mesh = PreviewMesh(Blueprint);
	if (!Graph || !Mesh)
	{
		Error = TEXT("Select an Animation Blueprint with an Event Graph and a preview mesh.");
		return false;
	}
	TArray<FSPSlotVisibilityRule> Rules;
	for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
	{
		Rules.Add({ Slot.MaterialSlotName, Rules.Num(), ESPSlotVisibilityMode::AlwaysShow, true });
	}
	TArray<SPSlotVisibility::FPlan> Plans;
	if (!SPSlotVisibility::PlanRules(Graph, Mesh, Rules, Plans, Error))
	{
		return false;
	}
	for (const SPSlotVisibility::FPlan& Plan : Plans)
	{
		OutRules.Add(Plan.Rule);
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

bool FSPSlotVisibility::RefreshBindings(UAnimBlueprint* Blueprint, FString& Error, const TSet<int32>& TreeVisibilitySlots)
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
	// An unconditional show would undo the tree's hide on every update.
	// Stage changes locally so Replace can validate all sources before swapping rules.
	bool bNeedsRefresh = false;
	for (FSPSlotVisibilityRule& Rule : Rules)
	{
		if (Rule.Mode == ESPSlotVisibilityMode::AlwaysShow && TreeVisibilitySlots.Contains(Rule.MaterialID))
		{
			Rule.Mode = ESPSlotVisibilityMode::FollowToggle;
		}
		bNeedsRefresh |= Rule.bFromShowAll || Rule.Mode == ESPSlotVisibilityMode::FollowToggle;
	}
	if (!bNeedsRefresh && FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, SPPlotDriver::Mesh) == INDEX_NONE)
	{
		return true;
	}
	bool bChanged = false;
	return SPSlotVisibility::Replace(Blueprint, Rules, Error, bChanged);
}
