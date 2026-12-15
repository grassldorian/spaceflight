using UnrealBuildTool;

// Automation tests. Private/AstroCore holds the AstroCore test cases, which are
// shared with the standalone runner (Tools/AstroTests). They register themselves
// with per-file statics, so every .cpp must compile on its own: no unity build,
// no shared PCH.
public class PlanetSimTests : ModuleRules
{
	public PlanetSimTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		FPSemantics = FPSemanticsMode.Precise;

		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private", "AstroCore"));

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"ProceduralMeshComponent",
			"AstroCore",
			"VesselCore",
			"TerrainCore",
			"WeatherCore",
			"EngineCore",
			"PlanetSim",
			"PlanetSimShaders",
		});
	}
}
