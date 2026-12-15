using UnrealBuildTool;

// Registers the project's Shaders/ folder as the virtual shader path "/PlanetSim".
// Must load at PostConfigInit, before any shader compiles. Also draws the clouds near the camera (CloudPass).
public class PlanetSimShaders : ModuleRules
{
	public PlanetSimShaders(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "RenderCore", "Renderer", "RHI" });
	}
}
