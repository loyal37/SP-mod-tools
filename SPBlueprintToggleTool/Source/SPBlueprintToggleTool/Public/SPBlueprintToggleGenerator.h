#pragma once

#include "CoreMinimal.h"

enum class ESPBlueprintToggleMode : uint8
{
	MaterialSection,
	Texture,
	MaterialInterface,
	TextureChannelTuner
};

struct FSPTextureMaterialSlotGroup
{
	FString SourceMaterialPath;
	TArray<int32> MaterialElementIndices;
	TArray<FString> TexturePaths;
};

struct FSPMaterialVisibilityGroup
{
	TArray<int32> MaterialIDs;
};

struct FSPBlueprintToggleGeneratorParams
{
	ESPBlueprintToggleMode Mode = ESPBlueprintToggleMode::MaterialSection;
	FString AnimBlueprintPath;
	FString SaveGameBlueprintPath;
	FString ToggleVariableName;
	FString SaveVariableName;
	FString SlotName;
	FString KeyName;
	int32 MaterialID = 16;
	TArray<int32> MaterialIDs;
	bool bToggleMaterialIDsTogether = false;
	TArray<FSPMaterialVisibilityGroup> MaterialVisibilityGroups;
	bool bIncludeHiddenMaterialState = true;
	int32 InitialState = 0;
	int32 SectionIndex = 0;
	int32 LODIndex = 0;
	int32 MaterialElementIndex = 0;
	TArray<int32> MaterialElementIndices;
	FString SourceMaterialPath;
	TArray<FSPTextureMaterialSlotGroup> TextureMaterialSlotGroups;
	FString TextureParameterName;
	TArray<FString> TexturePaths;
	TArray<FString> MaterialInterfacePaths;
	bool bTuneLightMap = false;
	bool bTuneIDTexture = false;
	FString LightMapTexturePath;
	FString IDTexturePath;
	bool bGenerateInitializeGraph = true;
	bool bGenerateUpdateGraph = true;
	bool bSaveAssets = true;
};

struct FSPBlueprintToggleGeneratorResult
{
	bool bSuccess = false;
	TArray<FString> Messages;
	TArray<FString> Errors;

	FString ToDisplayString() const;
};

// ---------------------------------------------------------------------------
// Nested visibility ("toggle tree"). This is an independent entry point: it does
// not take part in ESPBlueprintToggleMode and leaves the modes above untouched.
// ---------------------------------------------------------------------------

// Visibility switches hold parts and other switches on their options. Texture and Material
// switches are leaves: they act on the material slots of their target parts, and nothing hangs
// on their options. All kinds share keys and state variables the same way.
enum class ESPNestedToggleSwitchKind : uint8
{
	Visibility,
	Texture,
	Material
};

// One target of a Texture switch: the slots of one part and one texture per option.
struct FSPNestedToggleTextureTarget
{
	// Authoring part node; reported back in error locations.
	FString PartNodeId;
	TArray<int32> MaterialIDs;
	// Material the textures belong to (the part's "By material" choice). Empty = each slot's
	// original material. A texture only applies while its slot currently shows this material.
	FString ParentMaterialPath;
	// One entry per option. Empty = the option keeps the material's own texture.
	TArray<FString> TexturePaths;
};

struct FSPNestedToggleSwitch
{
	// Identifier of the authoring node; reported back in error locations.
	FString NodeId;
	// Free-form note from the authoring node. Not shown in game: the panel row and the metadata
	// label field use the state variable name.
	FString Label;
	// Optional explicit state variable name. Empty = derived from the graph and node id.
	// Switches that share a key or an explicit variable name share one state variable.
	FString VariableName;
	// Key specification understood by the existing key parser (for example "alt 6").
	FString KeyName;
	int32 OptionCount = 2;
	int32 InitialOption = 0;
	// Optional per-option labels. Missing or empty entries are filled by the generator.
	TArray<FString> OptionLabels;
	// Parent attachment. Empty ParentNodeId = root switch.
	FString ParentNodeId;
	int32 ParentOption = INDEX_NONE;

	ESPNestedToggleSwitchKind Kind = ESPNestedToggleSwitchKind::Visibility;
	// Texture switch: the texture parameter set on every target, and the targets.
	FString TextureParameterName;
	TArray<FSPNestedToggleTextureTarget> TextureTargets;
	// Material switch: its slots (union of the target parts), the parts for error locations,
	// and one material per option. Empty = the option restores each slot's original material.
	TArray<int32> MaterialIDs;
	TArray<FString> TargetPartNodeIds;
	TArray<FString> OptionMaterialPaths;
};

struct FSPNestedTogglePathStep
{
	FString SwitchNodeId;
	int32 Option = 0;
};

struct FSPNestedTogglePart
{
	FString NodeId;
	TArray<int32> MaterialIDs;
	// Conditions from the root switch down to the option this part hangs on. Empty = always visible.
	TArray<FSPNestedTogglePathStep> Path;
};

struct FSPNestedToggleGraph
{
	// Managed region name: "SP Toggle Tree - <Name>" comment and "SPN_Apply_<Name>" event.
	FString Name;
	TArray<FSPNestedToggleSwitch> Switches;
	TArray<FSPNestedTogglePart> Parts;
	// Original material of every mesh slot (taken from the preview mesh). Required for each slot a
	// Texture or Material switch acts on: it is what an empty material option restores and the
	// material a manual-mode texture target belongs to.
	TMap<int32, FString> SlotMaterialPaths;
};

struct FSPNestedToggleIssue
{
	TArray<FString> NodeIds;
	FString Message;

	FString ToDisplayString() const;
};

struct FSPNestedToggleStateVariable
{
	FName VariableName;
	// Distinct raw key specifications that advance this variable (normally one).
	TArray<FString> KeyNames;
	int32 OptionCount = 2;
	int32 InitialOption = 0;
	// Indices into FSPNestedToggleGraph::Switches.
	TArray<int32> SwitchIndices;
};

struct FSPNestedToggleCondition
{
	int32 VariableIndex = INDEX_NONE;
	int32 Option = 0;
};

struct FSPNestedToggleCompiledPart
{
	int32 PartIndex = INDEX_NONE;
	TArray<int32> MaterialIDs;
	TArray<FSPNestedToggleCondition> Conditions;
};

// One slot of one Material switch.
struct FSPNestedToggleCompiledMaterialEffect
{
	int32 SwitchIndex = INDEX_NONE;
	int32 VariableIndex = INDEX_NONE;
	// The switch's parent path; the effect only acts while all of them hold.
	TArray<FSPNestedToggleCondition> Conditions;
	int32 MaterialID = INDEX_NONE;
	// One per option, already resolved: an empty option is the slot's original material.
	TArray<FString> OptionMaterialPaths;
};

// One slot of one Texture switch target.
struct FSPNestedToggleCompiledTextureEffect
{
	int32 SwitchIndex = INDEX_NONE;
	int32 TargetIndex = INDEX_NONE;
	int32 VariableIndex = INDEX_NONE;
	TArray<FSPNestedToggleCondition> Conditions;
	int32 MaterialID = INDEX_NONE;
	FName ParameterName;
	// Resolved: the target's material, or the slot's original material in manual mode.
	FString ParentMaterialPath;
	// One per option; empty = the parent material's own value.
	TArray<FString> TexturePaths;
};

struct FSPNestedToggleCompiledGraph
{
	FString Name;
	TArray<FSPNestedToggleStateVariable> Variables;
	// One entry per FSPNestedToggleGraph::Switches entry: its state variable index.
	TArray<int32> SwitchVariableIndices;
	TArray<FSPNestedToggleCompiledPart> Parts;
	TArray<FSPNestedToggleCompiledMaterialEffect> MaterialEffects;
	TArray<FSPNestedToggleCompiledTextureEffect> TextureEffects;
	// Sorted slots that Texture or Material switches act on, with their original materials.
	TArray<int32> EffectMaterialIDs;
	TMap<int32, FString> SlotMaterialPaths;
};

struct FSPNestedToggleGeneratorParams
{
	FString AnimBlueprintPath;
	FString SaveGameBlueprintPath;
	// Appended to every SaveGame slot name ("<Variable> <CharacterName>") so characters never share slots.
	FString CharacterName;
	int32 SectionIndex = 0;
	int32 LODIndex = 0;
	FSPNestedToggleGraph Graph;
	bool bSaveAssets = true;
};

struct FSPNestedToggleGeneratorResult
{
	bool bSuccess = false;
	TArray<FSPNestedToggleIssue> Errors;
	TArray<FString> Messages;
	// Filled on success: the state variables the generated nodes manage.
	TArray<FSPNestedToggleStateVariable> Variables;

	FString ToDisplayString() const;
};

class FSPBlueprintToggleGenerator
{
public:
	static FSPBlueprintToggleGeneratorResult Generate(const FSPBlueprintToggleGeneratorParams& Params);

	// Nested visibility: validates the condition model and resolves shared state variables
	// without touching any asset. Returns false and fills OutErrors (with node ids) on failure.
	static bool CompileNestedToggleGraph(const FSPNestedToggleGraph& Graph, FSPNestedToggleCompiledGraph& OutCompiled, TArray<FSPNestedToggleIssue>& OutErrors);
	// Nested visibility: replaces the managed "SP Toggle Tree - <Name>" region of the Animation
	// Blueprint with per-part AND conditions, per-variable key handlers and SaveGame restore.
	// Texture and Material switches are applied in the same Apply event: materials, then
	// textures, then visibility.
	static FSPNestedToggleGeneratorResult GenerateNestedVisibility(const FSPNestedToggleGeneratorParams& Params);
	static FString MakeNestedToggleApplyEventName(const FString& GraphName);
	static FString MakeNestedToggleMetadataPrefix(const FString& GraphName);
	static FString SanitizeNestedToggleGraphName(const FString& GraphName);
};
