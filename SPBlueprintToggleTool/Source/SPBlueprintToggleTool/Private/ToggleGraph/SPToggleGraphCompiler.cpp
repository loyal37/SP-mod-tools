#include "SPToggleGraphCompiler.h"

#include "Algo/Reverse.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "SPToggleGraph.h"
#include "SPToggleGraphNodes.h"
#include "SPToggleGraphSchema.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"

namespace SPToggleGraphCompiler
{
	struct FStep
	{
		const USPToggleGraphNode_Switch* Switch = nullptr;
		int32 Option = 0;
	};

	// Inputs a part, switch or group can hang on for visibility (and nesting): a switch option,
	// a group or the generate node. Texture Switch Target / Material Switch Slots inputs are not.
	static bool IsVisibilityInput(const UEdGraphPin* Pin)
	{
		return Pin && Pin->Direction == EGPD_Input && !USPToggleGraphSchema::IsEffectInput(Pin);
	}

	// Follows a visibility link to the generate node. Returns false when the chain ends elsewhere.
	// OutSteps lists (switch, option) from the root down to the attachment of the link's start.
	static bool ResolveAttachment(const UEdGraphPin* FirstTarget, TArray<FStep>& OutSteps, TSet<const UEdGraphNode*>& Visited)
	{
		OutSteps.Reset();
		const UEdGraphPin* Target = FirstTarget;
		while (Target)
		{
			const UEdGraphNode* TargetNode = Target->GetOwningNodeUnchecked();
			if (!TargetNode || Visited.Contains(TargetNode) || !IsVisibilityInput(Target))
			{
				return false;
			}
			Visited.Add(TargetNode);
			if (TargetNode->IsA<USPToggleGraphNode_Generate>())
			{
				Algo::Reverse(OutSteps);
				return true;
			}
			const UEdGraphPin* Next = nullptr;
			if (const USPToggleGraphNode_Group* Group = Cast<USPToggleGraphNode_Group>(TargetNode))
			{
				Next = Group->GetOutputPin();
			}
			else if (const USPToggleGraphNode_Switch* Switch = Cast<USPToggleGraphNode_Switch>(TargetNode))
			{
				const int32 Option = Switch->GetOptionIndex(Target);
				if (Option == INDEX_NONE)
				{
					return false;
				}
				FStep& Step = OutSteps.AddDefaulted_GetRef();
				Step.Switch = Switch;
				Step.Option = Option;
				Next = Switch->GetOutputPin();
			}
			else
			{
				return false;
			}
			Target = Next && !Next->LinkedTo.IsEmpty() ? Next->LinkedTo[0] : nullptr;
		}
		return false;
	}

	static TArray<const UEdGraphPin*> GetVisibilityLinks(const UEdGraphPin* OutputPin)
	{
		TArray<const UEdGraphPin*> Links;
		for (const UEdGraphPin* Linked : OutputPin ? OutputPin->LinkedTo : TArray<UEdGraphPin*>())
		{
			if (IsVisibilityInput(Linked))
			{
				Links.Add(Linked);
			}
		}
		return Links;
	}

	static FString PathOf(const UObject* Object)
	{
		return Object ? Object->GetPathName() : FString();
	}

	struct FPartSlotPlan
	{
		USPToggleGraphNode_Part* Part = nullptr;
		TArray<int32> IDs;
		TArray<FName> Names;
	};

	static FString JoinIDs(const TArray<int32>& IDs)
	{
		return FString::JoinBy(IDs, TEXT(", "), [](const int32 ID) { return FString::FromInt(ID); });
	}

	// Looks every Part's slot names up on the preview mesh. For Refresh (bApply) the plans hold the
	// new IDs and names of the parts that change; for Compile an ID that moved is an error.
	static FSPPartSlotReport PlanPartSlots(const USPToggleGraph* Asset, const bool bApply, TArray<FPartSlotPlan>& OutPlans)
	{
		FSPPartSlotReport Report;
		auto AddError = [&Report](const FString& NodeId, const FString& Message)
		{
			FSPNestedToggleIssue& Issue = Report.Errors.AddDefaulted_GetRef();
			if (!NodeId.IsEmpty())
			{
				Issue.NodeIds.Add(NodeId);
			}
			Issue.Message = Message;
		};
		const USkeletalMesh* Mesh = Asset ? Asset->ResolvePreviewMesh() : nullptr;
		if (!Asset || !Asset->Graph || !Mesh)
		{
			if (bApply)
			{
				AddError(FString(), TEXT("Refresh needs the Anim Blueprint's preview mesh to look the slot names up. Set a preview mesh on the Anim Blueprint."));
			}
			return Report;
		}
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		for (UEdGraphNode* Node : Asset->Graph->Nodes)
		{
			USPToggleGraphNode_Part* Part = Cast<USPToggleGraphNode_Part>(Node);
			if (!Part)
			{
				continue;
			}
			const FString Id = Part->GetNodeId();
			FPartSlotPlan Plan;
			Plan.Part = Part;
			Plan.IDs = Part->MaterialIDs;
			Plan.Names = Part->SlotNames;
			Plan.Names.SetNum(Plan.IDs.Num());
			if (!Part->SourceMaterial.IsNull())
			{
				// By material parts look their slots up again on every compile.
				if (!bApply)
				{
					continue;
				}
				const TArray<int32> Slots = USPToggleGraphNode_Part::FindSlotsUsingMaterial(Mesh, Part->SourceMaterial.LoadSynchronous());
				if (Slots.IsEmpty())
				{
					AddError(Id, FString::Printf(TEXT("%s picks slots by material %s, but the preview mesh no longer uses it."), *Id, *Part->SourceMaterial.GetAssetName()));
					continue;
				}
				TArray<FName> Names;
				for (const int32 Slot : Slots)
				{
					Names.Add(Materials[Slot].MaterialSlotName);
				}
				if (Slots != Plan.IDs)
				{
					Report.Changes.Add(FString::Printf(TEXT("%s: IDs %s -> %s (material %s)"), *Id, *JoinIDs(Plan.IDs), *JoinIDs(Slots), *Part->SourceMaterial.GetAssetName()));
				}
				if (Slots != Plan.IDs || Names != Plan.Names)
				{
					Plan.IDs = Slots;
					Plan.Names = MoveTemp(Names);
					OutPlans.Add(MoveTemp(Plan));
				}
				continue;
			}
			bool bChanged = false;
			for (int32 Index = 0; Index < Plan.IDs.Num(); ++Index)
			{
				const int32 ID = Plan.IDs[Index];
				const FName Name = Plan.Names[Index];
				if (Name.IsNone())
				{
					if (!Materials.IsValidIndex(ID))
					{
						if (bApply)
						{
							AddError(Id, FString::Printf(TEXT("%s: ID %d is not a slot of the preview mesh, which has %d slots. Pick the part's slots again."), *Id, ID, Materials.Num()));
						}
						continue;
					}
					Report.Bindings.Add(FString::Printf(TEXT("%s: ID %d -> slot %s"), *Id, ID, *Materials[ID].MaterialSlotName.ToString()));
					if (bApply)
					{
						Plan.Names[Index] = Materials[ID].MaterialSlotName;
						bChanged = true;
					}
					continue;
				}
				if (Materials.IsValidIndex(ID) && Materials[ID].MaterialSlotName == Name)
				{
					continue; // Still on its slot.
				}
				int32 Found = INDEX_NONE;
				int32 Count = 0;
				for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
				{
					if (Materials[Slot].MaterialSlotName == Name)
					{
						Found = Count++ == 0 ? Slot : Found;
					}
				}
				if (Count == 0)
				{
					AddError(Id, FString::Printf(TEXT("%s: slot %s (ID %d) is no longer on the preview mesh. Pick the part's slots again."), *Id, *Name.ToString(), ID));
				}
				else if (Count > 1)
				{
					AddError(Id, FString::Printf(TEXT("%s: the preview mesh has %d slots named %s (ID %d). Give the mesh slots unique names or pick the part's slots again."), *Id, Count, *Name.ToString(), ID));
				}
				else if (Found != ID)
				{
					if (bApply)
					{
						Report.Changes.Add(FString::Printf(TEXT("%s: ID %d -> %d (slot %s)"), *Id, ID, Found, *Name.ToString()));
						Plan.IDs[Index] = Found;
						bChanged = true;
					}
					else
					{
						AddError(Id, FString::Printf(TEXT("%s: slot %s moved from ID %d to %d on the preview mesh."), *Id, *Name.ToString(), ID, Found));
					}
				}
			}
			if (bChanged)
			{
				// Keep the IDs sorted and unique, each with its name.
				TArray<TPair<int32, FName>> Pairs;
				for (int32 Index = 0; Index < Plan.IDs.Num(); ++Index)
				{
					if (!Pairs.ContainsByPredicate([&](const TPair<int32, FName>& Pair) { return Pair.Key == Plan.IDs[Index]; }))
					{
						Pairs.Emplace(Plan.IDs[Index], Plan.Names[Index]);
					}
				}
				Pairs.Sort([](const TPair<int32, FName>& A, const TPair<int32, FName>& B) { return A.Key < B.Key; });
				Plan.IDs.Reset();
				Plan.Names.Reset();
				for (const TPair<int32, FName>& Pair : Pairs)
				{
					Plan.IDs.Add(Pair.Key);
					Plan.Names.Add(Pair.Value);
				}
				OutPlans.Add(MoveTemp(Plan));
			}
		}
		return Report;
	}
}

FString FSPPartSlotReport::ToDisplayString() const
{
	TArray<FString> Lines;
	for (const FSPNestedToggleIssue& Issue : Errors)
	{
		Lines.Add(Issue.ToDisplayString());
	}
	Lines.Append(Changes);
	if (!Bindings.IsEmpty())
	{
		Lines.Add(TEXT("Bound to slot names (check that each is the slot you meant):"));
		Lines.Append(Bindings);
	}
	if (Lines.IsEmpty())
	{
		Lines.Add(TEXT("Every Part's Material IDs match their slots on the preview mesh."));
	}
	else if (Errors.IsEmpty())
	{
		Lines.Add(FString::Printf(TEXT("Refresh updated %d part(s). Compile to apply them to the Animation Blueprint."), ChangedParts));
	}
	return FString::Join(Lines, TEXT("\n"));
}

FSPPartSlotReport FSPToggleGraphCompiler::CheckPartSlots(const USPToggleGraph* Asset)
{
	TArray<SPToggleGraphCompiler::FPartSlotPlan> Plans;
	return SPToggleGraphCompiler::PlanPartSlots(Asset, false, Plans);
}

FSPPartSlotReport FSPToggleGraphCompiler::RefreshPartSlots(USPToggleGraph* Asset)
{
	TArray<SPToggleGraphCompiler::FPartSlotPlan> Plans;
	FSPPartSlotReport Report = SPToggleGraphCompiler::PlanPartSlots(Asset, true, Plans);
	if (!Plans.IsEmpty())
	{
		const FScopedTransaction Transaction(NSLOCTEXT("SPToggleGraphCompiler", "RefreshPartSlots", "Refresh Part Material IDs"));
		for (const SPToggleGraphCompiler::FPartSlotPlan& Plan : Plans)
		{
			Plan.Part->Modify();
			Plan.Part->MaterialIDs = Plan.IDs;
			Plan.Part->SlotNames = Plan.Names;
		}
		Asset->MarkPackageDirty();
		Asset->Graph->NotifyGraphChanged();
	}
	Report.ChangedParts = Plans.Num();
	return Report;
}

bool FSPToggleGraphCompiler::CompileToModel(const USPToggleGraph* Asset, FSPNestedToggleGraph& OutModel, TArray<FSPNestedToggleIssue>& OutErrors, TArray<FString>& OutWarnings)
{
	using namespace SPToggleGraphCompiler;
	OutModel = FSPNestedToggleGraph();
	if (!Asset || !Asset->Graph)
	{
		FSPNestedToggleIssue& Issue = OutErrors.AddDefaulted_GetRef();
		Issue.Message = TEXT("The toggle graph asset has no graph.");
		return false;
	}
	OutModel.Name = Asset->GetEffectiveTreeName();
	auto AddIssue = [&OutErrors](TArray<FString> NodeIds, const FString& Message)
	{
		FSPNestedToggleIssue& Issue = OutErrors.AddDefaulted_GetRef();
		Issue.NodeIds = MoveTemp(NodeIds);
		Issue.Message = Message;
	};

	int32 GenerateCount = 0;
	for (const UEdGraphNode* Node : Asset->Graph->Nodes)
	{
		GenerateCount += Node && Node->IsA<USPToggleGraphNode_Generate>() ? 1 : 0;
	}
	if (GenerateCount == 0)
	{
		AddIssue({}, TEXT("The graph has no generate node. Add one and connect the tree to it."));
		return false;
	}

	// By material parts are looked up on the preview mesh again; warn once when it is missing.
	bool bWarnedMissingMesh = false;
	auto EffectiveIDs = [&](const USPToggleGraphNode_Part* Part)
	{
		bool bMeshMissing = false;
		TArray<int32> IDs = Part->GetEffectiveMaterialIDs(&bMeshMissing);
		if (bMeshMissing && !bWarnedMissingMesh)
		{
			bWarnedMissingMesh = true;
			OutWarnings.Add(TEXT("Parts set By material kept their stored material IDs because the Anim Blueprint has no preview mesh."));
		}
		else if (!bMeshMissing && !Part->SourceMaterial.IsNull() && IDs.IsEmpty())
		{
			AddIssue({ Part->GetNodeId() }, FString::Printf(TEXT("Part %s picks slots by material %s, but the preview mesh no longer uses it."), *Part->GetNodeId(), *Part->SourceMaterial.GetAssetName()));
		}
		return IDs;
	};

	bool bHasEffects = false;
	for (UEdGraphNode* Node : Asset->Graph->Nodes)
	{
		const USPToggleGraphNode_SwitchBase* Switch = Cast<USPToggleGraphNode_SwitchBase>(Node);
		if (!Switch)
		{
			continue;
		}
		TArray<FStep> Steps;
		TSet<const UEdGraphNode*> Visited = { Switch };
		const UEdGraphPin* Out = Switch->GetOutputPin();
		if (!Out || Out->LinkedTo.IsEmpty() || !ResolveAttachment(Out->LinkedTo[0], Steps, Visited))
		{
			OutWarnings.Add(FString::Printf(TEXT("%s is not connected to the generate node and was ignored."), *Switch->GetNodeId()));
			continue;
		}
		FSPNestedToggleSwitch& Model = OutModel.Switches.AddDefaulted_GetRef();
		Model.NodeId = Switch->GetNodeId();
		Model.Label = Switch->Label.TrimStartAndEnd();
		// Empty stays empty: the generator derives <TreeName>_<Key> so same-key switches share.
		Model.VariableName = Switch->VariableName.TrimStartAndEnd();
		Model.KeyName = Switch->KeyName.TrimStartAndEnd();
		Model.OptionCount = Switch->OptionCount;
		Model.InitialOption = Switch->InitialOption;
		Model.OptionLabels = Switch->OptionLabels;
		if (!Steps.IsEmpty())
		{
			Model.ParentNodeId = Steps.Last().Switch->GetNodeId();
			Model.ParentOption = Steps.Last().Option;
		}
		if (const USPToggleGraphNode_TextureSwitch* Texture = Cast<USPToggleGraphNode_TextureSwitch>(Switch))
		{
			bHasEffects = true;
			Model.Kind = ESPNestedToggleSwitchKind::Texture;
			Model.TextureParameterName = Texture->ParameterName.TrimStartAndEnd();
			for (int32 Input = 0; Input < Texture->GetDynamicInputCount(); ++Input)
			{
				const USPToggleGraphNode_Part* Part = Texture->GetTargetPart(Input);
				if (!Part)
				{
					continue;
				}
				FSPNestedToggleTextureTarget& Target = Model.TextureTargets.AddDefaulted_GetRef();
				Target.PartNodeId = Part->GetNodeId();
				Target.MaterialIDs = EffectiveIDs(Part);
				Target.ParentMaterialPath = Part->SourceMaterial.IsNull() ? FString() : Part->SourceMaterial.ToSoftObjectPath().ToString();
				for (int32 Option = 0; Option < Texture->OptionCount; ++Option)
				{
					const TSoftObjectPtr<UTexture> TextureAsset = Texture->GetTargetTexture(Input, Option);
					Target.TexturePaths.Add(TextureAsset.IsNull() ? FString() : TextureAsset.ToSoftObjectPath().ToString());
				}
			}
		}
		else if (const USPToggleGraphNode_MaterialSwitch* Material = Cast<USPToggleGraphNode_MaterialSwitch>(Switch))
		{
			bHasEffects = true;
			Model.Kind = ESPNestedToggleSwitchKind::Material;
			for (int32 Input = 0; Input < Material->GetDynamicInputCount(); ++Input)
			{
				if (const USPToggleGraphNode_Part* Part = Material->GetSlotsPart(Input))
				{
					Model.TargetPartNodeIds.AddUnique(Part->GetNodeId());
					for (const int32 ID : EffectiveIDs(Part))
					{
						Model.MaterialIDs.AddUnique(ID);
					}
				}
			}
			Model.MaterialIDs.Sort();
			for (int32 Option = 0; Option < Material->OptionCount; ++Option)
			{
				const TSoftObjectPtr<UMaterialInterface> MaterialAsset = Material->GetOptionMaterial(Option);
				Model.OptionMaterialPaths.Add(MaterialAsset.IsNull() ? FString() : MaterialAsset.ToSoftObjectPath().ToString());
			}
		}
	}

	for (UEdGraphNode* Node : Asset->Graph->Nodes)
	{
		const USPToggleGraphNode_Part* Part = Cast<USPToggleGraphNode_Part>(Node);
		if (!Part)
		{
			continue;
		}
		const UEdGraphPin* Out = Part->GetOutputPin();
		const TArray<const UEdGraphPin*> VisibilityLinks = GetVisibilityLinks(Out);
		if (VisibilityLinks.Num() > 1)
		{
			AddIssue({ Part->GetNodeId() }, FString::Printf(TEXT("Part %s has %d visibility connections. A part can only show through one path; Texture and Material switch inputs do not count."), *Part->GetNodeId(), VisibilityLinks.Num()));
			continue;
		}
		if (VisibilityLinks.IsEmpty())
		{
			if (!Out || Out->LinkedTo.IsEmpty())
			{
				OutWarnings.Add(FString::Printf(TEXT("Part %s is not connected and was ignored."), *Part->GetNodeId()));
			}
			continue;
		}
		TArray<FStep> Steps;
		TSet<const UEdGraphNode*> Visited = { Part };
		if (!ResolveAttachment(VisibilityLinks[0], Steps, Visited))
		{
			OutWarnings.Add(FString::Printf(TEXT("Part %s is not connected to the generate node and was ignored."), *Part->GetNodeId()));
			continue;
		}
		FSPNestedTogglePart& Model = OutModel.Parts.AddDefaulted_GetRef();
		Model.NodeId = Part->GetNodeId();
		Model.MaterialIDs = EffectiveIDs(Part);
		for (const FStep& Step : Steps)
		{
			FSPNestedTogglePathStep& PathStep = Model.Path.AddDefaulted_GetRef();
			PathStep.SwitchNodeId = Step.Switch->GetNodeId();
			PathStep.Option = Step.Option;
		}
	}

	if (bHasEffects)
	{
		// Original slot materials: what an empty material option restores, and the material a
		// manual-mode texture target belongs to.
		const USkeletalMesh* Mesh = Asset->ResolvePreviewMesh();
		if (!Mesh)
		{
			AddIssue({}, TEXT("Texture and Material switches need the Anim Blueprint's preview mesh to know each slot's original material. Set a preview mesh on the Anim Blueprint."));
		}
		else
		{
			const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
			for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
			{
				OutModel.SlotMaterialPaths.Add(Slot, PathOf(Materials[Slot].MaterialInterface));
			}
		}
	}

	if (!OutErrors.IsEmpty())
	{
		return false;
	}
	if (OutModel.Parts.IsEmpty() && !bHasEffects)
	{
		AddIssue({}, TEXT("No part, Texture Switch or Material Switch is connected to the generate node."));
		return false;
	}
	return true;
}

FSPNestedToggleGeneratorResult FSPToggleGraphCompiler::Generate(USPToggleGraph* Asset, const bool bSaveAssets)
{
	FSPNestedToggleGeneratorResult Result;
	TArray<FString> Warnings;
	// Material IDs are slot indices; slots added or removed on the mesh shift them silently.
	const FSPPartSlotReport Slots = CheckPartSlots(Asset);
	if (!Slots.Errors.IsEmpty())
	{
		Result.Errors = Slots.Errors;
		FSPNestedToggleIssue& Hint = Result.Errors.AddDefaulted_GetRef();
		Hint.Message = TEXT("Nothing was generated. Press Refresh to move the Material IDs back onto their slots (or fix the slots listed above), then Compile again.");
		return Result;
	}
	if (!Slots.Bindings.IsEmpty())
	{
		Warnings.Add(FString::Printf(TEXT("%d Material ID(s) are not bound to slot names yet. Press Refresh once to bind them, so later slot changes on the mesh can be followed."), Slots.Bindings.Num()));
	}
	FSPNestedToggleGeneratorParams Params;
	if (!CompileToModel(Asset, Params.Graph, Result.Errors, Warnings))
	{
		Result.Messages.Append(Warnings);
		return Result;
	}
	FSPNestedToggleCompiledGraph Compiled;
	if (!FSPBlueprintToggleGenerator::CompileNestedToggleGraph(Params.Graph, Compiled, Result.Errors))
	{
		Result.Messages.Append(Warnings);
		return Result;
	}
	if (Asset->AnimBlueprint.IsNull() || Asset->SaveGameBlueprint.IsNull())
	{
		FSPNestedToggleIssue& Issue = Result.Errors.AddDefaulted_GetRef();
		Issue.Message = TEXT("Set the Animation Blueprint and SaveGame Blueprint on the asset (select nothing to edit the asset).");
		Result.Messages.Append(Warnings);
		return Result;
	}
	Params.AnimBlueprintPath = Asset->AnimBlueprint.ToSoftObjectPath().ToString();
	Params.SaveGameBlueprintPath = Asset->SaveGameBlueprint.ToSoftObjectPath().ToString();
	Params.CharacterName = Asset->CharacterName.TrimStartAndEnd();
	Params.SectionIndex = Asset->SectionIndex;
	Params.LODIndex = Asset->LODIndex;
	Params.bSaveAssets = bSaveAssets;
	Result = FSPBlueprintToggleGenerator::GenerateNestedVisibility(Params);
	Result.Messages.Append(Warnings);
	return Result;
}

UEdGraphNode* FSPToggleGraphCompiler::FindNodeById(const USPToggleGraph* Asset, const FString& NodeId)
{
	if (!Asset || !Asset->Graph)
	{
		return nullptr;
	}
	for (UEdGraphNode* Node : Asset->Graph->Nodes)
	{
		if (const USPToggleGraphNode* ToggleNode = Cast<USPToggleGraphNode>(Node); ToggleNode && ToggleNode->GetNodeId() == NodeId)
		{
			return Node;
		}
	}
	return nullptr;
}
