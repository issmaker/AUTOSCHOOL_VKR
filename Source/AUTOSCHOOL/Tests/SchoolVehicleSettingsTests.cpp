// проверяем выбор привода и помощников
// сохраняем настройки в папке проверки
#include "Vehicle/SchoolVehiclePawn.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::RunVehicleSettingsTest()
{
    Student.Vehicle = FSchoolVehiclePreferences();
    Student.Vehicle.SteeringAssist = true;
    Student.SavePreferences(StudentStorageRoot());
    SelectTrainingZone(1);
    OpenMainMenu();
    MenuPage = ESchoolMenuPage::Vehicle;
    SpeedKmh = 0.f;

    const bool Default = Student.Ready && DriveMode == ESchoolDriveMode::RWD && bABSEnabled && bESCEnabled &&
                         bTCSEnabled && bSpeedSteeringAssist &&
                         WheelDriveShare(0) == 0 && FMath::IsNearlyEqual(WheelDriveShare(2), .5f);

    FSchoolStudentProfile ManualFront;
    const bool Front = ChangeVehicleSetting(0, -1) && DriveMode == ESchoolDriveMode::FWD &&
                       FMath::IsNearlyEqual(WheelDriveShare(0), .5f) && WheelDriveShare(2) == 0 &&
                       ManualFront.LoadOrCreate(StudentStorageRoot()) && ManualFront.Vehicle.Drive == 0;
    const bool All =
        ChangeVehicleSetting(0, -1) && DriveMode == ESchoolDriveMode::AWD && WheelDriveShare(0) > 0 &&
        WheelDriveShare(2) > 0 &&
        FMath::IsNearlyEqual(
            WheelDriveShare(0) + WheelDriveShare(1) + WheelDriveShare(2) + WheelDriveShare(3), 1.f);

    const bool ABSOff = ChangeVehicleSetting(1, 1) && !bABSEnabled;
    const bool ESCOff = ChangeVehicleSetting(2, 1) && !bESCEnabled && !bTCSEnabled &&
                        !ChangeVehicleSetting(3, 1) && Student.Vehicle.TCS;
    const bool SteeringOff = ChangeVehicleSetting(4, 1) && !bSpeedSteeringAssist;
    const bool RumbleOff = ChangeVehicleSetting(5, 1) && !bRumbleEnabled;
    const bool TriggersOff = ChangeVehicleSetting(6, 1) && !bAdaptiveTriggersEnabled;

    FSchoolStudentProfile Reloaded;
    const bool Saved = Reloaded.LoadOrCreate(StudentStorageRoot()) && Reloaded.Id == Student.Id &&
                       Reloaded.Vehicle.Drive == 2 && !Reloaded.Vehicle.ABS && !Reloaded.Vehicle.ESC &&
                       Reloaded.Vehicle.TCS && !Reloaded.Vehicle.SteeringAssist && !Reloaded.Vehicle.Rumble &&
                       !Reloaded.Vehicle.Triggers;

    SpeedKmh = 10.f;
    const bool MotionGuard = !ChangeVehicleSetting(0, 1) && DriveMode == ESchoolDriveMode::AWD;
    SpeedKmh = 0.f;

    // на уроке машина возвращается к учебным настройкам
    const bool LessonFixed = SelectTrainingZone(2) && VehicleSettingsLocked() &&
                             DriveMode == ESchoolDriveMode::RWD && bABSEnabled && bESCEnabled &&
                             bTCSEnabled && !bSpeedSteeringAssist && !bRumbleEnabled &&
                             !bAdaptiveTriggersEnabled;
    OpenMainMenu();
    MenuPage = ESchoolMenuPage::Vehicle;
    const bool LockGuard = !ChangeVehicleSetting(0, 1) && !ChangeVehicleSetting(1, 1) &&
                           !ChangeVehicleSetting(2, 1) && !ChangeVehicleSetting(3, 1) &&
                           !ChangeVehicleSetting(4, 1) && !ChangeVehicleSetting(FSchoolVehiclePreferences::ResetRow, 1) &&
                           DriveMode == ESchoolDriveMode::RWD && bABSEnabled && bESCEnabled;
    const bool Comfort = ChangeVehicleSetting(5, 1) && bRumbleEnabled && bABSEnabled;

    const bool Restore = SelectTrainingZone(1) && !VehicleSettingsLocked() &&
                         DriveMode == ESchoolDriveMode::AWD && !bABSEnabled && !bESCEnabled && !bTCSEnabled &&
                         !bSpeedSteeringAssist;
    OpenMainMenu();
    MenuPage = ESchoolMenuPage::Vehicle;
    const bool Linked = ChangeVehicleSetting(2, 1) && bESCEnabled && bTCSEnabled;
    const bool Independent = ChangeVehicleSetting(3, 1) && bESCEnabled && !bTCSEnabled;
    const bool Reset = ChangeVehicleSetting(FSchoolVehiclePreferences::ResetRow, 1) && DriveMode == ESchoolDriveMode::RWD && bABSEnabled &&
                       bESCEnabled && bTCSEnabled && !bSpeedSteeringAssist && bRumbleEnabled &&
                       bAdaptiveTriggersEnabled;

    const bool Pass = Default && Front && All && ABSOff && ESCOff && SteeringOff && RumbleOff && TriggersOff &&
                      Saved && MotionGuard && LessonFixed && LockGuard && Comfort && Restore && Linked &&
                      Independent && Reset;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"default\":%d,\"fwd\":%d,\"awd\":%d,\"abs_off\":%d,\"esc_tcs_off\":%d,\"steering_off\":%d,\"rumble_off\":%d,\"triggers_off\":%d,\"persist\":%d,\"motion_guard\":%d,\"lesson_fixed\":%d,\"lesson_guard\":%d,\"comfort\":%d,\"practice_restore\":%d,\"tcs_restore\":%d,\"tcs_independent\":%d,\"reset\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Default, Front, All, ABSOff, ESCOff, SteeringOff, RumbleOff,
        TriggersOff, Saved, MotionGuard, LessonFixed, LockGuard, Comfort, Restore, Linked, Independent,
        Reset);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/VehicleSettingsReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_VEHICLE_SETTINGS_TEST %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
