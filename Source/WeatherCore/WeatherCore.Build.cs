using UnrealBuildTool;

// Plain C++20 global weather for Earth (climate belts, storms, cloud layers) with
// no Unreal types. Like AstroCore and TerrainCore, the same sources also build
// into the standalone test runner.
public class WeatherCore : ModuleRules
{
	public WeatherCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "AstroCore", "TerrainCore" });
	}
}
