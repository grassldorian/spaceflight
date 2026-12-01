using UnrealBuildTool;

// Plain C++20 vessel logic (parts, crafts, mass properties, fuel flow, staging,
// splitting) with no Unreal types. Like AstroCore, the same sources also build
// into the standalone test runner (Tools/AstroTests).
public class VesselCore : ModuleRules
{
	public VesselCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "AstroCore" });
	}
}
