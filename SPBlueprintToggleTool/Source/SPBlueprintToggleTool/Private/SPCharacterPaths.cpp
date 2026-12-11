#include "SPCharacterPaths.h"

#include "Algo/AllOf.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"

namespace SPCharacterPaths
{
	USkeletalMesh* FindSkeletalMesh(const FString& CharacterFolder, FString& OutError)
	{
		if (!FPackageName::IsValidLongPackageName(CharacterFolder))
		{
			OutError = TEXT("Character Folder must be a valid /Game path.");
			return nullptr;
		}

		FARFilter Filter;
		Filter.PackagePaths.Add(FName(*CharacterFolder));
		Filter.ClassPaths.Add(USkeletalMesh::StaticClass()->GetClassPathName());
		Filter.bRecursivePaths = true;
		Filter.bRecursiveClasses = true;

		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		TArray<FAssetData> MeshAssets;
		AssetRegistryModule.Get().GetAssets(Filter, MeshAssets);
		for (const TCHAR* NameFragment : { TEXT("_Body"), TEXT("_skin"), TEXT("") })
		{
			for (const FAssetData& Asset : MeshAssets)
			{
				if (!*NameFragment || Asset.AssetName.ToString().Contains(NameFragment, ESearchCase::IgnoreCase))
				{
					if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset.GetAsset()))
					{
						return Mesh;
					}
				}
			}
		}

		OutError = FString::Printf(TEXT("No Skeletal Mesh was found under %s."), *CharacterFolder);
		return nullptr;
	}

	FString GetCharacterName(const FString& CharacterFolder)
	{
		FString Path = CharacterFolder.TrimStartAndEnd();
		FPaths::NormalizeDirectoryName(Path);
		const FString HeroPrefix = FString(HeroRoot) + TEXT("/");
		const bool bHeroFolder = Path.StartsWith(HeroPrefix, ESearchCase::IgnoreCase);
		if (Path.Equals(HeroRoot, ESearchCase::IgnoreCase))
		{
			return FString();
		}
		if (bHeroFolder)
		{
			Path.RightChopInline(HeroPrefix.Len());
		}

		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("/"), true);
		static const TSet<FName> StructuralFolders = { TEXT("Role"), TEXT("Default"), TEXT("Meshes"), TEXT("Combat"), TEXT("Show") };
		while (!Segments.IsEmpty() && StructuralFolders.Contains(FName(*Segments.Last())))
		{
			Segments.Pop(EAllowShrinking::No);
		}
		if (Segments.IsEmpty())
		{
			return FString();
		}

		FString Name = bHeroFolder ? Segments[0] : Segments.Last();
		int32 Separator = INDEX_NONE;
		if (Name.FindChar(TEXT('_'), Separator) && Separator > 0 && Separator + 1 < Name.Len()
			&& Algo::AllOf(FStringView(Name).Left(Separator), [](TCHAR Ch) { return FChar::IsDigit(Ch); }))
		{
			Name.RightChopInline(Separator + 1);
		}
		return ObjectTools::SanitizeObjectName(Name);
	}

	FString MakeCharacterScopedSlotName(const FString& VariableName, const FString& CharacterFolder)
	{
		FString SlotName = VariableName.TrimStartAndEnd();
		const FString CharacterName = GetCharacterName(CharacterFolder);
		if (!SlotName.IsEmpty() && !CharacterName.IsEmpty())
		{
			SlotName += TEXT(" ") + CharacterName;
		}
		return SlotName;
	}
}
