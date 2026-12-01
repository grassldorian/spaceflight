using UnrealBuildTool;

public class PlanetSim : ModuleRules
{
	public PlanetSim(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"ProceduralMeshComponent",
			"PhysicsCore",
			"RenderCore",
			"RHI",
			"Chaos",
			"Json",
			"Slate",
			"SlateCore",
			"AstroCore",
			"VesselCore",
		});
	}
}
