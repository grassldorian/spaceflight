using UnrealBuildTool;

// Plain C++20 rocket engine design (combustion, nozzle flow, engine cycles, mass,
// test runs) with no Unreal types. Like AstroCore, the same sources also build into
// the standalone test runner.
public class EngineCore : ModuleRules
{
	public EngineCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "AstroCore", "VesselCore" });
	}
}
