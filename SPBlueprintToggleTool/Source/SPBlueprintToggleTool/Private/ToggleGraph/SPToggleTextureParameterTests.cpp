#include "SPTextureParameterMenu.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SPToggleGraph.h"
#include "SPToggleGraphCompiler.h"
#include "SPToggleGraphNodes.h"
#include "SPToggleGraphSchema.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "EdGraph/EdGraph.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPTextureParameterMenuTest,
	"SP.BlueprintToggleTool.TextureParameters.Menu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPTextureParameterMenuTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Expected = {
		TEXT("BaseMap"), TEXT("Lighting Blend Mask"), TEXT("MRA Map"), TEXT("NormalMap"), TEXT("Wet Mask")
	};
	const auto& Presets = SPTextureParameterMenu::Presets();
	if (!TestEqual(TEXT("Five quick picks before connecting any target"), Presets.Num(), Expected.Num()))
	{
		return false;
	}
	for (int32 I = 0; I < Expected.Num(); ++I)
	{
		TestTrue(TEXT("Preset order, spaces and spelling match the material editor"),
			Presets[I].Equals(Expected[I], ESearchCase::CaseSensitive));
	}
	TestTrue(TEXT("No extra parameters without targets"), SPTextureParameterMenu::OtherShared({}).IsEmpty());
	const TArray<FName> Shared = {
		TEXT("basemap"), TEXT("BaseColor"), TEXT("Cloth Detail"), TEXT("ID_Tex"), TEXT("LIGHTMAP"),
		TEXT("Lighting Blend Mask"), TEXT("MRA Map"), TEXT("NormalMap"), TEXT("cloth detail"),
		TEXT("Wet Mask"), TEXT("Wrap Mask")
	};
	const TArray<FName> Extras = { TEXT("Cloth Detail"), TEXT("Wrap Mask") };
	TestTrue(TEXT("Shared names exclude presets, legacy suggestions and duplicates"),
		SPTextureParameterMenu::OtherShared(Shared) == Extras);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSPTextureParameterGraphTest,
	"SP.BlueprintToggleTool.TextureParameters.Graph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSPTextureParameterGraphTest::RunTest(const FString& Parameters)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SPTextureParameters_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	ON_SCOPE_EXIT { Package->SetDirtyFlag(false); };
	TStrongObjectPtr<USkeletalMesh> Mesh(NewObject<USkeletalMesh>(Package, TEXT("SK_Parameters"), RF_Public | RF_Transactional));
	Mesh->GetMaterials().AddDefaulted_GetRef().MaterialSlotName = TEXT("Body");
	UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->ParentClass = UAnimInstance::StaticClass();
	Factory->bTemplate = true;
	TStrongObjectPtr<UAnimBlueprint> Anim(Cast<UAnimBlueprint>(Factory->FactoryCreateNew(
		UAnimBlueprint::StaticClass(), Package, TEXT("ABP_Parameters"), RF_Public | RF_Transactional, nullptr, GWarn)));
	if (!TestTrue(TEXT("Temporary Anim Blueprint"), Anim.IsValid()))
	{
		return false;
	}
	Anim->SetPreviewMesh(Mesh.Get(), false);
	TStrongObjectPtr<USPToggleGraph> Asset(NewObject<USPToggleGraph>(Package, TEXT("TG_Parameters"), RF_Public | RF_Transactional));
	Asset->AnimBlueprint = Anim.Get();
	UEdGraph* Graph = Asset->EnsureGraph();
	USPToggleGraphNode_Generate* Generate = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if ((Generate = Cast<USPToggleGraphNode_Generate>(Node)) != nullptr)
		{
			break;
		}
	}
	auto* Texture = Cast<USPToggleGraphNode_TextureSwitch>(FSPToggleGraphSchemaAction_NewNode::SpawnNode(
		Graph, USPToggleGraphNode_TextureSwitch::StaticClass(), FVector2D(-400, 0), nullptr, false));
	auto* Part = Cast<USPToggleGraphNode_Part>(FSPToggleGraphSchemaAction_NewNode::SpawnNode(
		Graph, USPToggleGraphNode_Part::StaticClass(), FVector2D(-800, 0), nullptr, false));
	if (!TestTrue(TEXT("Texture graph nodes"), Generate && Texture && Part))
	{
		return false;
	}
	Part->MaterialIDs = { 0 };
	Texture->KeyName = TEXT("K");
	if (!TestTrue(TEXT("Connect target"), Graph->GetSchema()->TryCreateConnection(Part->GetOutputPin(), Texture->GetDynamicInputPin(0)))
		|| !TestTrue(TEXT("Connect switch"), Graph->GetSchema()->TryCreateConnection(Texture->GetOutputPin(), Generate->GetInputPin())))
	{
		return false;
	}

	// Check the editable node and the compiler model without loading any game material.
	TArray<FString> Names = SPTextureParameterMenu::Presets();
	Names.Add(TEXT("Custom  Mask"));
	Names.Add(TEXT("BaseColor"));
	for (const FString& Name : Names)
	{
		Texture->SetParameterNameInline(TEXT("  ") + Name + TEXT("  "));
		TestTrue(TEXT("Only surrounding whitespace is removed"), Texture->ParameterName.Equals(Name, ESearchCase::CaseSensitive));
		TestFalse(TEXT("Reselecting the same parameter is a no-op"), Texture->SetParameterNameInline(Name));
		TestTrue(TEXT("Collapsed summary preserves parameter"), Texture->GetCollapsedSummary().EndsWith(Name, ESearchCase::CaseSensitive));
		FSPNestedToggleGraph Model;
		TArray<FSPNestedToggleIssue> Errors;
		TArray<FString> Warnings;
		if (!TestTrue(TEXT("Compile the texture switch to a model"), FSPToggleGraphCompiler::CompileToModel(Asset.Get(), Model, Errors, Warnings))
			|| !TestEqual(TEXT("One compiled switch"), Model.Switches.Num(), 1))
		{
			return false;
		}
		TestTrue(TEXT("Compiled parameter preserves spelling and internal spaces"),
			Model.Switches[0].TextureParameterName.Equals(Name, ESearchCase::CaseSensitive));
	}
	return true;
}

#endif
