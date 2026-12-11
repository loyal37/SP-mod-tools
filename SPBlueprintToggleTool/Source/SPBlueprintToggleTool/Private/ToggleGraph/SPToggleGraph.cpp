#include "SPToggleGraph.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/Skeleton.h"
#include "EdGraph/EdGraphSchema.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "SPToggleGraphNodes.h"
#include "SPToggleGraphSchema.h"

USPToggleGraph* USPToggleEdGraph::GetToggleGraphAsset() const
{
	return GetTypedOuter<USPToggleGraph>();
}

USPToggleGraph::USPToggleGraph()
{
}

UEdGraph* USPToggleGraph::EnsureGraph()
{
	if (!Graph)
	{
		USPToggleEdGraph* NewGraph = NewObject<USPToggleEdGraph>(this, TEXT("ToggleGraph"), RF_Transactional);
		NewGraph->Schema = USPToggleGraphSchema::StaticClass();
		NewGraph->GetSchema()->CreateDefaultNodesForGraph(*NewGraph);
		Graph = NewGraph;
	}
	// Older graphs may lack the trailing empty input on groups and the generate node.
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (USPToggleGraphNode* ToggleNode = Cast<USPToggleGraphNode>(Node))
		{
			ToggleNode->NormalizeDynamicInputs(false);
			ToggleNode->RefreshPinDisplayNames();
		}
	}
	return Graph;
}

FString USPToggleGraph::GetEffectiveTreeName() const
{
	const FString Trimmed = TreeName.TrimStartAndEnd();
	return Trimmed.IsEmpty() ? GetName() : Trimmed;
}

UAnimBlueprint* USPToggleGraph::LoadAnimBlueprint() const
{
	return AnimBlueprint.IsNull() ? nullptr : AnimBlueprint.LoadSynchronous();
}

USkeletalMesh* USPToggleGraph::ResolvePreviewMesh() const
{
	UAnimBlueprint* Anim = LoadAnimBlueprint();
	if (!Anim)
	{
		return nullptr;
	}
	USkeletalMesh* Mesh = Anim->GetPreviewMesh(false);
	if (!Mesh && Anim->TargetSkeleton)
	{
		Mesh = Anim->TargetSkeleton->GetPreviewMesh(true);
	}
	return Mesh;
}
