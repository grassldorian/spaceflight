using UnrealBuildTool;

public class PlanetSimTarget : TargetRules
{
	public PlanetSimTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PlanetSim");
	}
}
