using UnrealBuildTool;

[SupportedPlatforms("Linux", "Mac", "Win64")]
public class DriftglassGPEditorTarget : TargetRules
{
    public DriftglassGPEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("DriftglassGP");
    }
}
