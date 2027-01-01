using UnrealBuildTool;

public class WorldUE : ModuleRules
{
    public WorldUE(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "AudioMixer", "AudioExtensions" });
        PrivateDependencyModuleNames.AddRange(new[] { "Slate", "SlateCore", "RenderCore", "PhysicsCore", "Chaos", "Json", "ApplicationCore", "RHI", "Renderer", "ImageWrapper", "ImageCore", "WebBrowser", "UMG" });
        PrivateDependencyModuleNames.Add("ProceduralMeshComponent");
        if (target.Platform == UnrealTargetPlatform.Win64)
        {
            PrivateDependencyModuleNames.Add("Draco");
            PublicSystemLibraries.Add("Comdlg32.lib");
            RuntimeDependencies.Add("$(ProjectDir)/Samples/*.glb", StagedFileType.NonUFS);
        }
        if (target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "MaterialEditor", "MeshDescription", "StaticMeshDescription" });
        }
    }
}
