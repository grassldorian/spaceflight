using UnrealBuildTool;

// Registers the project's Shaders/ folder as the virtual shader path "/PlanetSim".
// Must load at PostConfigInit, before any shader compiles.
public class PlanetSimShaders : ModuleRules
{
	public PlanetSimShaders(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "RenderCore" });
	}
}
