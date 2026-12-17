using UnrealBuildTool;

[SupportedPlatforms("Linux", "Mac", "Win64")]
public class DriftglassGPTarget : TargetRules
{
    public DriftglassGPTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("DriftglassGP");
    }
}
