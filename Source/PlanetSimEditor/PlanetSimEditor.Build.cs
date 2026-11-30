using UnrealBuildTool;

// Editor-only tools: elevation-data tiler, drag-cube baker, cloud-noise baker,
// part validator (added in later phases).
public class PlanetSimEditor : ModuleRules
{
	public PlanetSimEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"PlanetSim",
		});
	}
}
