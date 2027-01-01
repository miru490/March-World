using UnrealBuildTool;

public class WorldUETarget : TargetRules
{
    public WorldUETarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("WorldUE");
    }
}
