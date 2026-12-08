// профиль физики учебной карты

#include "Vehicle/SchoolVehiclePawn.h"
#include "SchoolDevelopment.h"
#include "Vehicle/Physics/SchoolDrivingProfile.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void ASchoolVehiclePawn::ApplyLevelProfile()
{
    // настройки из первого профиля уровня
    for (TActorIterator<ASchoolDrivingProfile> It(GetWorld()); It; ++It)
    {
        // индикация и звук
        bShowDebug = It->bDiagnostics && bShowDebug;
        bVehicleAudioEnabled = It->bVehicleAudio;
        VehicleAudioVolume = It->VehicleAudioVolume;

        // помощники водителя
        bABSEnabled = It->bABS;
        bESCEnabled = It->bESC;
        bTCSEnabled = It->bTCS;
        bSpeedSteeringAssist = It->bSpeedSteeringAssist;

        // обратная связь геймпада
        bRumbleEnabled = It->bHaptics;
        bAdaptiveTriggersEnabled = It->bAdaptiveTriggers;

        // привод и двигатель
        DriveMode = It->Drive;
        AWDFrontShare = It->FrontShare;
        PeakTorqueNm = It->EnginePeakNm;
        break;
    }

    // параметры запуска для тестов
    const TCHAR* Cmd = SchoolDevelopmentCommandLine();
    if (FParse::Param(Cmd, TEXT("SchoolNoDebug")))
        bShowDebug = false;
    if (FParse::Param(Cmd, TEXT("SchoolNoABS")))
        bABSEnabled = false;
    // ткс работает только вместе с эск
    if (FParse::Param(Cmd, TEXT("SchoolNoESC")))
        bESCEnabled = bTCSEnabled = false;
    if (FParse::Param(Cmd, TEXT("SchoolFullSteering")))
        bSpeedSteeringAssist = false;
    if (FParse::Param(Cmd, TEXT("SchoolNoTCS")))
        bTCSEnabled = false;
    if (FParse::Param(Cmd, TEXT("SchoolNoHaptics")))
        bRumbleEnabled = bAdaptiveTriggersEnabled = false;
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_LEVEL_PROFILE ABS=%d ESC=%d Rumble=%d Triggers=%d PeakNm=%.1f"),
           bABSEnabled, bESCEnabled, bRumbleEnabled, bAdaptiveTriggersEnabled, PeakTorqueNm);
}
