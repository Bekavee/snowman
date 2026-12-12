using UnrealBuildTool;

public class Snowman : ModuleRules
{
	public Snowman(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Default;
		bUseUnity = false; // the duel core uses short names that could collide in unity blobs

		PublicIncludePaths.AddRange(new string[] { ModuleDirectory, ModuleDirectory + "/Duel", ModuleDirectory + "/Game", ModuleDirectory + "/UI", ModuleDirectory + "/World", ModuleDirectory + "/Interact" });

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Niagara", "ProceduralMeshComponent" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "ImageCore", "AssetRegistry", "AnimGraphRuntime" });
	}
}
