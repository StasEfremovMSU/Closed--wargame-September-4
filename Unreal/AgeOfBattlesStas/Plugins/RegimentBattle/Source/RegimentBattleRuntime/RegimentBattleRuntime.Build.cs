using UnrealBuildTool;

public class RegimentBattleRuntime : ModuleRules
{
    public RegimentBattleRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "MassEntity" });
        PrivateDependencyModuleNames.AddRange(new[] { "BattleCoreExternal", "MassCore", "Slate", "SlateCore", "InputCore", "Json",
            "GeometryCore", "GeometryFramework", "MeshDescription", "StaticMeshDescription", "Sockets" });
        if (Target.bBuildEditor)
            PrivateDependencyModuleNames.Add("ToolMenus");
        if (Target.Platform == UnrealTargetPlatform.Win64)
            PublicSystemLibraries.AddRange(new[] { "Advapi32.lib", "Winhttp.lib", "WindowsApp.lib" });
    }
}
