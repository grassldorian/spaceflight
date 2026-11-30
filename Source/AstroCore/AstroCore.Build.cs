using UnrealBuildTool;

// Plain C++20 orbital mechanics with no Unreal types. The same sources also build
// into the standalone test runner (Tools/AstroTests), so keep them engine-free.
public class AstroCore : ModuleRules
{
	public AstroCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;

		// Game targets default to /fp:fast on MSVC. Orbital maths must give the same
		// answers in the editor, the shipped game and the standalone tests.
		FPSemantics = FPSemanticsMode.Precise;

		PublicDependencyModuleNames.Add("Core");
	}
}
