// зависимости игрового модуля и системные библиотеки Windows

using UnrealBuildTool;
public class AUTOSCHOOL : ModuleRules
{
    public AUTOSCHOOL(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateIncludePaths.Add(ModuleDirectory);
        PublicDependencyModuleNames.AddRange(new string[] {
            "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "RenderCore", "Slate", "SlateCore", "Json", "HTTP"
        });
        PrivateDependencyModuleNames.Add("AudioExtensions");
        if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.AddRange(new string[] { "hid.lib", "user32.lib" });
    }
}
