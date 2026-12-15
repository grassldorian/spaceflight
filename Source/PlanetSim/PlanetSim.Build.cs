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
			"ImageCore",
			"Slate",
			"SlateCore",
			"UMG",  // FWidgetRenderer: the FC-1's screens (UI/CockpitScreens)
			"AstroCore",
			"VesselCore",
			"TerrainCore",
			"WeatherCore",
			"EngineCore",
			"PlanetSimShaders",
			"MeshDescription",
			"StaticMeshDescription",
		});

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "dinput8.lib", "dxguid.lib", "user32.lib" });  // Flight/FlightStick
		}
	}
}
