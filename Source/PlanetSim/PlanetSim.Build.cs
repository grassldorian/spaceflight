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
			"AudioExtensions",
			"Chaos",
			"Json",
			"Slate",
			"SlateCore",
			"AstroCore",
			"VesselCore",
			"TerrainCore",
			"WeatherCore",
			"EngineCore",
			"MeshDescription",
			"StaticMeshDescription",
		});
	}
}
