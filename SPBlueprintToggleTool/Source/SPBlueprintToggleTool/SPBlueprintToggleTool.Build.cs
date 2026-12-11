using UnrealBuildTool;

public class SPBlueprintToggleTool : ModuleRules
{
	public SPBlueprintToggleTool(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Version.MajorVersion == 5 && Target.Version.MinorVersion == 4)
		{
			PrivatePCHHeaderFile = "Private/SPBlueprintToggleToolPCH.h";
		}

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetDefinition",
				"AssetTools",
				"AssetRegistry",
				"AnimGraph",
				"BlueprintGraph",
				"ContentBrowser",
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"DesktopWidgets",
				"EditorFramework",
				"EditorStyle",
				"Engine",
				"GraphEditor",
				"ImageCore",
				"InputCore",
				"Json",
				"Kismet",
				"KismetCompiler",
				"MaterialEditor",
				"PropertyEditor",
				"Projects",
				"RenderCore",
				"RHI",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"UMG",
				"UnrealEd"
			}
		);
	}
}
