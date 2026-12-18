using UnrealBuildTool;

public class DriftglassGP : ModuleRules
{
    public DriftglassGP(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] {
            "InputCore", "Networking", "Sockets", "ProceduralMeshComponent", "RenderCore", "SlateCore"
        });
    }
}
