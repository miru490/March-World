using UnrealBuildTool;

public class WorldUEEditorTarget : TargetRules
{
    public WorldUEEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("WorldUE");
    }
}
