#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UMaterialInstanceConstant;
class UTexture2D;

struct FSPMaterialInstanceBuilderParams
{
	FString MaterialPath;
	FString InstanceName;
	FString BaseColorTexturePath;
	FString IDTexturePath;
	FString LightMapTexturePath;
	FString NormalTexturePath;
	bool bSaveAssets = true;
};

struct FSPMaterialInstanceBuilderResult
{
	bool bSuccess = false;
	FString InstancePath;
	TArray<FString> Errors;
	TArray<FString> Notes;

	FString ToDisplayString() const;
};

class FSPMaterialInstanceBuilder
{
public:
	static FSPMaterialInstanceBuilderResult Build(const FSPMaterialInstanceBuilderParams& Params);
};
