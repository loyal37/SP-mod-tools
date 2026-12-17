// Exercise generated Blueprint pins on isolated templates. No game assets or running world required.
#include "SPSlotVisibility.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "SPPlotClock.h"
#include "SPPlotDriver.h"
#include "Animation/SkeletalMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "SPSlotVisibilitySource.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/LatentActionManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Factories/AnimBlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/SaveGame.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Message.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace SPSlotVisibilityTests
{
	using EMode = ESPSlotVisibilityMode;

	struct FFixture
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SPSlotVisibility_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		TStrongObjectPtr<USkeletalMesh> Mesh{ NewObject<USkeletalMesh>(Package, TEXT("SK_Slots"), RF_Public | RF_Transactional) };
		TStrongObjectPtr<UAnimBlueprint> Anim;

		FFixture()
		{
			Package->SetFlags(RF_Transient);
			for (const FName Name : TArray<FName>{TEXT("Original"), TEXT("Body"), TEXT("Dress")})
			{
				Mesh->GetMaterials().AddDefaulted_GetRef().MaterialSlotName = Name;
			}
			UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
			Factory->ParentClass = UAnimInstance::StaticClass();
			Factory->bTemplate = true;
			Anim.Reset(Cast<UAnimBlueprint>(Factory->FactoryCreateNew(
				UAnimBlueprint::StaticClass(), Package, TEXT("ABP_Slots"), RF_Public | RF_Transactional, nullptr, GWarn)));
			if (Anim.IsValid())
			{
				Anim->SetPreviewMesh(Mesh.Get(), false);
			}
		}

		~FFixture()
		{
			Package->SetDirtyFlag(false);
		}
	};

	// The original toggle calls keep numeric IDs. Only the correction pass looks the
	// slot up by name. Both its visibility query and write must use that same slot.
	struct FCalls
	{
		int32 Original = 0;
		int32 InstanceChecks = 0;
		int32 PostProcessQueries = 0;
		int32 PostProcessWrites = 0;
		int32 BodyWrites = 0;
		TArray<FName> Queries;
		TMap<FName, const UK2Node_CallFunction*> Writes;
		TSet<FName> PlotWrites;
		TSet<FName> PlotQueries;
	};

	static FCalls Inspect(FAutomationTestBase& Test, UAnimBlueprint* Anim)
	{
		FCalls Out;
		TArray<UEdGraph*> Graphs;
		Anim->GetAllGraphs(Graphs);
		for (UEdGraph* Graph : Graphs)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
				if (!Call)
				{
					continue;
				}
				const FName Function = Call->FunctionReference.GetMemberName();
				if (Function == TEXT("GetPostProcessInstance"))
				{
					++Out.InstanceChecks;
					continue;
				}
				if (Function == TEXT("SetVisibility"))
				{
					++Out.BodyWrites;
					const UEdGraphPin* Visible = Call->FindPin(TEXT("bNewVisibility"));
					const UEdGraphPin* Propagate = Call->FindPin(TEXT("bPropagateToChildren"));
					const UEdGraphPin* Exec = Call->FindPin(UEdGraphSchema_K2::PN_Execute);
					Test.TestTrue(TEXT("Recovery only restores visibility"),
						Visible && Visible->LinkedTo.IsEmpty() && Visible->DefaultValue.ToBool());
					Test.TestTrue(TEXT("Recovery preserves child visibility"),
						Propagate && Propagate->LinkedTo.IsEmpty() && Propagate->DefaultValue.Equals(TEXT("false"), ESearchCase::IgnoreCase));
					Test.TestTrue(TEXT("Recovery setter has an execution path"), Exec && !Exec->LinkedTo.IsEmpty());
					continue;
				}
				if (Function == TEXT("GetDisablePostProcessBlueprint"))
				{
					// Keyboard and follow guards also read this flag independently.
					if (Node->NodeComment == TEXT("SP Slot Visibility (generated)")) ++Out.PostProcessQueries;
					continue;
				}
				if (Function == TEXT("SetDisablePostProcessBlueprint"))
				{
					++Out.PostProcessWrites;
					const UEdGraphPin* Disable = Call->FindPin(TEXT("bInDisablePostProcess"));
					const UEdGraphPin* Exec = Call->FindPin(UEdGraphSchema_K2::PN_Execute);
					Test.TestTrue(TEXT("Formation setter enables post-processing"),
						Disable && Disable->LinkedTo.IsEmpty() && Disable->DefaultValue.Equals(TEXT("false"), ESearchCase::IgnoreCase));
					Test.TestTrue(TEXT("Formation setter has an execution path"), Exec && !Exec->LinkedTo.IsEmpty());
					continue;
				}
				const bool bWrite = Function == TEXT("ShowMaterialSection");
				if (!bWrite && Function != TEXT("IsMaterialSectionShown"))
				{
					continue;
				}
				const UEdGraphPin* ID = Call->FindPin(TEXT("MaterialID"));
				if (bWrite && ID && ID->LinkedTo.IsEmpty())
				{
					++Out.Original;
					continue;
				}
				const UK2Node_CallFunction* Lookup = ID && ID->LinkedTo.Num() == 1
					? Cast<UK2Node_CallFunction>(ID->LinkedTo[0]->GetOwningNode()) : nullptr;
				const UEdGraphPin* Name = Lookup ? Lookup->FindPin(TEXT("MaterialSlotName")) : nullptr;
				if (!Test.TestTrue(TEXT("Dynamic MaterialID comes from GetMaterialIndex"),
					Name && Lookup->FunctionReference.GetMemberName() == TEXT("GetMaterialIndex")))
				{
					continue;
				}
				const FName Slot(*Name->DefaultValue);
				const auto* Receiver = Lookup->FindPin(UEdGraphSchema_K2::PN_Self);
				const auto* Getter = Receiver && Receiver->LinkedTo.Num() == 1
					? Cast<UK2Node_VariableGet>(Receiver->LinkedTo[0]->GetOwningNode()) : nullptr;
				if (Getter && Getter->VariableReference.GetMemberName() == SPPlotDriver::Mesh)
				{
					auto& Calls = bWrite ? Out.PlotWrites : Out.PlotQueries;
					Test.TestFalse(TEXT("One plot call of each kind per slot"), Calls.Contains(Slot));
					Calls.Add(Slot);
					continue;
				}
				if (bWrite)
				{
					Test.TestFalse(TEXT("Only one dynamic write per slot on LOD 0"), Out.Writes.Contains(Slot));
					Out.Writes.Add(Slot, Call);
					const UEdGraphPin* Section = Call->FindPin(TEXT("SectionIndex"));
					Test.TestTrue(TEXT("A dynamic material ID bypasses LOD section remapping"),
						Section && Section->LinkedTo.IsEmpty() && Section->DefaultValue == TEXT("-1"));
				}
				else
				{
					Out.Queries.Add(Slot);
				}
			}
		}
		return Out;
	}

	static const UEdGraphNode* InputSource(const UEdGraphPin* Pin)
	{
		return Pin && Pin->LinkedTo.Num() == 1 ? Pin->LinkedTo[0]->GetOwningNode() : nullptr;
	}

	// Inspect the synchronization write itself. The original tree write changes
	// on every tree edit even if the synchronization graph has gone stale.
	static bool CheckDressPath(FAutomationTestBase& Test, UAnimBlueprint* Anim, int32 InnerOption)
	{
		const FCalls Calls = Inspect(Test, Anim);
		const UK2Node_CallFunction* Write = Calls.Writes.FindRef(TEXT("Dress"));
		const auto* And = Write ? Cast<UK2Node_CallFunction>(InputSource(Write->FindPin(TEXT("bShow")))) : nullptr;
		if (!Test.TestTrue(TEXT("Dress sync combines the path with AND"),
			And && And->FunctionReference.GetMemberName() == TEXT("BooleanAND")))
		{
			return false;
		}
		TMap<FName, FString> Options;
		for (const UEdGraphPin* Pin : And->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Input || Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Boolean)
			{
				continue;
			}
			const auto* Equal = Cast<UK2Node_CallFunction>(InputSource(Pin));
			const auto* Variable = Equal ? Cast<UK2Node_VariableGet>(InputSource(Equal->FindPin(TEXT("A")))) : nullptr;
			const UEdGraphPin* Option = Equal ? Equal->FindPin(TEXT("B")) : nullptr;
			if (!Test.TestTrue(TEXT("Each sync path step compares a variable with a constant"),
				Variable && Option && Option->LinkedTo.IsEmpty() && Equal->FunctionReference.GetMemberName() == TEXT("EqualEqual_IntInt")))
			{
				return false;
			}
			Options.Add(Variable->GetVarName(), Option->DefaultValue);
		}
		Test.TestEqual(TEXT("Dress sync retains both steps"), Options.Num(), 2);
		Test.TestEqual(TEXT("Dress sync retains the parent option"), Options.FindRef(TEXT("OuterState")), FString(TEXT("1")));
		Test.TestEqual(TEXT("Dress sync uses the current child option"), Options.FindRef(TEXT("InnerState")), FString::FromInt(InnerOption));
		return !Test.HasAnyErrors();
	}

	static bool CheckGraph(FAutomationTestBase& Test, UAnimBlueprint* Anim,
		const TArray<FSPSlotVisibilityRule>& Rules, int32 ExpectedOriginalCalls)
	{
		FString Error;
		Test.TestTrue(TEXT("Visibility Blueprint compiles"), Anim->Status != BS_Error);
		TArray<FSPSlotVisibilityRule> Saved;
		if (!FSPSlotVisibility::Read(Anim, Saved, Error))
		{
			Test.AddError(TEXT("Read failed: ") + Error);
			return false;
		}
		const FCalls Calls = Inspect(Test, Anim);
		const auto Managed = Rules.FilterByPredicate([](const FSPSlotVisibilityRule& Rule) { return Rule.Mode != EMode::Game; });
		const int32 ExpectedFormation = Managed.IsEmpty() ? 0 : 1;
		const int32 ExpectedRecovery = Managed.ContainsByPredicate([](const FSPSlotVisibilityRule& Rule)
		{
			return Rule.Mode == EMode::AlwaysShow || Rule.Mode == EMode::FollowToggle;
		}) ? 1 : 0;
		const bool bDriver = SPPlotClock::Find(Anim) != nullptr;
		const bool bFollow = Anim->GeneratedClass && Anim->GeneratedClass->FindFunctionByName(TEXT("SP_FollowTick"));
		Test.TestEqual(TEXT("Each component guard checks its active instance"), Calls.InstanceChecks,
			ExpectedFormation + ExpectedRecovery + int32(bDriver) + int32(bFollow));
		Test.TestEqual(TEXT("Plot writes have matching queries"), Calls.PlotWrites.Num(), Calls.PlotQueries.Num());
		for (const FName Slot : Calls.PlotWrites)
		{
			Test.TestTrue(TEXT("Plot query matches plot slot"), Calls.PlotQueries.Contains(Slot));
		}
		if (bDriver)
		{
			for (const FSPSlotVisibilityRule& Rule : Managed)
			{
				Test.TestTrue(TEXT("Each explicit rule is projected"), Calls.PlotWrites.Contains(Rule.SlotName));
			}
		}
		Test.TestEqual(TEXT("Each component guard checks post-processing"), Calls.PostProcessQueries, ExpectedFormation + ExpectedRecovery);
		Test.TestEqual(TEXT("Showable slots share one body recovery"), Calls.BodyWrites, ExpectedRecovery);
		Test.TestEqual(TEXT("Managed slots share one formation fix"), Calls.PostProcessWrites, ExpectedFormation);
		Test.TestEqual(TEXT("Original toggle writes survive"), Calls.Original, ExpectedOriginalCalls);
		Test.TestEqual(TEXT("One saved entry per managed slot"), Saved.Num(), Managed.Num());
		Test.TestEqual(TEXT("One query per managed slot on LOD 0"), Calls.Queries.Num(), Managed.Num());
		Test.TestEqual(TEXT("One write per managed slot on LOD 0"), Calls.Writes.Num(), Managed.Num());
		for (const FSPSlotVisibilityRule& Rule : Managed)
		{
			Test.TestTrue(TEXT("Read preserves slot name, ID and mode"), Saved.ContainsByPredicate([&Rule](const FSPSlotVisibilityRule& Entry)
			{
				return Rule.SlotName == Entry.SlotName && Rule.MaterialID == Entry.MaterialID && Rule.Mode == Entry.Mode;
			}));
			Test.TestTrue(TEXT("Query and write target this slot"), Calls.Queries.Contains(Rule.SlotName) && Calls.Writes.Contains(Rule.SlotName));
		}
		return !Test.HasAnyErrors();
	}

	static bool ApplyAndCheck(FAutomationTestBase& Test, UAnimBlueprint* Anim,
		const TArray<FSPSlotVisibilityRule>& Rules, int32 ExpectedOriginalCalls)
	{
		FString Error;
		if (!FSPSlotVisibility::Apply(Anim, Rules, Error))
		{
			Test.AddError(TEXT("Apply failed: ") + Error);
			return false;
		}
		FKismetEditorUtilities::CompileBlueprint(Anim);
		return CheckGraph(Test, Anim, Rules, ExpectedOriginalCalls);
	}

	// A real material override makes effect dispatch observable separately from the slot pass.
	static bool AddMaterialProbe(FAutomationTestBase& Test, UEdGraph* Graph)
	{
		FSPBlueprintToggleGeneratorResult Result;
		auto* Effects = SPPlotDriver::Subscribe(Graph, SPPlotDriver::Effects);
		auto* Receiver = SPToggleGenerator::SpawnVariableGet(Graph, SPPlotDriver::Mesh, nullptr, FVector2D(7600, 240));
		auto* SetMaterial = SPToggleGenerator::SpawnCall(Graph, UPrimitiveComponent::StaticClass(), TEXT("SetMaterial"), FVector2D(8000, 0), Result);
		if (!Test.TestNotNull(TEXT("Effects entry"), Effects) || !Test.TestNotNull(TEXT("Receiver"), Receiver)
			|| !Test.TestNotNull(TEXT("Material setter"), SetMaterial)) return false;
		GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*SetMaterial->FindPin(TEXT("Material")), UMaterial::GetDefaultMaterial(MD_Surface));
		if (!SPToggleGenerator::Connect(Effects, SetMaterial->FindPin(UEdGraphSchema_K2::PN_Execute), Result, TEXT("Project material"))
			|| !SPToggleGenerator::Connect(Receiver->FindPin(SPPlotDriver::Mesh), SPToggleGenerator::FindSelfPin(SetMaterial), Result, TEXT("Material receiver")))
		{
			for (const FString& Reason : Result.Errors) Test.AddError(Reason);
			return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityRulesTest,
	"SP.BlueprintToggleTool.SlotVisibility.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityRulesTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestTrue(TEXT("Preview mesh"), FSPSlotVisibility::PreviewMesh(Anim) == Fixture.Mesh.Get()))
	{
		return false;
	}

	const TArray<FSPSlotVisibilityRule> Rules = { { TEXT("Body"), 1, EMode::AlwaysShow }, { TEXT("Dress"), 2, EMode::AlwaysHide } };
	if (!ApplyAndCheck(*this, Anim, Rules, 0))
	{
		return false;
	}
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Anim);
	if (!TestNotNull(TEXT("Event graph"), Graph))
	{
		return false;
	}
	UEdGraphNode_Comment* Box = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && Node->NodeComment.StartsWith(TEXT("SP Slot Visibility | ")))
		{
			Box = Cast<UEdGraphNode_Comment>(Node);
			break;
		}
	}
	if (!TestNotNull(TEXT("Generated visibility region"), Box))
	{
		return false;
	}
	// Same function as a generated node, but placed by the user inside the box.
	FSPBlueprintToggleGeneratorResult Result;
	UEdGraphNode* Manual = SPToggleGenerator::SpawnCall(Graph, UAnimInstance::StaticClass(), TEXT("GetOwningComponent"),
		FVector2D(Box->NodePosX + 150, Box->NodePosY + 150), Result);
	if (!TestNotNull(TEXT("Manual Blueprint node"), Manual))
	{
		return false;
	}
	Box->AddNodeUnderComment(Manual);
	const int32 NodeCount = Graph->Nodes.Num();
	for (const FSPSlotVisibilityRule& Invalid : TArray<FSPSlotVisibilityRule>{
		{ TEXT("Missing"), 99, EMode::AlwaysHide },
		{ TEXT("Dress"), 1, EMode::AlwaysShow },
		{ TEXT("Body"), 1, EMode::FollowToggle } })
	{
		FString Error;
		TestFalse(TEXT("Invalid slot or missing toggle is rejected"), FSPSlotVisibility::Apply(Anim, { Invalid }, Error));
		TestFalse(TEXT("Invalid rule has a diagnostic"), Error.IsEmpty());
		TestEqual(TEXT("Invalid rule does not replace the graph"), Graph->Nodes.Num(), NodeCount);
	}
	if (!ApplyAndCheck(*this, Anim, Rules, 0))
	{
		return false;
	}
	TestEqual(TEXT("Reapplying adds no duplicate nodes"), Graph->Nodes.Num(), NodeCount);
	TestTrue(TEXT("Reapplying preserves the manual node inside the region"), Graph->Nodes.Contains(Manual));
	return ApplyAndCheck(*this, Anim, {}, 0)
		&& TestTrue(TEXT("Clearing preserves the manual node"), Graph->Nodes.Contains(Manual));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityFormationTest,
	"SP.BlueprintToggleTool.SlotVisibility.Formation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityFormationTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !CheckGraph(*this, Anim, {}, 0))
	{
		return false;
	}
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Anim);
	if (!TestNotNull(TEXT("Event graph"), Graph))
	{
		return false;
	}
	FSPBlueprintToggleGeneratorResult Result;
	UEdGraphNode* Manual = SPToggleGenerator::SpawnCall(Graph, UAnimInstance::StaticClass(), TEXT("GetOwningComponent"),
		FVector2D(420, 0), Result);
	const TArray<FSPSlotVisibilityRule> Mixed = { { TEXT("Body"), 1, EMode::Game }, { TEXT("Dress"), 2, EMode::AlwaysHide } };
	if (!TestNotNull(TEXT("User-authored node"), Manual) || !ApplyAndCheck(*this, Anim, Mixed, 0))
	{
		return false;
	}
	const int32 NodeCount = Graph->Nodes.Num();
	if (!ApplyAndCheck(*this, Anim, Mixed, 0))
	{
		return false;
	}
	TestEqual(TEXT("Reapplying formation adds no duplicate nodes"), Graph->Nodes.Num(), NodeCount);
	const TArray<FSPSlotVisibilityRule> Reset = { { TEXT("Body"), 1, EMode::Game }, { TEXT("Dress"), 2, EMode::Game } };
	return ApplyAndCheck(*this, Anim, Reset, 0)
		&& TestTrue(TEXT("Resetting all slots preserves the user-authored node"), Graph->Nodes.Contains(Manual));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityFormationRuntimeTest,
	"SP.BlueprintToggleTool.SlotVisibility.FormationRuntime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityFormationRuntimeTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	USkeletalMesh* Source = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestNotNull(TEXT("Engine mesh"), Source)
		|| !TestTrue(TEXT("Engine mesh has a material slot"), !Source->GetMaterials().IsEmpty()))
	{
		return false;
	}
	USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Source, Fixture.Package);
	Mesh->GetMaterials()[0].MaterialSlotName = TEXT("FormationBody");
	Anim->TargetSkeleton = Mesh->GetSkeleton();
	Anim->SetPreviewMesh(Mesh, false);
	if (!ApplyAndCheck(*this, Anim, { { TEXT("FormationBody"), 0, EMode::AlwaysShow } }, 0))
	{
		return false;
	}
	UEdGraphPin* ClassName = nullptr;
	for (UEdGraphNode* Node : FBlueprintEditorUtils::FindEventGraph(Anim)->Nodes)
	{
		auto* Call = Cast<UK2Node_CallFunction>(Node);
		if (Call && Call->FunctionReference.GetMemberName() == TEXT("EqualEqual_StrStr"))
		{
			ClassName = Call->FindPin(TEXT("B"));
		}
	}
	if (!TestNotNull(TEXT("Owner class comparison"), ClassName)
		|| !TestEqual(TEXT("Exact presentation class"), ClassName->DefaultValue, FString(TEXT("SPPresentalRole"))))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Temporary world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	FEditorScriptExecutionGuard ScriptGuard;
	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Test actor"), Owner))
	{
		return false;
	}
	FLatentActionManager& Latent = World->GetLatentActionManager();
	for (const bool bPresentation : { false, true })
	{
		if (bPresentation)
		{
			// The game class is unavailable in stock UE. Substitute the class on
			// this transient test graph after checking the original filter.
			SPToggleGenerator::SetDefaultValue(ClassName, Owner->GetClass()->GetName());
			FBlueprintEditorUtils::MarkBlueprintAsModified(Anim);
			FKismetEditorUtilities::CompileBlueprint(Anim);
		}
		Mesh->SetPostProcessAnimBlueprint(Anim->GeneratedClass.Get());
		USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(Owner);
		Component->SetSkinnedAssetAndUpdate(Mesh, false);
		Component->RegisterComponent();
		UAnimInstance* Instance = Component->GetPostProcessInstance();
		if (!TestNotNull(TEXT("Post-process instance"), Instance))
		{
			return false;
		}
		// Simulate a scene that disables the component just after initialization.
		Component->SetDisablePostProcessBlueprint(true);
		TestEqual(TEXT("Only presentation schedules an action"), Latent.GetNumActionsForObject(Instance), bPresentation ? 1 : 0);
		Latent.BeginFrame();
		Latent.ProcessLatentActions(nullptr, 0.01f);
		TestTrue(TEXT("Wait until initialization has finished"), Component->GetDisablePostProcessBlueprint());
		Latent.BeginFrame();
		Latent.ProcessLatentActions(nullptr, 0.20f);
		TestEqual(TEXT("Only presentation is enabled"), Component->GetDisablePostProcessBlueprint(), !bPresentation);
		TestEqual(TEXT("The setter does not schedule another attempt"), Latent.GetNumActionsForObject(Instance), 0);
		Component->SetDisablePostProcessBlueprint(true);
		Latent.BeginFrame();
		Latent.ProcessLatentActions(nullptr, 0.25f);
		TestTrue(TEXT("No repeated override"), Component->GetDisablePostProcessBlueprint());
		Component->DestroyComponent();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPPlotDriverDiscovery,
	"SP.BlueprintToggleTool.Plot.Discovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPPlotDriverDiscovery::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	auto* Anim = Fixture.Anim.Get();
	auto* Cube = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Stock body"), Cube) || !TestNotNull(TEXT("Animation Blueprint"), Anim)) return false;
	auto* Mesh = DuplicateObject<USkeletalMesh>(Cube, Fixture.Package, TEXT("SK_PlotBody"));
	Mesh->GetMaterials()[0].MaterialSlotName = TEXT("Outfit");
	Anim->TargetSkeleton = Mesh->GetSkeleton();
	Anim->SetPreviewMesh(Mesh, false);
	FSPBlueprintToggleGeneratorResult Result;
	if (!TestTrue(TEXT("Install"), SPPlotDriver::Install(Anim, Result)))
	{
		for (const FString& Reason : Result.Errors) AddError(Reason);
		return false;
	}
	// Dialogue actors and scene NPCs are siblings. Neither class should match the player.
	// This replacement is restricted to the transient graph created above.
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Anim);
	const int32 NodeCount = Graph->Nodes.Num();
	if (!TestTrue(TEXT("Reinstall"), SPPlotDriver::Install(Anim, Result))) return false;
	TestEqual(TEXT("Repeated generation preserves both scans"), Graph->Nodes.Num(), NodeCount);
	int32 Replaced = 0;
	int32 ReplacedNPC = 0;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		auto* Path = Node->FindPin(TEXT("PathString"));
		if (Path && Path->DefaultValue == TEXT("/Script/SPGameFramework.PlotActor"))
		{
			SPToggleGenerator::SetDefaultValue(Path, ASkeletalMeshActor::StaticClass()->GetPathName());
			++Replaced;
		}
		else if (Path && Path->DefaultValue == TEXT("/Script/SPGameFramework.SceneNPCActor"))
		{
			SPToggleGenerator::SetDefaultValue(Path, AStaticMeshActor::StaticClass()->GetPathName());
			++ReplacedNPC;
		}
	}
	TestEqual(TEXT("Exactly one plot class lookup"), Replaced, 1);
	TestEqual(TEXT("Exactly one scene NPC class lookup"), ReplacedNPC, 1);

	if (!AddMaterialProbe(*this, Graph)) return false;
	FString Error;
	if (!FSPSlotVisibility::Apply(Anim, { { TEXT("Outfit"), 0, EMode::AlwaysHide } }, Error))
	{
		AddError(Error);
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	FEditorScriptExecutionGuard Guard;
	auto* PC = World->SpawnActor<APlayerController>();
	World->AddController(PC);
	auto* Player = World->SpawnActor<ACharacter>();
	PC->Possess(Player);
	Mesh->SetPostProcessAnimBlueprint(Anim->GeneratedClass.Get());
	auto* Body = Player->GetMesh();
	Body->SetSkinnedAssetAndUpdate(Mesh, false);
	auto* Host = Body->GetPostProcessInstance();
	if (!TestNotNull(TEXT("Data host"), Host)) return false;
	Host->BlueprintUpdateAnimation(0.01f);
	auto* Clock = SPPlotClock::Find(Anim);
	if (!TestNotNull(TEXT("Driver BP"), Clock)) return false;
	auto* Pulse = PC->GetComponentByClass(Clock->GeneratedClass.Get());
	if (!TestNotNull(TEXT("Owned by the player controller"), Pulse)) return false;

	// Stop updating the player entirely and remove possession, like a dialogue.
	PC->UnPossess();
	Player->SetActorHiddenInGame(true);
	Mesh->SetPostProcessAnimBlueprint(nullptr);
	auto* Target = FindFProperty<FObjectPropertyBase>(Host->GetClass(), SPPlotDriver::Target);
	auto* Dirty = FindFProperty<FBoolProperty>(Host->GetClass(), SPPlotDriver::Dirty);
	auto* NextScan = FindFProperty<FDoubleProperty>(Host->GetClass(), TEXT("SP_PlotNextScan"));
	if (!TestNotNull(TEXT("Active target"), Target) || !TestNotNull(TEXT("Invalidation flag"), Dirty)
		|| !TestNotNull(TEXT("Scan deadline"), NextScan)) return false;
	auto Frame = [&](bool bChanged = true)
	{
		NextScan->SetPropertyValue_InContainer(Host, 0.0);
		Dirty->SetPropertyValue_InContainer(Host, bChanged);
		Pulse->TickComponent(0.016f, LEVELTICK_All, &Pulse->PrimaryComponentTick);
		return Target->GetObjectPropertyValue_InContainer(Host);
	};

	auto* NPC = World->SpawnActor<AStaticMeshActor>();
	if (!TestNotNull(TEXT("Scene NPC"), NPC)) return false;
	auto AddNPCMesh = [&](USkeletalMesh* Asset)
	{
		auto* Component = NewObject<USkeletalMeshComponent>(NPC);
		Component->SetDisablePostProcessBlueprint(true);
		Component->RegisterComponent();
		Component->SetSkinnedAssetAndUpdate(Asset, false);
		Component->SetLastRenderTime(World->GetTimeSeconds());
		return Component;
	};
	auto* NPCBody = AddNPCMesh(Mesh);
	auto* NPCOther = AddNPCMesh(Cube);
	TestNull(TEXT("Visible NPC never claims input"), Frame(false));
	TestFalse(TEXT("Visible NPC receives initial outfit"), NPCBody->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Visible NPC receives initial effects"), NPCBody->GetNumOverrideMaterials(), 1);
	NPCBody->EmptyOverrideMaterials();
	NPCBody->ShowAllMaterialSections(0);
	Frame(false);
	TestFalse(TEXT("Periodic scan corrects reset NPC slots"), NPCBody->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Stable scan skips material reassignment"), NPCBody->GetNumOverrideMaterials(), 0);
	TestNull(TEXT("Option change keeps NPC passive"), Frame());
	TestEqual(TEXT("Option change updates NPC materials"), NPCBody->GetNumOverrideMaterials(), 1);
	NPC->SetActorHiddenInGame(true);
	NPCBody->EmptyOverrideMaterials();
	NPCBody->ShowAllMaterialSections(0);
	Frame();
	TestTrue(TEXT("Hidden NPC slots are left alone"), NPCBody->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Hidden NPC skips materials"), NPCBody->GetNumOverrideMaterials(), 0);
	NPC->SetActorHiddenInGame(false);
	NPCBody->SetLastRenderTime(World->GetTimeSeconds());
	TestNull(TEXT("Revealed NPC remains passive"), Frame(false));
	TestEqual(TEXT("Revealed NPC catches up without a new change"), NPCBody->GetNumOverrideMaterials(), 1);
	TestTrue(TEXT("NPC post-processing remains disabled"), NPCBody->GetDisablePostProcessBlueprint());
	TestNull(TEXT("No NPC animation host is installed"), NPCBody->GetPostProcessInstance());
	TestTrue(TEXT("Unrelated NPC mesh keeps its slots"), NPCOther->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Unrelated NPC mesh keeps its materials"), NPCOther->GetNumOverrideMaterials(), 0);

	auto* Other = World->SpawnActor<ASkeletalMeshActor>()->GetSkeletalMeshComponent();
	Other->SetSkinnedAssetAndUpdate(Cube, false);
	auto* Plot = World->SpawnActor<ASkeletalMeshActor>();
	auto* TargetMesh = Plot->GetSkeletalMeshComponent();
	TargetMesh->SetSkinnedAssetAndUpdate(Mesh, false);
	Plot->SetActorHiddenInGame(true);
	TestNull(TEXT("Hidden preload cannot accept hotkeys"), Frame());
	TestFalse(TEXT("Already applied before reveal"), TargetMesh->IsMaterialSectionShown(0, 0));
	TestTrue(TEXT("Another mesh is untouched"), Other->IsMaterialSectionShown(0, 0));
	Plot->SetActorHiddenInGame(false);
	TargetMesh->SetLastRenderTime(World->GetTimeSeconds());
	TargetMesh->ShowAllMaterialSections(0);
	NPCBody->ShowAllMaterialSections(0);
	TestTrue(TEXT("Dialogue owns input even alongside a visible NPC"), Frame() == TargetMesh);
	TestFalse(TEXT("NPC still receives the dialogue outfit"), NPCBody->IsMaterialSectionShown(0, 0));
	TestFalse(TEXT("Reapplies after a scene reset"), TargetMesh->IsMaterialSectionShown(0, 0));
	TestNull(TEXT("Does not install another post-process"), TargetMesh->GetPostProcessInstance());
	TargetMesh->SetSkinnedAssetAndUpdate(Cube, false);
	TestNull(TEXT("Switching mesh releases input"), Frame());
	auto* Next = World->SpawnActor<ASkeletalMeshActor>()->GetSkeletalMeshComponent();
	Next->SetSkinnedAssetAndUpdate(Mesh, false);
	Next->SetLastRenderTime(World->GetTimeSeconds());
	TestTrue(TEXT("Finds a replacement component"), Frame() == Next);
	TestFalse(TEXT("Replacement receives outfit"), Next->IsMaterialSectionShown(0, 0));
	Next->DestroyComponent();
	TestNull(TEXT("Destroyed component is released"), Frame());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPPlotFollowProxy,
	"SP.BlueprintToggleTool.Plot.FollowProxy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPPlotFollowProxy::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	auto* Anim = Fixture.Anim.Get();
	auto* Cube = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Stock body"), Cube) || !TestNotNull(TEXT("Animation Blueprint"), Anim)) return false;
	auto* Mesh = DuplicateObject<USkeletalMesh>(Cube, Fixture.Package, TEXT("SK_FollowBody"));
	Mesh->GetMaterials()[0].MaterialSlotName = TEXT("Outfit");
	Anim->TargetSkeleton = Mesh->GetSkeleton();
	Anim->SetPreviewMesh(Mesh, false);
	FSPBlueprintToggleGeneratorResult Result;
	if (!SPPlotDriver::Install(Anim, Result))
	{
		for (const FString& Reason : Result.Errors) AddError(Reason);
		return false;
	}
	auto* Graph = FBlueprintEditorUtils::FindEventGraph(Anim);
	int32 Markers = 0;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		auto* Path = Node->FindPin(TEXT("PathString"));
		if (Path && Path->DefaultValue == TEXT("/Script/SPGameFramework.SPFollowAnimationComponent"))
		{
			SPToggleGenerator::SetDefaultValue(Path, USphereComponent::StaticClass()->GetPathName());
			++Markers;
		}
	}
	if (!TestTrue(TEXT("Follow component lookup"), Markers > 0) || !AddMaterialProbe(*this, Graph)) return false;
	FString Error;
	if (!FSPSlotVisibility::Apply(Anim, { { TEXT("Outfit"), 0, EMode::AlwaysHide } }, Error))
	{
		AddError(Error);
		return false;
	}
	auto* Bound = FindFProperty<FBoolProperty>(Anim->GeneratedClass.Get(), TEXT("SP_PlotBound"));
	auto* Target = FindFProperty<FObjectPropertyBase>(Anim->GeneratedClass.Get(), SPPlotDriver::Target);
	if (!TestNotNull(TEXT("Clock binding"), Bound) || !TestNotNull(TEXT("Input owner"), Target)) return false;
	Mesh->SetPostProcessAnimBlueprint(Anim->GeneratedClass.Get());
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	FEditorScriptExecutionGuard Guard;

	// A follow proxy retains its post-process instance after the game disables
	// animation updates. Simulate the subsequent reset of its material sections.
	auto SpawnBody = [&](bool bFollower) -> USkeletalMeshComponent*
	{
		auto* Actor = World->SpawnActor<ACharacter>();
		if (!Actor) return nullptr;
		if (bFollower)
		{
			auto* Marker = NewObject<USphereComponent>(Actor);
			Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Marker->SetupAttachment(Actor->GetRootComponent());
			Marker->RegisterComponent();
		}
		auto* Body = Actor->GetMesh();
		Body->SetSkinnedAssetAndUpdate(Mesh, false);
		Body->SetDisablePostProcessBlueprint(true);
		Body->SetLastRenderTime(World->GetTimeSeconds());
		Body->ShowAllMaterialSections(0);
		Body->EmptyOverrideMaterials();
		return Body;
	};

	// Only advance the isolated timer manager. No player, controller, clock
	// or BlueprintUpdateAnimation is available to drive this recovery.
	auto& Timers = World->GetTimerManager();
	uint64 Frame = GFrameCounter;
	auto Pulse = [&]()
	{
		TGuardValue<uint64> ScopedFrame(GFrameCounter, ++Frame);
		Timers.Tick(0.11f);
	};
	auto* Unrelated = SpawnBody(false);
	auto* Proxy = SpawnBody(true);
	if (!TestNotNull(TEXT("Same mesh without marker"), Unrelated) || !TestNotNull(TEXT("Follow body"), Proxy)) return false;
	auto* Instance = Proxy->GetPostProcessInstance();
	if (!TestNotNull(TEXT("Disabled follow instance"), Instance)) return false;
	TestTrue(TEXT("Slot was reset before recovery"), Proxy->IsMaterialSectionShown(0, 0));
	Pulse(); // Activate pending timers.
	Pulse();
	TestFalse(TEXT("Follow proxy restores slots"), Proxy->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Follow proxy restores material"), Proxy->GetNumOverrideMaterials(), 1);
	Proxy->ShowAllMaterialSections(0);
	Proxy->EmptyOverrideMaterials();
	Pulse();
	TestFalse(TEXT("Later section reset is corrected"), Proxy->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Stable follow skips repeated material creation"), Proxy->GetNumOverrideMaterials(), 0);
	TestTrue(TEXT("Follow keeps post-processing disabled"), Proxy->GetDisablePostProcessBlueprint());
	TestFalse(TEXT("Follow never claims the controller clock"), Bound->GetPropertyValue_InContainer(Instance));
	TestNull(TEXT("Follow never claims input"), Target->GetObjectPropertyValue_InContainer(Instance));
	TestTrue(TEXT("Unmarked copy keeps its slot"), Unrelated->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Unmarked copy keeps its material"), Unrelated->GetNumOverrideMaterials(), 0);

	Proxy->GetOwner()->SetActorHiddenInGame(true);
	Proxy->ShowAllMaterialSections(0);
	Pulse();
	TestTrue(TEXT("Hidden proxy is left alone"), Proxy->IsMaterialSectionShown(0, 0));
	Proxy->GetOwner()->SetActorHiddenInGame(false);
	Pulse();
	TestFalse(TEXT("Revealed proxy restores its slots"), Proxy->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Revealed proxy refreshes materials"), Proxy->GetNumOverrideMaterials(), 1);

	// The game can finish attaching the follow component after the AnimBP starts.
	auto* LateMarker = NewObject<USphereComponent>(Unrelated->GetOwner());
	LateMarker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LateMarker->RegisterComponent();
	Pulse();
	TestFalse(TEXT("Delayed component is recognized"), Unrelated->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Delayed component gets the outfit"), Unrelated->GetNumOverrideMaterials(), 1);

	Proxy->GetOwner()->Destroy();
	auto* Replacement = SpawnBody(true);
	if (!TestNotNull(TEXT("Recreated follow body"), Replacement)) return false;
	Pulse();
	Pulse();
	TestFalse(TEXT("Replacement recovers independently"), Replacement->IsMaterialSectionShown(0, 0));
	TestEqual(TEXT("Replacement has its own material projection"), Replacement->GetNumOverrideMaterials(), 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityBodyRuntimeTest,
	"SP.BlueprintToggleTool.SlotVisibility.BodyRuntime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityBodyRuntimeTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	USkeletalMesh* Source = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Engine mesh"), Source)
		|| !TestTrue(TEXT("Engine mesh has a material and LOD"), !Source->GetMaterials().IsEmpty() && Source->GetLODNum() > 0))
	{
		return false;
	}
	FEditorScriptExecutionGuard ScriptGuard;
	for (EMode Mode : { EMode::AlwaysShow, EMode::FollowToggle })
	{
		FFixture Fixture;
		UAnimBlueprint* Anim = Fixture.Anim.Get();
		if (!TestNotNull(TEXT("Template AnimBP"), Anim))
		{
			return false;
		}
		USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Source, Fixture.Package, TEXT("SK_Test_C_Body01"));
		Mesh->GetMaterials()[0].MaterialSlotName = TEXT("CustomBody");
		const int32 HiddenSlot = Mesh->GetMaterials().AddDefaulted();
		Mesh->GetMaterials()[HiddenSlot].MaterialSlotName = TEXT("CustomTrim");
		Anim->TargetSkeleton = Mesh->GetSkeleton();
		Anim->SetPreviewMesh(Mesh, false);
		if (Mode == EMode::FollowToggle)
		{
			UBlueprint* Save = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Fixture.Package,
				TEXT("SG_BodyRuntime"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			if (!TestNotNull(TEXT("Temporary SaveGame"), Save))
			{
				return false;
			}
			FSPBlueprintToggleGeneratorParams Classic;
			Classic.AnimBlueprintPath = Anim->GetPathName();
			Classic.SaveGameBlueprintPath = Save->GetPathName();
			Classic.ToggleVariableName = TEXT("BodyState");
			Classic.KeyName = TEXT("K");
			Classic.MaterialIDs = { 0 };
			Classic.bSaveAssets = false;
			Classic.bGenerateUpdateGraph = false;
			const auto Generated = FSPBlueprintToggleGenerator::Generate(Classic);
			if (!TestTrue(Generated.ToDisplayString(), Generated.bSuccess))
			{
				return false;
			}
			// Keep the real switch as a binding source, but never load or create a save when the mesh registers.
			for (UEdGraphNode* Node : FBlueprintEditorUtils::FindEventGraph(Anim)->Nodes)
			{
				auto* Event = Cast<UK2Node_Event>(Node);
				if (Event && Event->GetFunctionName() == TEXT("BlueprintInitializeAnimation"))
				{
					Event->BreakAllNodeLinks();
				}
			}
		}
		if (!ApplyAndCheck(*this, Anim, { { TEXT("CustomBody"), 0, Mode }, { TEXT("CustomTrim"), HiddenSlot, EMode::AlwaysHide } },
			Mode == EMode::FollowToggle ? 2 : 0))
		{
			return false;
		}
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Temporary world"), World))
		{
			return false;
		}
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		ACharacter* Owner = World->SpawnActor<ACharacter>();
		USkeletalMeshComponent* Body = Owner ? Owner->GetMesh() : nullptr;
		if (!TestNotNull(TEXT("Main character mesh"), Body))
		{
			return false;
		}
		Mesh->SetPostProcessAnimBlueprint(Anim->GeneratedClass.Get());
		Body->SetSkinnedAssetAndUpdate(Mesh, false);
		UAnimInstance* Instance = Body->GetPostProcessInstance();
		if (!TestNotNull(TEXT("Body post-process instance"), Instance))
		{
			return false;
		}
		const auto Update = [Body, Instance]()
		{
			Body->SetVisibility(false);
			float DeltaTime = 1.0f / 60.0f;
			Instance->ProcessEvent(Instance->FindFunctionChecked(TEXT("BlueprintUpdateAnimation")), &DeltaTime);
			return Body->GetVisibleFlag();
		};
		auto Attach = [Owner, Body, Source, &Fixture](FName AssetName)
		{
			USkeletalMeshComponent* Child = NewObject<USkeletalMeshComponent>(Owner);
			Child->SetupAttachment(Body);
			Child->SetSkinnedAssetAndUpdate(DuplicateObject<USkeletalMesh>(Source, Fixture.Package, AssetName), false);
			Child->RegisterComponent();
			return Child;
		};
		TestFalse(TEXT("No head does not restore the body"), Update());
		USkeletalMeshComponent* Accessory = Attach(TEXT("SK_Test_C_Prop01"));
		TestFalse(TEXT("A visible accessory alone is insufficient"), Update());
		Accessory->SetVisibility(false);
		USkeletalMeshComponent* Hair = Attach(TEXT("SK_Test_C_Hair01"));
		Hair->SetVisibility(false);
		TestFalse(TEXT("Hidden hair does not trigger recovery"), Update());
		Hair->SetVisibility(true);
		Owner->SetActorHiddenInGame(true);
		TestFalse(TEXT("Hidden actor stays hidden"), Update());
		Owner->SetActorHiddenInGame(false);
		Body->SetHiddenInGame(true);
		TestFalse(TEXT("Explicit hidden-in-game flag is respected"), Update());
		Body->SetHiddenInGame(false);
		Body->SetDisablePostProcessBlueprint(true);
		TestFalse(TEXT("Disabled post-processing cannot restore the body"), Update());
		Body->SetDisablePostProcessBlueprint(false);
		if (Mode == EMode::FollowToggle)
		{
			const FIntProperty* State = FindFProperty<FIntProperty>(Instance->GetClass(), TEXT("BodyState"));
			if (!TestNotNull(TEXT("Body toggle variable"), State))
			{
				return false;
			}
			State->SetPropertyValue_InContainer(Instance, 1);
			TestFalse(TEXT("All toggles off cannot restore the body"), Update());
			TestFalse(TEXT("Off hides the controlled slot"), Body->IsMaterialSectionShown(0, 0));
			State->SetPropertyValue_InContainer(Instance, 0);
		}
		Body->ShowMaterialSection(0, INDEX_NONE, false, 0);
		Body->ShowMaterialSection(HiddenSlot, INDEX_NONE, true, 0);
		TestTrue(TEXT("Visible hair and a requested slot restore the main body"), Update());
		TestTrue(TEXT("Custom slot is visible"), Body->IsMaterialSectionShown(0, 0));
		TestFalse(TEXT("Always hide is preserved"), Body->IsMaterialSectionShown(HiddenSlot, 0));
		TestFalse(TEXT("Hidden child stays hidden"), Accessory->GetVisibleFlag());
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityManySlotsTest,
	"SP.BlueprintToggleTool.SlotVisibility.ManySlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityManySlotsTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	TArray<FSPSlotVisibilityRule> Rules;
	Fixture.Mesh->GetMaterials().SetNum(32);
	for (int32 Index = 0; Index < 32; ++Index)
	{
		const FName Name(*FString::Printf(TEXT("Custom_%02d"), Index));
		Fixture.Mesh->GetMaterials()[Index].MaterialSlotName = Name;
		Rules.Add({ Name, Index, EMode::AlwaysShow });
	}
	return ApplyAndCheck(*this, Fixture.Anim.Get(), Rules, 0) && ApplyAndCheck(*this, Fixture.Anim.Get(), {}, 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityRuntimeTest,
	"SP.BlueprintToggleTool.SlotVisibility.Runtime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityRuntimeTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	USkeletalMesh* Cube = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestNotNull(TEXT("Engine test mesh"), Cube)
		|| !TestTrue(TEXT("Engine test mesh has material and LOD"), Cube->GetMaterials().Num() > 0 && Cube->GetLODNum() > 0))
	{
		return false;
	}

	USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Cube, Fixture.Package);
	Mesh->GetMaterials()[0].MaterialSlotName = TEXT("MyCustomBody");
	Anim->SetPreviewMesh(Mesh, false);
	TStrongObjectPtr<USkeletalMeshComponent> Component{ NewObject<USkeletalMeshComponent>() };
	Component->SetSkinnedAssetAndUpdate(Mesh, false);
	Component->ShowMaterialSection(0, INDEX_NONE, false, 0);
	if (!TestFalse(TEXT("Simulated external hide"), Component->IsMaterialSectionShown(0, 0)))
	{
		return false;
	}

	FEditorScriptExecutionGuard ScriptGuard;
	const auto ApplyMode = [&](EMode Mode) -> UAnimInstance*
	{
		FString Error;
		if (!FSPSlotVisibility::Apply(Anim, { { TEXT("MyCustomBody"), 0, Mode } }, Error))
		{
			AddError(Error);
			return nullptr;
		}
		if (!TestFalse(TEXT("Executable test AnimBP"), Anim->GeneratedClass->HasAnyClassFlags(CLASS_Abstract)))
		{
			return nullptr;
		}
		return NewObject<UAnimInstance>(Component.Get(), Anim->GeneratedClass);
	};
	const auto Update = [](UAnimInstance* Instance)
	{
		float DeltaTime = 1.f / 60.f;
		Instance->ProcessEvent(Instance->FindFunctionChecked(TEXT("BlueprintUpdateAnimation")), &DeltaTime);
	};

	UAnimInstance* Show = ApplyMode(EMode::AlwaysShow);
	if (!Show)
	{
		return false;
	}
	Show->ProcessEvent(Show->FindFunctionChecked(TEXT("BlueprintInitializeAnimation")), nullptr);
	TestTrue(TEXT("Initialize restores the custom slot"), Component->IsMaterialSectionShown(0, 0));
	Component->ShowMaterialSection(0, INDEX_NONE, false, 0);
	Update(Show);
	TestTrue(TEXT("Update repairs another hide"), Component->IsMaterialSectionShown(0, 0));

	UAnimInstance* Hide = ApplyMode(EMode::AlwaysHide);
	if (!Hide)
	{
		return false;
	}
	Update(Hide);
	TestFalse(TEXT("Always hide overrides an external show"), Component->IsMaterialSectionShown(0, 0));

	// Generate just the toggle's init graph so this test can drive the update
	// event without a player controller, reading or writing a save file.
	UBlueprint* Save = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Fixture.Package,
		TEXT("SG_RuntimeVisibility"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Temporary SaveGame"), Save))
	{
		return false;
	}
	FSPBlueprintToggleGeneratorParams Classic;
	Classic.AnimBlueprintPath = Anim->GetPathName();
	Classic.SaveGameBlueprintPath = Save->GetPathName();
	Classic.ToggleVariableName = TEXT("BodyState");
	Classic.KeyName = TEXT("K");
	Classic.MaterialIDs = { 0 };
	Classic.bSaveAssets = false;
	Classic.bGenerateUpdateGraph = false;
	const FSPBlueprintToggleGeneratorResult Generated = FSPBlueprintToggleGenerator::Generate(Classic);
	if (!Generated.bSuccess)
	{
		AddError(Generated.ToDisplayString());
		return false;
	}
	UAnimInstance* Follow = ApplyMode(EMode::FollowToggle);
	if (!Follow)
	{
		return false;
	}
	const FIntProperty* State = FindFProperty<FIntProperty>(Follow->GetClass(), TEXT("BodyState"));
	if (!TestNotNull(TEXT("Toggle variable"), State))
	{
		return false;
	}
	for (const int32 Value : { 0, 1, 0 })
	{
		State->SetPropertyValue_InContainer(Follow, Value);
		Component->ShowMaterialSection(0, INDEX_NONE, Value != 0, 0);
		Update(Follow);
		TestEqual(TEXT("Toggle corrects the opposite external state"), Component->IsMaterialSectionShown(0, 0), Value == 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityShowAllTest,
	"SP.BlueprintToggleTool.SlotVisibility.ShowAll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityShowAllTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	UBlueprint* Save = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Fixture.Package,
		TEXT("SG_ShowAll"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestNotNull(TEXT("Temporary SaveGame"), Save))
	{
		return false;
	}
	Fixture.Mesh->GetMaterials().AddDefaulted_GetRef().MaterialSlotName = TEXT("Other");
	for (FSkeletalMaterial& Slot : Fixture.Mesh->GetMaterials())
	{
		Slot.MaterialInterface = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	TArray<FSPSlotVisibilityRule> Expected = {
		{ TEXT("Original"), 0, EMode::AlwaysShow },
		{ TEXT("Body"), 1, EMode::AlwaysShow },
		{ TEXT("Dress"), 2, EMode::AlwaysShow },
		{ TEXT("Other"), 3, EMode::AlwaysShow }
	};
	const auto ShowAll = [&](const TArray<FSPSlotVisibilityRule>& Before, int32 OriginalCalls)
	{
		FString Error;
		TArray<FSPSlotVisibilityRule> Preview;
		if (!FSPSlotVisibility::BuildShowAllRules(Anim, Preview, Error))
		{
			AddError(Error);
			return false;
		}
		if (!TestEqual(TEXT("Show all covers every slot"), Preview.Num(), Expected.Num()))
		{
			return false;
		}
		for (int32 ID = 0; ID < Preview.Num(); ++ID)
		{
			TestTrue(TEXT("Shared material slots have independent modes in mesh order"),
				Preview[ID].MaterialID == ID && Preview[ID].SlotName == Expected[ID].SlotName
				&& Preview[ID].Mode == Expected[ID].Mode && Preview[ID].bFromShowAll);
		}
		// Preview must leave the previous rules in place until the user clicks Apply.
		return CheckGraph(*this, Anim, Before, OriginalCalls) && ApplyAndCheck(*this, Anim, Preview, OriginalCalls);
	};
	if (!ShowAll({}, 0))
	{
		return false;
	}

	FSPBlueprintToggleGeneratorParams Classic;
	Classic.AnimBlueprintPath = Anim->GetPathName();
	Classic.SaveGameBlueprintPath = Save->GetPathName();
	Classic.ToggleVariableName = TEXT("BodyState");
	Classic.KeyName = TEXT("K");
	Classic.MaterialIDs = { 1 };
	Classic.bSaveAssets = false;
	const FSPBlueprintToggleGeneratorResult Generated = FSPBlueprintToggleGenerator::Generate(Classic);
	Expected[1].Mode = EMode::FollowToggle;
	if (!TestTrue(Generated.ToDisplayString(), Generated.bSuccess) || !CheckGraph(*this, Anim, Expected, 4))
	{
		return false;
	}

	FSPNestedToggleGeneratorParams Tree;
	Tree.AnimBlueprintPath = Classic.AnimBlueprintPath;
	Tree.SaveGameBlueprintPath = Classic.SaveGameBlueprintPath;
	Tree.CharacterName = TEXT("TestCharacter");
	Tree.Graph.Name = TEXT("DressTree");
	Tree.bSaveAssets = false;
	FSPNestedToggleSwitch& Switch = Tree.Graph.Switches.AddDefaulted_GetRef();
	Switch.NodeId = TEXT("Switch");
	Switch.VariableName = TEXT("DressState");
	Switch.KeyName = TEXT("J");
	Tree.Graph.Parts.Add({ TEXT("Switched"), { 2 }, { { TEXT("Switch"), 1 } } });
	Tree.Graph.Parts.Add({ TEXT("Direct"), { 0 }, {} });
	const FSPNestedToggleGeneratorResult Compiled = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
	Expected[2].Mode = EMode::FollowToggle;
	if (!TestTrue(Compiled.ToDisplayString(), Compiled.bSuccess) || !CheckGraph(*this, Anim, Expected, 6))
	{
		return false;
	}

	// Start again with both switches already present and an explicit hide to override.
	const TArray<FSPSlotVisibilityRule> Hidden = { { TEXT("Body"), 1, EMode::AlwaysHide } };
	if (!ApplyAndCheck(*this, Anim, Hidden, 6) || !ShowAll(Hidden, 6))
	{
		return false;
	}
	// Reopen the dialog and change only Body. The other slots stay automatic.
	TArray<FSPSlotVisibilityRule> Saved;
	FString Error;
	if (!FSPSlotVisibility::Read(Anim, Saved, Error))
	{
		AddError(Error);
		return false;
	}
	Expected[1].Mode = EMode::AlwaysShow;
	for (FSPSlotVisibilityRule& Rule : Saved)
	{
		TestTrue(TEXT("Show all survives a round trip"), Rule.bFromShowAll);
		if (Rule.MaterialID == 1)
		{
			Rule = Expected[1];
		}
	}
	if (!ApplyAndCheck(*this, Anim, Saved, 6))
	{
		return false;
	}
	Tree.Graph.Parts[0].MaterialIDs = { 3 };
	const FSPNestedToggleGeneratorResult Moved = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
	Expected[2].Mode = EMode::AlwaysShow;
	Expected[3].Mode = EMode::FollowToggle;
	return TestTrue(Moved.ToDisplayString(), Moved.bSuccess) && CheckGraph(*this, Anim, Expected, 6);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityTreeBindingTest,
	"SP.BlueprintToggleTool.SlotVisibility.TreeBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityTreeBindingTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	UBlueprint* Save = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Fixture.Package,
		TEXT("SG_TreeBinding"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestNotNull(TEXT("Temporary SaveGame"), Save))
	{
		return false;
	}
	Fixture.Mesh->GetMaterials().AddDefaulted_GetRef().MaterialSlotName = TEXT("GameSlot");
	Fixture.Mesh->GetMaterials().AddDefaulted_GetRef().MaterialSlotName = TEXT("OtherSlot");
	TArray<FSPSlotVisibilityRule> Rules = {
		{ TEXT("Original"), 0, EMode::AlwaysShow },
		{ TEXT("Body"), 1, EMode::AlwaysShow },
		{ TEXT("Dress"), 2, EMode::AlwaysHide },
		{ TEXT("GameSlot"), 3, EMode::Game },
		{ TEXT("OtherSlot"), 4, EMode::AlwaysShow }
	};
	if (!ApplyAndCheck(*this, Anim, Rules, 0))
	{
		return false;
	}

	FSPBlueprintToggleGeneratorParams Classic;
	Classic.AnimBlueprintPath = Anim->GetPathName();
	Classic.SaveGameBlueprintPath = Save->GetPathName();
	Classic.ToggleVariableName = TEXT("OtherState");
	Classic.KeyName = TEXT("K");
	Classic.MaterialIDs = { 4 };
	Classic.bSaveAssets = false;
	const FSPBlueprintToggleGeneratorResult Generated = FSPBlueprintToggleGenerator::Generate(Classic);
	if (!Generated.bSuccess)
	{
		AddError(Generated.ToDisplayString());
		return false;
	}
	if (!CheckGraph(*this, Anim, Rules, 4))
	{
		return false;
	}

	FSPNestedToggleGeneratorParams Tree;
	Tree.AnimBlueprintPath = Classic.AnimBlueprintPath;
	Tree.SaveGameBlueprintPath = Classic.SaveGameBlueprintPath;
	Tree.CharacterName = TEXT("TestCharacter");
	Tree.Graph.Name = TEXT("BodyTree");
	Tree.bSaveAssets = false;
	FSPNestedToggleSwitch& Switch = Tree.Graph.Switches.AddDefaulted_GetRef();
	Switch.NodeId = TEXT("Test");
	Switch.VariableName = TEXT("BodyState");
	Switch.KeyName = TEXT("ctrl 5");
	Switch.InitialOption = 0;
	Tree.Graph.Parts.Add({ TEXT("Switched"), { 1, 2, 3 }, { { TEXT("Test"), 1 } } });
	Tree.Graph.Parts.Add({ TEXT("Direct"), { 0 }, {} });
	Rules[1].Mode = EMode::FollowToggle;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const FSPNestedToggleGeneratorResult Result = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
		if (!Result.bSuccess)
		{
			AddError(Result.ToDisplayString());
			return false;
		}
		if (!CheckGraph(*this, Anim, Rules, 8))
		{
			return false;
		}
		UClass* Class = Anim->GeneratedClass.Get();
		const auto* State = Class ? FindFProperty<FIntProperty>(Class, TEXT("BodyState")) : nullptr;
		TestTrue(TEXT("The compiled default selects option 1"),
			State && State->GetPropertyValue_InContainer(Class->GetDefaultObject()) == 0);
		const auto* Write = Inspect(*this, Anim).Writes.FindRef(TEXT("Body"));
		const auto* Equal = Write ? Cast<UK2Node_CallFunction>(InputSource(Write->FindPin(TEXT("bShow")))) : nullptr;
		const auto* Variable = Equal ? Cast<UK2Node_VariableGet>(InputSource(Equal->FindPin(TEXT("A")))) : nullptr;
		const UEdGraphPin* Option = Equal ? Equal->FindPin(TEXT("B")) : nullptr;
		TestTrue(TEXT("Body sync hides on option 1 and shows on option 2"),
			Variable && Variable->GetVarName() == TEXT("BodyState") && Equal->FunctionReference.GetMemberName() == TEXT("EqualEqual_IntInt")
			&& Option && Option->LinkedTo.IsEmpty() && Option->DefaultValue == TEXT("1"));
	}

	// The other slot already has a classic switch. A conflicting tree must leave
	// both its forced show and the existing Body binding intact.
	Tree.Graph.Parts[0].MaterialIDs.Add(4);
	const FSPNestedToggleGeneratorResult Conflict = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
	TestFalse(TEXT("Conflicting slot sources reject automatic binding"), Conflict.bSuccess);
	TestTrue(TEXT("Conflict identifies the affected slot"), Conflict.ToDisplayString().Contains(TEXT("Slot 4 has conflicting visibility toggles")));
	TArray<FSPSlotVisibilityRule> Preview;
	FString Error;
	TestFalse(TEXT("Show all rejects ambiguous toggle sources"), FSPSlotVisibility::BuildShowAllRules(Anim, Preview, Error));
	TestTrue(TEXT("A conflict produces no partial selection"), Preview.IsEmpty() && Error.Contains(TEXT("Slot 4 has conflicting visibility toggles")));
	return CheckGraph(*this, Anim, Rules, 9);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPTreePanelBindingTest,
	"SP.BlueprintToggleTool.SlotVisibility.PanelBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPTreePanelBindingTest::RunTest(const FString& Parameters)
{
	// Reproduce the optional panel's pin layout without loading its editor plugin.
	SPSlotVisibilityTests::FFixture Fixture;
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Fixture.Anim.Get());
	if (!TestNotNull(TEXT("Event graph"), Graph))
	{
		return false;
	}
	using K2 = UEdGraphSchema_K2;
	UK2Node_Event* Request = NewObject<UK2Node_Event>(Graph);
	Request->bOverrideFunction = true;
	Request->EventReference.SetExternalMember(TEXT("RequestToggle"), UInterface::StaticClass());
	Graph->Nodes.Add(Request);
	UK2Node_SwitchInteger* Dispatch = NewObject<UK2Node_SwitchInteger>(Graph);
	Graph->Nodes.Add(Dispatch);
	Request->CreatePin(EGPD_Output, K2::PC_Exec, K2::PN_Then)->MakeLinkTo(Dispatch->CreatePin(EGPD_Input, K2::PC_Exec, K2::PN_Execute));
	Request->CreatePin(EGPD_Output, K2::PC_Int, TEXT("ToggleIndex"))->MakeLinkTo(Dispatch->CreatePin(EGPD_Input, K2::PC_Int, TEXT("Selection")));
	TArray<UEdGraphPin*> Cases;
	for (int32 Row = 0; Row < 5; ++Row)
	{
		Cases.Add(Dispatch->CreatePin(EGPD_Output, K2::PC_Exec, FName(*FString::FromInt(Row))));
	}
	auto AddSync = [Graph](int32 Row, FName Variable)
	{
		UK2Node_Message* Sync = NewObject<UK2Node_Message>(Graph);
		Graph->Nodes.Add(Sync);
		Sync->FunctionReference.SetExternalMember(TEXT("SyncTreeToggleState"), UInterface::StaticClass());
		Sync->CreatePin(EGPD_Input, K2::PC_Int, TEXT("ToggleIndex"))->DefaultValue = FString::FromInt(Row);
		auto LinkGetter = [Graph, Sync](FName Name, FName Category, FName PinName)
		{
			UK2Node_VariableGet* Getter = NewObject<UK2Node_VariableGet>(Graph);
			Graph->Nodes.Add(Getter);
			Getter->VariableReference.SetSelfMember(Name);
			Getter->CreatePin(EGPD_Output, Category, Name)->MakeLinkTo(Sync->CreatePin(EGPD_Input, Category, PinName));
		};
		LinkGetter(TEXT("SPPanelWidget"), K2::PC_Object, K2::PN_Self);
		LinkGetter(Variable, K2::PC_Int, TEXT("State"));
	};
	AddSync(3, TEXT("Body"));
	AddSync(1, TEXT("Dress"));
	AddSync(2, TEXT("Body"));
	AddSync(2, TEXT("Dress"));
	AddSync(4, TEXT("NewState"));
	UEdGraphPin* Original = SPToggleGenerator::SpawnBranch(Graph, FVector2D::ZeroVector)->FindPin(K2::PN_Execute);
	UEdGraphPin* Body = SPToggleGenerator::SpawnBranch(Graph, FVector2D::ZeroVector)->FindPin(K2::PN_Execute);
	UEdGraphPin* Dress = SPToggleGenerator::SpawnBranch(Graph, FVector2D::ZeroVector)->FindPin(K2::PN_Execute);
	Cases[1]->MakeLinkTo(Original);
	const TMap<FName, UEdGraphPin*> Handlers = { { TEXT("Body"), Body }, { TEXT("Dress"), Dress }, { TEXT("NewState"), Dress } };
	const FString Previous = TEXT("SP Toggle Tree - Test;Switch=Body,K,2;Switch=Dress,L,2");
	FSPBlueprintToggleGeneratorResult Result;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		SPToggleGenerator::RestorePanelTreeRows(Graph, Handlers, Previous, Previous, Result);
		TestTrue(TEXT("Unrelated row stays empty"), Cases[0]->LinkedTo.IsEmpty());
		TestTrue(TEXT("Existing target is preserved"), Cases[1]->LinkedTo.Num() == 1 && Cases[1]->LinkedTo.Contains(Original));
		TestTrue(TEXT("Ambiguous row stays empty"), Cases[2]->LinkedTo.IsEmpty());
		TestTrue(TEXT("Body reconnects once by variable"), Cases[3]->LinkedTo.Num() == 1 && Cases[3]->LinkedTo.Contains(Body));
		TestTrue(TEXT("New variable cannot claim an old panel row"), Cases[4]->LinkedTo.IsEmpty());
	}
	return TestTrue(TEXT("No connection errors"), Result.Errors.IsEmpty());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPSlotVisibilityFollowTest,
	"SP.BlueprintToggleTool.SlotVisibility.FollowToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPSlotVisibilityFollowTest::RunTest(const FString& Parameters)
{
	using namespace SPSlotVisibilityTests;
	FFixture Fixture;
	UAnimBlueprint* Anim = Fixture.Anim.Get();
	UBlueprint* Save = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Fixture.Package,
		TEXT("SG_Visibility"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Template AnimBP"), Anim) || !TestNotNull(TEXT("Temporary SaveGame"), Save))
	{
		return false;
	}

	FSPBlueprintToggleGeneratorParams Classic;
	Classic.AnimBlueprintPath = Anim->GetPathName();
	Classic.SaveGameBlueprintPath = Save->GetPathName();
	Classic.ToggleVariableName = TEXT("BodyState");
	Classic.KeyName = TEXT("K");
	Classic.MaterialIDs = { 1 };
	Classic.bSaveAssets = false;
	const FSPBlueprintToggleGeneratorResult Generated = FSPBlueprintToggleGenerator::Generate(Classic);
	if (!Generated.bSuccess)
	{
		AddError(Generated.ToDisplayString());
		return false;
	}

	FSPNestedToggleGeneratorParams Tree;
	Tree.AnimBlueprintPath = Classic.AnimBlueprintPath;
	Tree.SaveGameBlueprintPath = Classic.SaveGameBlueprintPath;
	Tree.CharacterName = TEXT("TestCharacter");
	Tree.Graph.Name = TEXT("DressTree");
	Tree.bSaveAssets = false;
	FSPNestedToggleSwitch& Parent = Tree.Graph.Switches.AddDefaulted_GetRef();
	Parent.NodeId = TEXT("Outer");
	Parent.KeyName = TEXT("J");
	Parent.VariableName = TEXT("OuterState");
	FSPNestedToggleSwitch& Child = Tree.Graph.Switches.AddDefaulted_GetRef();
	Child.NodeId = TEXT("Inner");
	Child.KeyName = TEXT("L");
	Child.VariableName = TEXT("InnerState");
	Child.ParentNodeId = TEXT("Outer");
	Child.ParentOption = 1;
	FSPNestedTogglePart& Part = Tree.Graph.Parts.AddDefaulted_GetRef();
	Part.NodeId = TEXT("DressPart");
	Part.MaterialIDs = { 2 };
	Part.Path = { { TEXT("Outer"), 1 }, { TEXT("Inner"), 0 } };
	const FSPNestedToggleGeneratorResult GeneratedTree = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
	if (!GeneratedTree.bSuccess)
	{
		AddError(GeneratedTree.ToDisplayString());
		return false;
	}

	const TArray<FSPSlotVisibilityRule> Follow = { { TEXT("Body"), 1, EMode::FollowToggle }, { TEXT("Dress"), 2, EMode::FollowToggle } };
	// Two states in each classic initialize/update handler, plus the tree's Apply.
	if (!ApplyAndCheck(*this, Anim, Follow, 5))
	{
		return false;
	}
	FString Error;
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Anim);
	using FTerm = SPSlotVisibilitySource::FTerm;
	TMap<int32, TArray<FTerm>> Conditions;
	if (!SPSlotVisibilitySource::Collect(Graph, { 1, 2 }, Conditions, Error))
	{
		AddError(Error);
		return false;
	}
	const TArray<FTerm> Body = Conditions.FindRef(1);
	const TArray<FTerm> Dress = Conditions.FindRef(2);
	TestTrue(TEXT("Classic state zero shows the body"),
		Body.Num() == 1 && Body.Contains(FTerm{ TEXT("BodyState"), 0 }));
	TestTrue(TEXT("Tree visibility requires both state variables"),
		Dress.Num() == 2 && Dress.Contains(FTerm{ TEXT("OuterState"), 1 }) && Dress.Contains(FTerm{ TEXT("InnerState"), 0 }));
	if (!CheckDressPath(*this, Anim, 0))
	{
		return false;
	}
	Part.Path[1].Option = 1;
	const FSPNestedToggleGeneratorResult Refreshed = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Tree);
	if (!Refreshed.bSuccess)
	{
		AddError(Refreshed.ToDisplayString());
		return false;
	}
	// Check that each automatic refresh preserves the formation branch without another Apply.
	if (!CheckDressPath(*this, Anim, 1) || !CheckGraph(*this, Anim, Follow, 5))
	{
		return false;
	}
	Classic.ToggleVariableName = TEXT("OriginalState");
	Classic.KeyName = TEXT("H");
	Classic.MaterialIDs = { 0 };
	const FSPBlueprintToggleGeneratorResult AnotherSwitch = FSPBlueprintToggleGenerator::Generate(Classic);
	if (!AnotherSwitch.bSuccess)
	{
		AddError(AnotherSwitch.ToDisplayString());
		return false;
	}
	return CheckGraph(*this, Anim, Follow, 9)
		&& ApplyAndCheck(*this, Anim, Follow, 9)
		&& ApplyAndCheck(*this, Anim, {}, 9);
}

#endif
