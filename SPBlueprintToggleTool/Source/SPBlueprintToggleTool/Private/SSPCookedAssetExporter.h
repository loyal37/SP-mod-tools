#pragma once

#include "CoreMinimal.h"
#include "AssetThumbnail.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"

class SCheckBox;
class SEditableTextBox;
class SSearchBox;
class STextBlock;
class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;

struct FSPCookedAssetExportItem
{
	FString RelativeAssetPath;
	FString AssetName;
	FString FolderPath;
	FString AssetType;
	FString PlotClockPath;
	TArray<FString> SourceFiles;
	TSharedPtr<FAssetThumbnail> Thumbnail;
	int64 TotalSize = 0;
	bool bSelected = false;
};

class SSPCookedAssetExporter : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSPCookedAssetExporter) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SSPCookedAssetExporter() override;

private:
	FReply OnBrowseSourceClicked();
	FReply OnBrowseOutputClicked();
	void OnPackagerPicked(const FString& Path);
	FReply OnScanClicked();
	FReply OnSelectAllClicked();
	FReply OnClearSelectionClicked();
	FReply OnExportClicked();

	void ScanSourceDirectory();
	void ApplySearchFilter();
	void OnSearchTextChanged(const FText& NewText);
	void OnDirectoryTextCommitted(const FText& NewText, ETextCommit::Type CommitType);
	void OnExportAndPackageCheckStateChanged(ECheckBoxState NewState);
	void OnOpenOutputDirectoryCheckStateChanged(ECheckBoxState NewState);
	void OnItemCheckStateChanged(ECheckBoxState NewState, TSharedPtr<FSPCookedAssetExportItem> Item);
	TSharedRef<ITableRow> GenerateAssetRow(TSharedPtr<FSPCookedAssetExportItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void UpdateSelectionSummary();
	void ShowStatus(const FText& Text, bool bError = false) const;
	FString GetSourceDirectory() const;
	FString GetOutputDirectory() const;
	bool GetProjectAssetDirectory(const FString& CookedSourceDirectory, FString& OutProjectDirectory, FString& OutGamePath) const;
	FString GetExportRootDirectory(const FString& CookedSourceDirectory, const FString& OutputDirectory) const;
	FString GetSelectionConfigKey() const;
	void LoadSelectedAssetPaths(TSet<FString>& OutSelectedPaths) const;
	void SaveSelection() const;
	void SaveDirectories() const;
	bool ChooseDirectory(const FText& DialogTitle, const FString& DefaultPath, FString& OutDirectory) const;

	TArray<TSharedPtr<FSPCookedAssetExportItem>> AssetItems;
	TArray<TSharedPtr<FSPCookedAssetExportItem>> FilteredAssetItems;
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	TSharedPtr<SListView<TSharedPtr<FSPCookedAssetExportItem>>> AssetListView;
	FString PackagerExecutable;
	TSharedPtr<SEditableTextBox> SourceDirectoryBox;
	TSharedPtr<SEditableTextBox> OutputDirectoryBox;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SCheckBox> OverwriteCheckBox;
	TSharedPtr<SCheckBox> ExportAndPackageCheckBox;
	TSharedPtr<SCheckBox> OpenOutputDirectoryCheckBox;
	TSharedPtr<STextBlock> SelectionSummaryText;
	TSharedPtr<STextBlock> ExportStatusText;
};
