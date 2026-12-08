// настройки сборки редактора

using UnrealBuildTool;
using System.Collections.Generic;
public class AUTOSCHOOLEditorTarget : TargetRules
{
    public AUTOSCHOOLEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        ExtraModuleNames.Add("AUTOSCHOOL");
    }
}
