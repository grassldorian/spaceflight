using UnrealBuildTool;

// Plain C++20 planet terrain (cube-sphere mapping, height maps, noise and
// craters, quadtree level of detail, chunk meshes) with no Unreal types. Like
// AstroCore, the same sources also build into the standalone test runner.
public class TerrainCore : ModuleRules
{
	public TerrainCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "AstroCore" });
	}
}
