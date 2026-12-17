#include "SPPlotDriver.h"
#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "SPPlotClock.h"
#include "SPSlotVisibility.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphSchema_K2_Actions.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ClassDynamicCast.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Self.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"

namespace SPPlotDriver
{
	using namespace SPToggleGenerator;
	using K = UEdGraphSchema_K2;
	static const FName Exit(TEXT("SP_PlotExit"));
	static const FName Tick(TEXT("SP_PlotTick"));
	static const FName Candidate(TEXT("SP_PlotCandidate"));
	static const FName Registered(TEXT("SP_PlotRegistered"));
	static const FName Found(TEXT("SP_PlotFound"));
	static const FName Bound(TEXT("SP_PlotBound"));
	static const FName Active(TEXT("SP_PlotActive"));
	static const FName NextScan(TEXT("SP_PlotNextScan"));
	static const FString LegacyLabel(TEXT("SP Plot Driver | v1"));
	static const FString SceneLabel(TEXT("SP Plot Driver | v2"));
	static const FString Label(TEXT("SP Plot Driver | v3"));
	static const FName FollowTick(TEXT("SP_FollowTick"));

	static UK2Node_CustomEvent* FindEvent(UEdGraph* Graph, FName Name)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			auto* Event = Cast<UK2Node_CustomEvent>(Node);
			if (Event && Event->CustomFunctionName == Name) return Event;
		}
		return nullptr;
	}

	UEdGraphPin* Subscribe(UEdGraph* Graph, FName Event)
	{
		auto* Node = FindEvent(Graph, Event);
		auto* Out = Node ? Node->FindPin(K::PN_Then) : nullptr;
		if (!Out || Out->LinkedTo.Num() != 1) return nullptr;
		return FindAvailableThenPin(Cast<UK2Node_ExecutionSequence>(Out->LinkedTo[0]->GetOwningNode()));
	}

	// The driver lives in generated stock K2 graphs only. No SP game types are
	// required in the author's editor or linked into the cooked Blueprint.
	struct FBuilder
	{
		UEdGraph* G;
		UAnimBlueprint* BP;
		FSPBlueprintToggleGeneratorResult& R;
		TArray<UEdGraphNode*> Nodes;
		UEdGraph* ForEach = nullptr;
		int32 Y;

		template <typename T> T* Keep(T* N)
		{
			if (N)
				Nodes.Add(N);
			else
				R.Errors.Add(TEXT("Failed to allocate a plot driver node."));
			return N;
		}
		static UEdGraphPin* P(UEdGraphNode* N, FName Name = K::PN_ReturnValue) { return N ? N->FindPin(Name) : nullptr; }
		void Wire(UEdGraphPin* Value, UEdGraphNode* N, FName Name)
		{
			Connect(Value, P(N, Name), R, TEXT("Plot driver: ") + Name.ToString());
		}
		UK2Node_CallFunction* Call(UClass* Class, FName Fn, int X, int Row, UEdGraphPin* Receiver = nullptr)
		{
			auto* N = Keep(SpawnCall(G, Class, Fn, FVector2D(X, Y + Row), R));
			if (Receiver && N) Connect(Receiver, FindSelfPin(N), R, Fn.ToString());
			return N;
		}
		UEdGraphPin* Get(FName Var, int X, int Row) { return P(Keep(SpawnVariableGet(G, Var, nullptr, FVector2D(X, Y + Row))), Var); }
		UEdGraphPin* Set(UEdGraphPin* Exec, FName Var, UEdGraphPin* Value, int X, int Row, const TCHAR* Literal = nullptr)
		{
			auto* N = Keep(SpawnVariableSet(G, Var, nullptr, FVector2D(X, Y + Row)));
			Wire(Exec, N, K::PN_Execute);
			if (Value) Wire(Value, N, Var);
			if (Literal) SetDefaultValue(P(N, Var), Literal);
			return P(N, K::PN_Then);
		}
		UEdGraphPin* Math(FName Fn, UEdGraphPin* A, UEdGraphPin* B, int X, int Row)
		{
			auto* N = Call(UKismetMathLibrary::StaticClass(), Fn, X, Row);
			Wire(A, N, TEXT("A"));
			if (B) Wire(B, N, TEXT("B"));
			return P(N);
		}
		UEdGraphPin* Valid(UEdGraphPin* Obj, int X, int Row)
		{
			auto* N = Call(UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), X, Row);
			Wire(Obj, N, TEXT("Object"));
			return P(N);
		}
		UEdGraphPin* If(UEdGraphPin* Exec, UEdGraphPin* Condition, int X, int Row, bool Yes = true)
		{
			auto* N = Keep(SpawnBranch(G, FVector2D(X, Y + Row)));
			Wire(Exec, N, K::PN_Execute);
			Wire(Condition, N, K::PN_Condition);
			return P(N, Yes ? K::PN_Then : K::PN_Else);
		}
		UK2Node_ExecutionSequence* Seq(UEdGraphPin* Exec, int X, int Row, int Num = 2)
		{
			auto* N = Keep(SpawnSequence(G, FVector2D(X, Y + Row), Num));
			Wire(Exec, N, K::PN_Execute);
			return N;
		}
		UEdGraphPin* Invoke(UEdGraphPin* Exec, FName Event, int X, int Row)
		{
			auto* N = Call(BP->SkeletonGeneratedClass, Event, X, Row);
			Wire(Exec, N, K::PN_Execute);
			return P(N, K::PN_Then);
		}
		UK2Node_MacroInstance* Each(UEdGraphPin* Exec, UEdGraphPin* Array, int X, int Row)
		{
			auto* Loop = Keep(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_MacroInstance>(
			    G, FVector2D(X, Y + Row), EK2NewNodeFlags::None, [this](UK2Node_MacroInstance* N) { N->SetMacroGraph(ForEach); }));
			Wire(Array, Loop, TEXT("Array"));
			Wire(Exec, Loop, TEXT("Exec"));
			return Loop;
		}
		template <class T> T* CastTo(UEdGraphPin* Exec, UEdGraphPin* Value, UClass* Class, int X, int Row)
		{
			auto* N = Keep(FEdGraphSchemaAction_K2NewNode::SpawnNode<T>(G, FVector2D(X, Y + Row), EK2NewNodeFlags::None,
			                                                            [Class](T* Node) { Node->TargetType = Class; }));
			N->SetPurity(false);
			Wire(Exec, N, K::PN_Execute);
			Connect(Value, N->GetCastSourcePin(), R, TEXT("Plot cast"));
			return N;
		}
		UK2Node_CallArrayFunction* ArrayOp(FName Fn, FName Var, int X, int Row)
		{
			auto* N = Keep(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_CallArrayFunction>(
			    G, FVector2D(X, Y + Row), EK2NewNodeFlags::None, [Fn](UK2Node_CallArrayFunction* Node)
			    { Node->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(Fn)); }));
			Wire(Get(Var, X - 220, Row + 170), N, TEXT("TargetArray"));
			return N;
		}

		void Bind()
		{
			// The same AnimBP is also initialized for previews and preloaded doubles.
			// Only the player's own post-process instance may claim the controller.
			auto* Init = GetEventExecutionEntry(G, TEXT("BlueprintInitializeAnimation"), FVector2D(-2400, Y), R);
			Set(Init, Bound, nullptr, -1350, 0, TEXT("false"));
			auto* Update = GetEventExecutionEntry(G, TEXT("BlueprintUpdateAnimation"), FVector2D(-2400, Y + 240), R);
			auto* Entry = If(Update, Get(Bound, -1500, 490), -1180, 240, false);
			auto* PC = P(Call(UGameplayStatics::StaticClass(), TEXT("GetPlayerController"), -1170, 690));
			auto* Player = P(Call(UGameplayStatics::StaticClass(), TEXT("GetPlayerPawn"), -1170, 880));
			auto* Owner = P(Call(UAnimInstance::StaticClass(), TEXT("GetOwningActor"), -1170, 1100));
			Entry = If(Entry, Valid(Owner, -1120, 1400), -960, 240);
			auto* Match = Math(TEXT("EqualEqual_ObjectObject"), Player, Owner, -810, 920);
			Entry = If(Entry, Valid(PC, -810, 700), -720, 240);
			Entry = If(Entry, Valid(Player, -810, 520), -440, 240);
			Entry = If(Entry, Match, -170, 240);
			Entry = Set(Entry, Bound, nullptr, 100, 240, TEXT("true"));
			SPPlotClock::Attach(BP, Entry, PC, Nodes, FVector2D(430, Y + 240), R);
		}

		struct FMatchLoop
		{
			UEdGraphPin* Actor;
			UEdGraphPin* Body;
			UEdGraphPin* Matched;
			UEdGraphPin* Completed;
			UEdGraphPin* Unavailable;
		};

		UK2Node_ClassDynamicCast* ResolveClass(UEdGraphPin* Start, const TCHAR* ClassPath, UClass* Base, int X, int Row)
		{
			auto* Path = Call(UKismetSystemLibrary::StaticClass(), TEXT("MakeSoftClassPath"), X - 970, Row + 1040);
			SetDefaultValue(P(Path, TEXT("PathString")), ClassPath);
			auto* Soft = Call(UKismetSystemLibrary::StaticClass(), TEXT("Conv_SoftClassPathToSoftClassRef"), X - 610, Row + 1040);
			Wire(P(Path), Soft, TEXT("SoftClassPath"));
			auto* Resolve = Call(UKismetSystemLibrary::StaticClass(), TEXT("Conv_SoftClassReferenceToClass"), X - 240, Row + 1040);
			Wire(P(Soft), Resolve, TEXT("SoftClass"));
			return CastTo<UK2Node_ClassDynamicCast>(Start, P(Resolve), Base, X, Row);
		}

		FMatchLoop MatchingBodies(UEdGraphPin* Start, const TCHAR* ClassPath)
		{
			auto* Plot = ResolveClass(Start, ClassPath, AActor::StaticClass(), 710, 0);
			auto* Actors = Call(UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), 1060, 0);
			Wire(Plot->GetValidCastPin(), Actors, K::PN_Execute);
			Wire(Plot->GetCastResultPin(), Actors, TEXT("ActorClass"));
			auto* Outer = Each(P(Actors, K::PN_Then), P(Actors, TEXT("OutActors")), 1480, 0);
			auto* Actor = P(Outer, TEXT("Array Element"));
			auto* Components = Call(AActor::StaticClass(), TEXT("K2_GetComponentsByClass"), 1770, 400, Actor);
			GetDefault<K>()->TrySetDefaultObject(*P(Components, TEXT("ComponentClass")), USkeletalMeshComponent::StaticClass());
			auto* Inner = Each(P(Outer, TEXT("LoopBody")), P(Components), 2200, 0);
			auto* Body = P(Inner, TEXT("Array Element"));
			auto* Exec = If(P(Inner, TEXT("LoopBody")), Valid(Body, 2450, 240), 2700, 0);
			auto* Owner = P(Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), 2320, 820));
			auto* Asset = P(Call(USkeletalMeshComponent::StaticClass(), TEXT("GetSkeletalMeshAsset"), 2670, 790, Owner));
			auto* Other = P(Call(USkeletalMeshComponent::StaticClass(), TEXT("GetSkeletalMeshAsset"), 2670, 520, Body));
			auto* Match = Math(TEXT("EqualEqual_ObjectObject"), Asset, Other, 2990, 630);
			Exec = If(Exec, Math(TEXT("BooleanAND"), Match, Valid(Asset, 2990, 950), 3280, 620), 3390, 0);
			return {Actor, Body, Exec, P(Outer, TEXT("Completed")), Plot->GetInvalidCastPin()};
		}

		UEdGraphPin* Showing(UEdGraphPin* Actor, UEdGraphPin* Body, int32 X)
		{
			// Never use a recently-rendered timestamp alone. It can stay true
			// indefinitely on a suspended actor after the camera cuts away.
			auto* Hidden = Keep(SpawnVariableGet(G, TEXT("bHidden"), AActor::StaticClass(), FVector2D(X, Y + 1470)));
			Connect(Actor, FindSelfPin(Hidden), R, TEXT("Plot actor hidden"));
			auto* Visible = P(Call(USceneComponent::StaticClass(), TEXT("IsVisible"), X, 1730, Body));
			auto* InGame = Keep(SpawnVariableGet(G, TEXT("bHiddenInGame"), USceneComponent::StaticClass(), FVector2D(X, Y + 1900)));
			Connect(Body, FindSelfPin(InGame), R, TEXT("Plot component hidden"));
			auto* Suppressed = Math(TEXT("BooleanOR"), P(Hidden, TEXT("bHidden")), P(InGame, TEXT("bHiddenInGame")), X + 340, 1530);
			auto* Recent = Call(UPrimitiveComponent::StaticClass(), TEXT("WasRecentlyRendered"), X + 340, 1950, Body);
			SetDefaultValue(P(Recent, TEXT("Tolerance")), TEXT("0.2"));
			auto* Rendered = Math(TEXT("BooleanAND"), Visible, P(Recent), X + 710, 1890);
			auto* Allowed = Math(TEXT("Not_PreBool"), Suppressed, nullptr, X + 710, 1530);
			return Math(TEXT("BooleanAND"), Allowed, Rendered, X + 990, 1620);
		}

		UK2Node_ExecutionSequence* RegisterBody(UEdGraphPin* Exec, UEdGraphPin* Body, int32 Branches)
		{
			auto* Add = ArrayOp(TEXT("Array_AddUnique"), Found, 3710, 0);
			Wire(Exec, Add, K::PN_Execute);
			Wire(Body, Add, TEXT("NewItem"));
			Exec = Set(P(Add, K::PN_Then), Mesh, Body, 4050, 0);
			return Seq(Exec, 4320, 0, Branches);
		}

		UEdGraphPin* NeedsUpdate(UEdGraphPin* Body)
		{
			auto* Has = ArrayOp(TEXT("Array_Contains"), Registered, 4610, 430);
			Wire(Body, Has, TEXT("ItemToFind"));
			auto* NewlyAdded = Math(TEXT("Not_PreBool"), P(Has), nullptr, 4920, 430);
			return Math(TEXT("BooleanOR"), NewlyAdded, Get(Dirty, 4900, 700), 5240, 480);
		}

		// Run before PlotActor commits Found and clears Dirty. Only a visible NPC
		// stays registered, so a returning component receives fresh material overrides.
		// Never nominate an NPC for input, even if there are no dialogue actors.
		void SceneNPCs(UEdGraphPin* Start)
		{
			const auto Loop = MatchingBodies(Start, TEXT("/Script/SPGameFramework.SceneNPCActor"));
			auto* Visible = If(Loop.Matched, Showing(Loop.Actor, Loop.Body, 2700), 3690, 1270);
			auto* Dispatch = RegisterBody(Visible, Loop.Body, 2);
			Invoke(If(Dispatch->GetThenPinGivenIndex(0), NeedsUpdate(Loop.Body), 5600, 0), Effects, 5900, 0);
			Invoke(Dispatch->GetThenPinGivenIndex(1), Slots, 4630, 920);
		}

		// A companion keeps its initialized post-process instance but the game
		// disables its animation updates and can remove the player's original pawn.
		// The timer is local to this instance. It never binds a controller clock.
		void BuildFollow()
		{
			auto* Event = Keep(SpawnCustomEvent(G, FollowTick, FVector2D(-2630, Y + 780)));
			auto* Actor = P(Call(UAnimInstance::StaticClass(), TEXT("GetOwningActor"), -2590, 430));
			auto* Body = P(Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), -2560, 1160));
			auto* Init = GetEventExecutionEntry(G, TEXT("BlueprintInitializeAnimation"), FVector2D(-3020, Y), R);
			auto* Character = CastTo<UK2Node_DynamicCast>(Init, Actor, ACharacter::StaticClass(), -2130, 0);
			auto* First = Set(Character->GetValidCastPin(), Dirty, nullptr, -1730, 0, TEXT("true"));
			auto* Timer = Call(UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimerDelegate"), -1180, 0);
			Wire(First, Timer, K::PN_Execute);
			Wire(P(Event, UK2Node_Event::DelegateOutputName), Timer, TEXT("Delegate"));
			SetDefaultValue(P(Timer, TEXT("Time")), TEXT("0.1"));
			SetDefaultValue(P(Timer, TEXT("bLooping")), TEXT("false"));

			// A stale callback must not update a recycled character or mesh.
			auto* Exec = If(P(Event, K::PN_Then), Valid(Actor, -2250, 600), -2080, 780);
			Exec = If(Exec, Valid(Body, -2240, 1190), -1810, 780);
			auto* Current = P(Call(USkeletalMeshComponent::StaticClass(), TEXT("GetPostProcessInstance"), -1800, 1370, Body));
			auto* Self = Keep(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Self>(G, FVector2D(-1710, Y + 1580), EK2NewNodeFlags::None));
			Exec = If(Exec, Math(TEXT("EqualEqual_ObjectObject"), Current, P(Self, K::PN_Self), -1430, 1290), -1460, 780);
			auto* Player = P(Call(UGameplayStatics::StaticClass(), TEXT("GetPlayerPawn"), -1320, 1570));
			Exec = If(Exec, Math(TEXT("NotEqual_ObjectObject"), Actor, Player, -970, 1410), -1100, 780);
			Exec = If(Exec, Get(Bound, -780, 1110), -730, 780, false);

			// The follow component can be attached after the body is initialized.
			// Retry briefly during spawn, then renew only for a marked companion.
			auto* Class = ResolveClass(Exec, TEXT("/Script/SPGameFramework.SPFollowAnimationComponent"),
				UActorComponent::StaticClass(), 240, 780);
			auto* Find = Call(AActor::StaticClass(), TEXT("GetComponentByClass"), 720, 1150, Actor);
			Wire(Class->GetCastResultPin(), Find, TEXT("ComponentClass"));
			auto* Follows = Valid(P(Find), 1050, 1140);
			auto* Age = P(Call(AActor::StaticClass(), TEXT("GetGameTimeSinceCreation"), 650, 1590, Actor));
			auto* Spawning = Call(UKismetMathLibrary::StaticClass(), TEXT("Less_DoubleDouble"), 1040, 1550);
			Wire(Age, Spawning, TEXT("A"));
			SetDefaultValue(P(Spawning, TEXT("B")), TEXT("3.0"));
			auto* Continue = Math(TEXT("BooleanOR"), Follows, P(Spawning), 1360, 1320);
			auto* Check = Seq(Class->GetValidCastPin(), 900, 780);
			Wire(If(Check->GetThenPinGivenIndex(0), Continue, 1450, 380), Timer, K::PN_Execute);
			Exec = If(Check->GetThenPinGivenIndex(1), Follows, 1650, 780);
			auto* Disabled = P(Call(USkeletalMeshComponent::StaticClass(), TEXT("GetDisablePostProcessBlueprint"), 1850, 1130, Body));
			Exec = If(Exec, Disabled, 2010, 780);

			// Replay the proxy's own resolved choices. Hidden companions keep their
			// material refresh pending and never force an actor or component visible.
			auto* Visible = Keep(SpawnBranch(G, FVector2D(3340, Y + 780)));
			Wire(Exec, Visible, K::PN_Execute);
			Wire(Showing(Actor, Body, 2230), Visible, K::PN_Condition);
			Set(P(Visible, K::PN_Else), Dirty, nullptr, 3700, 1240, TEXT("true"));
			Exec = Set(P(Visible, K::PN_Then), Mesh, Body, 3660, 780);
			auto* Dispatch = Seq(Exec, 4010, 780, 3);
			auto* Changed = If(Dispatch->GetThenPinGivenIndex(0), Get(Dirty, 4250, 690), 4430, 400);
			Set(Invoke(Changed, Effects, 4770, 400), Dirty, nullptr, 5120, 400, TEXT("false"));
			Invoke(Dispatch->GetThenPinGivenIndex(1), Slots, 4440, 930);
			Set(Dispatch->GetThenPinGivenIndex(2), Mesh, nullptr, 4450, 1340);
		}

		void BuildScan(UEdGraphPin* Start)
		{
			// Refresh membership separately from input. Keep invisible dialogue
			// preloads in the target list but never unhide the actor for them.
			auto* Time = P(Call(UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds"), -1420, 400));
			auto* Due = Math(TEXT("GreaterEqual_DoubleDouble"), Time, Get(NextScan, -1420, 610), -1100, 520);
			auto* Refresh = Math(TEXT("BooleanOR"), Due, Get(Dirty, -1100, 760), -780, 550);
			auto* Exec = If(Start, Refresh, -630, 0);
			auto* After = Call(UKismetMathLibrary::StaticClass(), TEXT("Add_DoubleDouble"), -570, 350);
			Wire(Time, After, TEXT("A"));
			SetDefaultValue(P(After, TEXT("B")), TEXT("0.08"));
			Exec = Set(Exec, NextScan, P(After), -300, 0);
			Exec = Set(Exec, Candidate, nullptr, 10, 0);
			auto* Clear = ArrayOp(TEXT("Array_Clear"), Found, 300, 0);
			Wire(Exec, Clear, K::PN_Execute);
			const auto Loop = MatchingBodies(P(Clear, K::PN_Then), TEXT("/Script/SPGameFramework.PlotActor"));
			auto* Body = Loop.Body;
			auto* Dispatch = RegisterBody(Loop.Matched, Body, 3);
			auto* Changed = NeedsUpdate(Body);
			Exec = If(Dispatch->GetThenPinGivenIndex(0), Showing(Loop.Actor, Body, 4420), 5550, 1270);
			// Multiple doubles can be visible together. Select one input owner
			// while still applying the same choices to every matching component.
			Exec = If(Exec, Valid(Get(Candidate, 5550, 1690), 5830, 1660), 5900, 1270, false);
			Set(Exec, Candidate, Body, 6210, 1270);
			auto* ThisCandidate = Math(TEXT("EqualEqual_ObjectObject"), Get(Candidate, 5250, 890), Body, 5620, 800);
			auto* Switched = Math(TEXT("NotEqual_ObjectObject"), Get(Target, 5250, 260), Body, 5620, 350);
			auto* Reveal = Math(TEXT("BooleanAND"), ThisCandidate, Switched, 5970, 520);
			auto* NeedsEffects = Math(TEXT("BooleanOR"), Changed, Reveal, 6250, 340);
			Invoke(If(Dispatch->GetThenPinGivenIndex(1), NeedsEffects, 6520, 0), Effects, 6830, 0);
			Invoke(Dispatch->GetThenPinGivenIndex(2), Slots, 4630, 920);

			// Update active input only after scanning all components. Release old
			// references in one pass, including when all actors have disappeared.
			auto* Commit = Keep(SpawnVariableSet(G, Registered, nullptr, FVector2D(1940, Y + 2390)));
			Wire(Loop.Completed, Commit, K::PN_Execute);
			Wire(Loop.Unavailable, Commit, K::PN_Execute);
			Wire(Get(Found, 1650, 2540), Commit, Registered);
			Exec = Set(P(Commit, K::PN_Then), Mesh, nullptr, 2290, 2390);
			Exec = Set(Exec, Dirty, nullptr, 2610, 2390, TEXT("false"));
			auto* NewTarget = Get(Candidate, 2730, 2770);
			auto* Live = Valid(NewTarget, 3080, 2770);
			auto* Switch = Seq(Exec, 3020, 2390);
			auto* WasOpen = If(Switch->GetThenPinGivenIndex(0), Get(Active, 3120, 3000), 3410, 2190);
			Invoke(If(WasOpen, Live, 3720, 2190, false), Exit, 4020, 2190);
			Exec = Set(Switch->GetThenPinGivenIndex(1), Target, NewTarget, 3450, 2500);
			Set(Exec, Active, Live, 3800, 2500);
		}

		void Build()
		{
			Bind();
			if (!R.Errors.IsEmpty()) return;
			Y += 2000;
			auto* Exec = P(FindEvent(G, Tick), K::PN_Then);
			auto* Owner = P(Call(UAnimInstance::StaticClass(), TEXT("GetOwningComponent"), -2780, 380));
			Exec = If(Exec, Valid(Owner, -2450, 420), -2370, 0);
			auto* PP = P(Call(USkeletalMeshComponent::StaticClass(), TEXT("GetPostProcessInstance"), -2320, 710, Owner));
			auto* Self =
			    Keep(FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Self>(G, FVector2D(-2270, Y + 960), EK2NewNodeFlags::None));
			auto* Current = Math(TEXT("EqualEqual_ObjectObject"), PP, P(Self, K::PN_Self), -1980, 630);
			Exec = If(Exec, Current, -1990, 0);
			auto* Frame = Seq(Exec, -1650, 0);
			BuildScan(Frame->GetThenPinGivenIndex(0));
			Invoke(If(Frame->GetThenPinGivenIndex(1), Valid(Get(Target, -1130, 3250), -900, 3250), -610, 3040), Input, -300, 3040);
		}
	};

	static bool InstallFollow(UAnimBlueprint* BP, UEdGraphNode_Comment* Driver, FSPBlueprintToggleGeneratorResult& Result)
	{
		auto* Graph = Driver->GetGraph();
		if (FindEvent(Graph, FollowTick) || !FindEvent(Graph, Effects) || !FindEvent(Graph, Slots))
		{
			Result.Errors.Add(TEXT("Cannot install companion visibility. Check SP_FollowTick, SP_PlotEffects and SP_PlotSlots."));
			return false;
		}
		const int32 Y = FindNextLayoutBaseY(Graph);
		FBuilder B{Graph, BP, Result, {}, nullptr, Y};
		B.BuildFollow();
		auto* Box = SpawnCommentBox(Graph, TEXT("SP Follow Companion"), FVector2D(-2870, Y - 180),
			FVector2D(8730, 2670), FLinearColor(.04f, .17f, .21f));
		if (!Box) Result.Errors.Add(TEXT("Cannot create the companion visibility comment box."));
		if (!Result.Errors.IsEmpty())
		{
			if (Box) Graph->RemoveNode(Box);
			for (auto* Node : B.Nodes) Graph->RemoveNode(Node);
			return false;
		}
		AddNodesToComment(Box, B.Nodes);
		Driver->Modify();
		Driver->NodeComment = Label;
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		return true;
	}

	// Fresh graphs and upgrades share this insertion point. Preserve the existing
	// clock, panel and effect listeners. Comment membership is not serialized,
	// so identify the Found.Clear -> PlotActor cast edge by its pins.
	static bool InstallSceneNPCs(UAnimBlueprint* BP, UEdGraphNode_Comment* Driver, UEdGraph* ForEach, FSPBlueprintToggleGeneratorResult& Result)
	{
		auto* Graph = Driver->GetGraph();
		UEdGraphPin* Start = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			auto* Clear = Cast<UK2Node_CallArrayFunction>(Node);
			if (!Clear || Clear->FunctionReference.GetMemberName() != TEXT("Array_Clear")) continue;
			auto* Array = Clear->FindPin(TEXT("TargetArray"));
			if (!Array || Array->LinkedTo.Num() != 1) continue;
			auto* Source = Cast<UK2Node_VariableGet>(Array->LinkedTo[0]->GetOwningNode());
			if (!Source || Source->VariableReference.GetMemberName() != Found) continue;
			auto* Then = Clear->FindPin(K::PN_Then);
			if (!Then || Then->LinkedTo.Num() != 1 || !Then->LinkedTo[0]->GetOwningNode()->IsA<UK2Node_ClassDynamicCast>()) continue;
			if (Start)
			{
				Result.Errors.Add(TEXT("Multiple plot scan entry points. Cannot safely upgrade the plot driver."));
				return false;
			}
			Start = Then;
		}
		if (!Start || !FindEvent(Graph, Effects) || !FindEvent(Graph, Slots))
		{
			Result.Errors.Add(TEXT("The v1 plot driver is incomplete. Restore its generated scan and projection events before upgrading."));
			return false;
		}

		auto* Dialogue = Start->LinkedTo[0];
		const int32 Y = FindNextLayoutBaseY(Graph);
		FBuilder B{Graph, BP, Result, {}, ForEach, Y};
		auto* Passes = B.Keep(SpawnSequence(Graph, FVector2D(230, Y), 2));
		if (!Passes) return false;
		B.SceneNPCs(Passes->GetThenPinGivenIndex(0));
		auto* Box = SpawnCommentBox(Graph, TEXT("SP Scene NPCs"), FVector2D(-500, Y - 180),
			FVector2D(7000, 2630), FLinearColor(.04f, .17f, .21f));
		if (!Box) Result.Errors.Add(TEXT("Cannot create the scene NPC comment box."));
		if (Box && Result.Errors.IsEmpty())
		{
			Start->GetOwningNode()->Modify();
			Dialogue->GetOwningNode()->Modify();
			Start->BreakLinkTo(Dialogue);
			B.Wire(Start, Passes, K::PN_Execute);
			Connect(Passes->GetThenPinGivenIndex(1), Dialogue, Result, TEXT("Continue dialogue scan"));
		}
		if (!Result.Errors.IsEmpty())
		{
			if (Box) Graph->RemoveNode(Box);
			for (auto* Node : B.Nodes) Graph->RemoveNode(Node);
			Connect(Start, Dialogue, Result, TEXT("Restore dialogue scan"));
			return false;
		}
		AddNodesToComment(Box, B.Nodes);
		Driver->Modify();
		Driver->NodeComment = SceneLabel;
		return InstallFollow(BP, Driver, Result);
	}

	bool Install(UAnimBlueprint* BP, FSPBlueprintToggleGeneratorResult& Result)
	{
		if (!BP || !FSPSlotVisibility::PreviewMesh(BP)) return false;
		auto* Graph = FBlueprintEditorUtils::FindEventGraph(BP);
		if (!Graph) return false;
		UEdGraphNode_Comment* Legacy = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			auto* Box = Cast<UEdGraphNode_Comment>(Node);
			if (!Box) continue;
			if (Box->NodeComment == Label && FindEvent(Graph, Tick) && FindEvent(Graph, FollowTick)) return true;
			if (Box->NodeComment == SceneLabel && FindEvent(Graph, Tick)) return InstallFollow(BP, Box, Result);
			if (Box->NodeComment == LegacyLabel && FindEvent(Graph, Tick)) Legacy = Box;
		}
		auto* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
		UEdGraph* Loop = nullptr;
		if (Macros)
			for (UEdGraph* Macro : Macros->MacroGraphs)
				if (Macro && Macro->GetFName() == TEXT("ForEachLoop")) Loop = Macro;
		if (!Loop)
		{
			Result.Errors.Add(TEXT("StandardMacros.ForEachLoop is required for plot support."));
			return false;
		}
		if (Legacy) return InstallSceneNPCs(BP, Legacy, Loop, Result);
		for (FName Name : {Tick, Input, Exit, Effects, Slots})
		{
			if (FindEvent(Graph, Name))
			{
				Result.Errors.Add(FString::Printf(TEXT("Plot event name %s is in use."), *Name.ToString()));
				return false;
			}
		}
		FEdGraphPinType Object;
		Object.PinCategory = K::PC_Object;
		Object.PinSubCategoryObject = USkeletalMeshComponent::StaticClass();
		FEdGraphPinType Array = Object;
		Array.ContainerType = EPinContainerType::Array;
		FEdGraphPinType Bool;
		Bool.PinCategory = K::PC_Boolean;
		FEdGraphPinType Number;
		Number.PinCategory = K::PC_Real;
		Number.PinSubCategory = K::PC_Double;
		auto Add = [&](FName Name, const FEdGraphPinType& Type)
		{
			if (!FBlueprintEditorUtils::AddMemberVariable(BP, Name, Type))
				Result.Errors.Add(FString::Printf(TEXT("Cannot add plot variable %s."), *Name.ToString()));
		};
		for (auto Name : {Target, Mesh, Candidate})
			Add(Name, Object);
		for (auto Name : {Registered, Found})
			Add(Name, Array);
		for (auto Name : {Dirty, Active, Bound})
			Add(Name, Bool);
		Add(NextScan, Number);
		if (!Result.Errors.IsEmpty()) return false;
		const int32 Y = FindNextLayoutBaseY(Graph);
		FBuilder B{Graph, BP, Result, {}, Loop, Y};
		int32 Row = 0;
		for (FName Name : {Input, Exit, Effects, Slots, Tick})
		{
			const int32 X = Name == Tick ? -2750 : 3150;
			const int32 Offset = Name == Tick ? 2000 : Row++ * 400;
			auto* Event = B.Keep(SpawnCustomEvent(Graph, Name, FVector2D(X, Y + Offset)));
			if (Name != Tick) B.Seq(B.P(Event, K::PN_Then), X + 320, Offset);
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		B.Build();
		if (!Result.Errors.IsEmpty()) return false;
		auto* Box = SpawnCommentBox(Graph, LegacyLabel, FVector2D(-3000, Y - 180), FVector2D(10500, 5820), FLinearColor(.04f, .17f, .21f));
		if (!Box)
		{
			Result.Errors.Add(TEXT("Cannot create the plot driver comment box."));
			return false;
		}
		AddNodesToComment(Box, B.Nodes);
		return InstallSceneNPCs(BP, Box, Loop, Result);
	}

	void AddSavePackage(UBlueprint* BP, TArray<UPackage*>& Packages)
	{
		if (auto* Clock = SPPlotClock::Find(Cast<UAnimBlueprint>(BP))) Packages.AddUnique(Clock->GetOutermost());
	}
} // namespace SPPlotDriver
