#include "SPPlotClock.h"

#include "SPBlueprintNodeHelpers.h"
#include "SPBlueprintToggleGenerator.h"
#include "Animation/AnimBlueprint.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/ActorComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphSchema_K2_Actions.h"
#include "GameFramework/Actor.h"
#include "K2Node_AddComponentByClass.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ClearDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_IfThenElse.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace SPPlotClock
{
	using namespace SPToggleGenerator;
	using K2 = UEdGraphSchema_K2;
	static const FName Frame(TEXT("SP_OnPlotFrame"));
	static const FName Tick(TEXT("SP_PlotTick"));

	static FString ClockName(UAnimBlueprint* BP)
	{
		return TEXT("BP_SPClock_") + BP->GetName();
	}

	static FString ClockPackage(UAnimBlueprint* BP)
	{
		const FString Package = BP->GetOutermost()->GetName();
		// Keep temporary editor/automation objects in their isolated host package.
		if (Package.StartsWith(TEXT("/Temp/")) || BP->GetOutermost() == GetTransientPackage())
		{
			return Package;
		}
		return FPackageName::GetLongPackagePath(Package) / ClockName(BP);
	}

	UBlueprint* Find(UAnimBlueprint* BP)
	{
		return BP ? FindObject<UBlueprint>(nullptr, *(ClockPackage(BP) + TEXT(".") + ClockName(BP))) : nullptr;
	}

	// A Blueprint dispatcher keeps the clock independent of any editor module and
	// avoids a hard reference cycle between the component and the animation class.
	static bool BuildClock(UBlueprint* Clock, FSPBlueprintToggleGeneratorResult& Result)
	{
		FEdGraphPinType Type;
		Type.PinCategory = K2::PC_MCDelegate;
		if (!FBlueprintEditorUtils::AddMemberVariable(Clock, Frame, Type))
		{
			return false;
		}
		auto* Signature = FBlueprintEditorUtils::CreateNewGraph(Clock, Frame, UEdGraph::StaticClass(), K2::StaticClass());
		if (!Signature)
		{
			return false;
		}
		const auto* Schema = GetDefault<K2>();
		Signature->bEditable = false;
		Schema->CreateDefaultNodesForGraph(*Signature);
		Schema->CreateFunctionGraphTerminators(*Signature, static_cast<UClass*>(nullptr));
		Schema->AddExtraFunctionFlags(Signature, FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public);
		Schema->MarkFunctionEntryAsEditable(Signature, true);
		Clock->DelegateSignatureGraphs.Add(Signature);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Clock);

		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Clock);
		auto* Property = FindFProperty<FMulticastDelegateProperty>(Clock->SkeletonGeneratedClass, Frame);
		if (!Graph || !Property)
		{
			return false;
		}
		UK2Node_Event* Event = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			auto* Existing = Cast<UK2Node_Event>(Node);
			if (Existing && Existing->GetFunctionName() == TEXT("ReceiveTick"))
			{
				Event = Existing;
				break;
			}
		}
		if (!Event)
		{
			Event = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Event>(Graph, FVector2D(0, 640),
				EK2NewNodeFlags::None, [](UK2Node_Event* Node)
				{
					Node->EventReference.SetExternalMember(TEXT("ReceiveTick"), UActorComponent::StaticClass());
					Node->bOverrideFunction = true;
				});
		}
		if (!Event)
		{
			return false;
		}
		Event->SetEnabledState(ENodeEnabledState::Enabled);
		auto* Broadcast = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_CallDelegate>(Graph,
			FVector2D(Event->NodePosX + 390, Event->NodePosY), EK2NewNodeFlags::None,
			[Property](UK2Node_CallDelegate* Node) { Node->SetFromProperty(Property, true, Property->GetOwnerClass()); });
		if (!Broadcast || !Connect(Event->FindPin(K2::PN_Then), Broadcast->FindPin(K2::PN_Execute), Result, TEXT("Plot clock frame")))
		{
			return false;
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Clock);
		FKismetEditorUtilities::CompileBlueprint(Clock);
		return Clock->Status != BS_Error;
	}

	static UClass* GetClockClass(UAnimBlueprint* BP, FSPBlueprintToggleGeneratorResult& Result)
	{
		const FString Name = ClockName(BP);
		const FString PackageName = ClockPackage(BP);
		const bool bTemporary = PackageName == BP->GetOutermost()->GetName();
		UBlueprint* Clock = Find(BP);
		if (!Clock && !bTemporary && FPackageName::DoesPackageExist(PackageName))
		{
			Clock = LoadObject<UBlueprint>(nullptr, *(PackageName + TEXT(".") + Name));
			if (!Clock)
			{
				Result.Errors.Add(FString::Printf(TEXT("Cannot load the existing plot clock at %s."), *PackageName));
				return nullptr;
			}
		}
		if (!Clock)
		{
			UPackage* Package = bTemporary ? BP->GetOutermost() : CreatePackage(*PackageName);
			if (!Package || FindObject<UObject>(Package, *Name))
			{
				Result.Errors.Add(FString::Printf(TEXT("Cannot create the plot clock at %s."), *PackageName));
				return nullptr;
			}
			Clock = FKismetEditorUtilities::CreateBlueprint(UActorComponent::StaticClass(), Package, FName(*Name), BPTYPE_Normal);
			if (!Clock || !BuildClock(Clock, Result))
			{
				Result.Errors.Add(FString::Printf(TEXT("Could not generate the plot clock %s."), *Name));
				return nullptr;
			}
			if (!bTemporary)
			{
				FAssetRegistryModule::AssetCreated(Clock);
				Clock->MarkPackageDirty();
				Result.Messages.Add(FString::Printf(TEXT("Save and cook %s with your Animation Blueprint."), *Name));
			}
		}
		UClass* Class = Clock->GeneratedClass;
		auto* Dispatcher = Class ? FindFProperty<FMulticastDelegateProperty>(Class, Frame) : nullptr;
		if (Clock->ParentClass != UActorComponent::StaticClass() || Clock->Status == BS_Error ||
			!Dispatcher || !Dispatcher->SignatureFunction || Dispatcher->SignatureFunction->NumParms ||
			!Class->GetDefaultObject<UActorComponent>()->PrimaryComponentTick.bCanEverTick)
		{
			Result.Errors.Add(FString::Printf(TEXT("%s is not a compatible SP plot clock."), *Name));
			return nullptr;
		}
		return Class;
	}

	bool Attach(UAnimBlueprint* BP, UEdGraphPin* Exec, UEdGraphPin* Controller,
		TArray<UEdGraphNode*>& Nodes, FVector2D Pos, FSPBlueprintToggleGeneratorResult& Result)
	{
		UEdGraph* Graph = BP ? FBlueprintEditorUtils::FindEventGraph(BP) : nullptr;
		UK2Node_CustomEvent* Callback = nullptr;
		if (Graph)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				auto* Custom = Cast<UK2Node_CustomEvent>(Node);
				if (Custom && Custom->CustomFunctionName == Tick)
				{
					Callback = Custom;
					break;
				}
			}
		}
		if (!Callback || !Exec || !Controller)
		{
			Result.Errors.Add(TEXT("Missing the SP plot tick event or controller."));
			return false;
		}
		UClass* Class = GetClockClass(BP, Result);
		if (!Class)
		{
			return false;
		}
		auto* Property = FindFProperty<FMulticastDelegateProperty>(Class, Frame);
		auto Setup = [Property, Class](UK2Node_BaseMCDelegate* Node) { Node->SetFromProperty(Property, false, Class); };
		auto* Lookup = SpawnCall(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"), Pos + FVector2D(-320, 370), Result);
		auto* Valid = SpawnCall(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValid"), Pos + FVector2D(0, 230), Result);
		auto* Exists = SpawnBranch(Graph, Pos);
		auto* Add = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_AddComponentByClass>(Graph,
			Pos + FVector2D(370, 220), EK2NewNodeFlags::None);
		auto* Clear = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_ClearDelegate>(Graph,
			Pos + FVector2D(840, 0), EK2NewNodeFlags::None, Setup);
		auto* Bind = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_AddDelegate>(Graph,
			Pos + FVector2D(1230, 0), EK2NewNodeFlags::None, Setup);
		if (!Lookup || !Valid || !Exists || !Add || !Clear || !Bind)
		{
			Result.Errors.Add(TEXT("Could not create plot clock nodes."));
			return false;
		}
		Nodes.Append({ Lookup, Valid, Exists, Add, Clear, Bind });
		const auto* Schema = GetDefault<K2>();
		Schema->TrySetDefaultObject(*Lookup->FindPinChecked(TEXT("ComponentClass")), Class);
		Schema->TrySetDefaultObject(*Add->GetClassPin(), Class);

		// GetComponentByClass is pure and is reevaluated after the optional creation.
		// A clock belongs to one controller and one Animation Blueprint. Rebinding
		// replaces the previous weak listener when the player's instance is rebuilt.
		auto* Instance = Lookup->FindPin(K2::PN_ReturnValue);
		Connect(Controller, FindSelfPin(Lookup), Result, TEXT("Look up plot clock"));
		Connect(Controller, FindSelfPin(Add), Result, TEXT("Controller owns plot clock"));
		Connect(Instance, Valid->FindPin(TEXT("Object")), Result, TEXT("Check plot clock"));
		Connect(Valid->FindPin(K2::PN_ReturnValue), Exists->FindPin(K2::PN_Condition), Result, TEXT("Clock already exists"));
		Connect(Exec, Exists->FindPin(K2::PN_Execute), Result, TEXT("Elect plot clock listener"));
		Connect(Exists->FindPin(K2::PN_Else), Add->FindPin(K2::PN_Execute), Result, TEXT("Create plot clock"));
		Connect(Exists->FindPin(K2::PN_Then), Clear->FindPin(K2::PN_Execute), Result, TEXT("Reuse plot clock"));
		Connect(Add->GetThenPin(), Clear->FindPin(K2::PN_Execute), Result, TEXT("New plot clock"));
		Connect(Instance, FindSelfPin(Clear), Result, TEXT("Clear previous clock listener"));
		Connect(Instance, FindSelfPin(Bind), Result, TEXT("Bind active clock listener"));
		Connect(Clear->FindPin(K2::PN_Then), Bind->FindPin(K2::PN_Execute), Result, TEXT("Replace clock listener"));
		Connect(Callback->FindPin(UK2Node_Event::DelegateOutputName), Bind->GetDelegatePin(), Result, TEXT("Plot clock callback"));
		return Result.Errors.IsEmpty();
	}
}
