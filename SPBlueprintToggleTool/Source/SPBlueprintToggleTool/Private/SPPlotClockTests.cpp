#include "SPPlotClock.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/World.h"
#include "Factories/AnimBlueprintFactory.h"
#include "GameFramework/PlayerController.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSPPlotClockRuntime,
	"SP.BlueprintToggleTool.Plot.ClockRuntime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPPlotClockRuntime::RunTest(const FString& Parameters)
{
	using namespace SPToggleGenerator;
	using K2 = UEdGraphSchema_K2;
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SPClock_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	Package->SetFlags(RF_Transient);
	ON_SCOPE_EXIT { Package->SetDirtyFlag(false); };
	auto* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->ParentClass = UAnimInstance::StaticClass();
	Factory->bTemplate = true;
	TStrongObjectPtr<UAnimBlueprint> Anim(Cast<UAnimBlueprint>(Factory->FactoryCreateNew(
		UAnimBlueprint::StaticClass(), Package, TEXT("ABP_ClockFixture"), RF_Public | RF_Transactional, nullptr, GWarn)));
	if (!TestNotNull(TEXT("Test Animation Blueprint"), Anim.Get()))
	{
		return false;
	}
	const FName Controller(TEXT("TestController"));
	const FName Count(TEXT("FrameCount"));
	FEdGraphPinType Type;
	Type.PinCategory = K2::PC_Object;
	Type.PinSubCategoryObject = APlayerController::StaticClass();
	FBlueprintEditorUtils::AddMemberVariable(Anim.Get(), Controller, Type);
	Type.PinCategory = K2::PC_Int;
	Type.PinSubCategoryObject = nullptr;
	FBlueprintEditorUtils::AddMemberVariable(Anim.Get(), Count, Type);
	FKismetEditorUtilities::CompileBlueprint(Anim.Get());

	// Nothing on these two hosts polls animation updates. Count notifications
	// from the real generated component, including after a listener replacement.
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Anim.Get());
	FSPBlueprintToggleGeneratorResult Result;
	auto* Tick = SpawnCustomEvent(Graph, TEXT("SP_PlotTick"), FVector2D(0, 0));
	auto* Read = SpawnVariableGet(Graph, Count, nullptr, FVector2D(0, 220));
	auto* Increment = SpawnCall(Graph, UKismetMathLibrary::StaticClass(), TEXT("Add_IntInt"), FVector2D(330, 220), Result);
	auto* Write = SpawnVariableSet(Graph, Count, nullptr, FVector2D(620, 0));
	SetDefaultValue(Increment->FindPin(TEXT("B")), TEXT("1"));
	Connect(Tick->FindPin(K2::PN_Then), Write->FindPin(K2::PN_Execute), Result, TEXT("Frame notification"));
	Connect(Read->FindPin(Count), Increment->FindPin(TEXT("A")), Result, TEXT("Previous count"));
	Connect(Increment->FindPin(K2::PN_ReturnValue), Write->FindPin(Count), Result, TEXT("New count"));
	auto* Elect = SpawnCustomEvent(Graph, TEXT("ElectClockHost"), FVector2D(0, 640));
	auto* PC = SpawnVariableGet(Graph, Controller, nullptr, FVector2D(0, 900));
	TArray<UEdGraphNode*> Nodes;
	if (!SPPlotClock::Attach(Anim.Get(), Elect->FindPin(K2::PN_Then), PC->FindPin(Controller),
		Nodes, FVector2D(810, 640), Result))
	{
		AddError(FString::Join(Result.Errors, TEXT("\n")));
		return false;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Anim.Get());
	FKismetEditorUtilities::CompileBlueprint(Anim.Get());
	UBlueprint* Clock = SPPlotClock::Find(Anim.Get());
	if (!TestTrue(TEXT("Compiled host"), Anim->Status != BS_Error) || !TestNotNull(TEXT("Clock class"), Clock))
	{
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Clock test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	FEditorScriptExecutionGuard Guard;
	auto* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), Player))
	{
		return false;
	}
	UClass* HostClass = Anim->GeneratedClass;
	auto* Counter = FindFProperty<FIntProperty>(HostClass, Count);
	auto* Owner = FindFProperty<FObjectPropertyBase>(HostClass, Controller);
	if (!TestNotNull(TEXT("Counter property"), Counter) || !TestNotNull(TEXT("Controller property"), Owner))
	{
		return false;
	}
	auto SpawnHost = [&]()
	{
		auto* Body = NewObject<USkeletalMeshComponent>(Player);
		auto* Host = NewObject<UAnimInstance>(Body, HostClass);
		Owner->SetObjectPropertyValue_InContainer(Host, Player);
		return Host;
	};
	auto* First = SpawnHost();
	auto* Second = SpawnHost();
	auto* Register = HostClass->FindFunctionByName(TEXT("ElectClockHost"));
	if (!TestNotNull(TEXT("Election event"), Register))
	{
		return false;
	}
	First->ProcessEvent(Register, nullptr);
	First->ProcessEvent(Register, nullptr);
	const TSubclassOf<UActorComponent> ComponentClass(Clock->GeneratedClass.Get());
	UActorComponent* Driver = Player->GetComponentByClass(ComponentClass);
	if (!TestNotNull(TEXT("Player owns clock"), Driver) || !TestTrue(TEXT("Registered"), Driver->IsRegistered()))
	{
		return false;
	}
	Driver->TickComponent(0.016f, LEVELTICK_All, &Driver->PrimaryComponentTick);
	TestEqual(TEXT("One callback despite repeated registration"), Counter->GetPropertyValue_InContainer(First), 1);
	Second->ProcessEvent(Register, nullptr);
	Driver->TickComponent(0.016f, LEVELTICK_All, &Driver->PrimaryComponentTick);
	TestEqual(TEXT("Old listener stopped"), Counter->GetPropertyValue_InContainer(First), 1);
	TestEqual(TEXT("Replacement listener receives frame"), Counter->GetPropertyValue_InContainer(Second), 1);
	TestEqual(TEXT("Single component per controller"), Player->K2_GetComponentsByClass(ComponentClass).Num(), 1);
	return !HasAnyErrors();
}
#endif
