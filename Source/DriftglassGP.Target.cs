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
        // Keep source locations useful without embedding the build host's paths.
        if (target.Platform == UnrealTargetPlatform.Mac &&
            BuildEnvironment == TargetBuildEnvironment.Unique && target.ProjectFile != null)
        {
            AdditionalCompilerArguments =
                $"\"-ffile-prefix-map={target.ProjectFile.Directory.FullName}=DriftglassGP\" " +
                $"\"-ffile-prefix-map={ModuleRules.EngineDirectory}=Engine\"";
        }
    }
}
