using UnrealBuildTool;

public class PlanetSimEditorTarget : TargetRules
{
	public PlanetSimEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "PlanetSim", "PlanetSimEditor", "PlanetSimTests" });
	}
}
