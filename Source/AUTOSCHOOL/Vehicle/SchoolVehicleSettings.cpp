// настройки автомобиля
#include "Vehicle/SchoolVehiclePawn.h"
#include "SchoolDevelopment.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Vehicle/SchoolVehiclePaints.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

bool ASchoolVehiclePawn::VehicleSettingsLocked() const
{
    return bHasDrivingSession && Lesson.IsGraded();
}

FSchoolVehiclePreferences ASchoolVehiclePawn::CurrentVehicleSettings() const
{
    FSchoolVehiclePreferences P;
    P.Drive = int32(DriveMode);
    P.ABS = bABSEnabled;
    P.ESC = bESCEnabled;
    P.TCS = bTCSEnabled && bESCEnabled;
    P.SteeringAssist = bSpeedSteeringAssist;
    P.Rumble = bRumbleEnabled;
    P.Triggers = bAdaptiveTriggersEnabled;
    P.Paint = Student.Vehicle.Paint;
    return P;
}

bool ASchoolVehiclePawn::ApplyVehiclePaint(int32 PaintIndex)
{
    if (!Body || PaintIndex < 0 || PaintIndex >= SchoolVehiclePaints::Count)
        return false;

    const int32 Slot = Body->GetMaterialIndex(TEXT("MI_CarPaint_Black"));
    if (Slot == INDEX_NONE)
        return false;
    const TCHAR* Name = SchoolVehiclePaints::Presets[PaintIndex].AssetName;
    const FString Path = FString::Printf(TEXT("/Game/AUTOSCHOOL/Vehicle/Materials/Paints/%s.%s"), Name, Name);
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn);
    if (!Material && PaintIndex != 0)
        return false;
    Body->SetMaterial(Slot, Material);
    return true;
}

void ASchoolVehiclePawn::ApplyStudentVehicleSettings(bool Graded)
{
    if (!Student.Ready)
        return;

    if (!ApplyVehiclePaint(Student.Vehicle.Paint))
        ApplyVehiclePaint(0);

    // единые параметры оцениваемых занятий
    FSchoolVehiclePreferences P = Graded ? FSchoolVehiclePreferences() : Student.Vehicle;
    if (Graded)
    {
        // отключение помощников в сравнительном заезде
        P.SteeringAssist = false;
        if (Lesson.IsEmergency() && Lesson.bSystemsOff)
            P.ABS = P.ESC = P.TCS = false;
    }
    P.Rumble = Student.Vehicle.Rumble;
    P.Triggers = Student.Vehicle.Triggers;
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolNoHaptics")))
        P.Rumble = P.Triggers = false;

    const auto NewDrive = ESchoolDriveMode(FMath::Clamp(P.Drive, 0, 2));
    if (DriveMode != NewDrive)
    {
        DriveMode = NewDrive;
        FilteredShaftOmega = DrivenWheelOmega();
        ClutchEngagement = 0.f;
    }

    bABSEnabled = P.ABS;
    bESCEnabled = P.ESC;
    bTCSEnabled = P.TCS && P.ESC;
    bSpeedSteeringAssist = P.SteeringAssist;
    bRumbleEnabled = P.Rumble;
    bAdaptiveTriggersEnabled = P.Triggers;

    // сброс отключенных регуляторов
    if (!bABSEnabled)
    {
        bABSActive = false;
        for (auto& A : ABSChannels)
            A.Reset();
        for (auto& W : WheelStates)
        {
            W.bABSActive = false;
            W.ABSPressure = 1.f;
        }
    }
    if (!bESCEnabled)
    {
        bESCActive = bESCIntervening = false;
        ESCWheel = INDEX_NONE;
        ESCConfirm = ESCRelease = ESCBrakeNm = 0.f;
        ESCTorqueScale = 1.f;
        for (auto& W : WheelStates)
            W.ESCBrakeNm = 0.f;
    }
    if (!bTCSEnabled)
    {
        bTCSActive = false;
        TCSConfirm = TCSBlend = 0.f;
        TCSTorqueScale = 1.f;
        for (auto& W : WheelStates)
            W.TCSBrakeNm = 0.f;
    }
    if (!bRumbleEnabled)
    {
        HapticTestTime = 0.f;
        Feedback.Reset();
    }
}

bool ASchoolVehiclePawn::ChangeVehicleSetting(int32 Row, int32 Direction)
{
    if (!Student.Ready || !bLessonSelectorOpen || SpeedKmh >= .7f ||
        Chassis->GetPhysicsLinearVelocity().Size2D() >= 20.f)
    {
        MenuNotice = TEXT("Останови автомобиль для изменения настроек");
        return false;
    }

    using Settings = FSchoolVehiclePreferences;
    if (Row < 0 || Row >= Settings::RowCount || Direction == 0)
        return false;

    // раздельные учебные настройки и настройки комфорта
    const bool Locked = VehicleSettingsLocked();
    if (Locked && (Row <= 4 || Row == Settings::ResetRow))
    {
        MenuNotice = TEXT("Для учебной оценки конфигурация автомобиля фиксирована");
        return false;
    }
    if (Row == 3 && !Student.Vehicle.ESC)
    {
        MenuNotice = TEXT("Сначала включи ESC");
        return false;
    }

    const FSchoolVehiclePreferences Old = Student.Vehicle;
    auto& P = Student.Vehicle;
    switch (Row)
    {
    case 0:
        P.Drive = (P.Drive + (Direction > 0 ? 1 : 2)) % 3;
        break;
    case 1:
        P.ABS = !P.ABS;
        break;
    case 2:
        P.ESC = !P.ESC;
        break;
    case 3:
        P.TCS = !P.TCS;
        break;
    case 4:
        P.SteeringAssist = !P.SteeringAssist;
        break;
    case 5:
        P.Rumble = !P.Rumble;
        break;
    case 6:
        P.Triggers = !P.Triggers;
        break;
    case Settings::PaintRow:
        P.Paint = (P.Paint + (Direction > 0 ? 1 : SchoolVehiclePaints::Count - 1)) % SchoolVehiclePaints::Count;
        if (!ApplyVehiclePaint(P.Paint))
        {
            P = Old;
            MenuNotice = TEXT("Цвет кузова ещё не загружен");
            return false;
        }
        break;
    case Settings::ResetRow:
        P = FSchoolVehiclePreferences();
        break;
    }

    // возврат настроек при ошибке сохранения
    if (!Student.SavePreferences(StudentStorageRoot()))
    {
        P = Old;
        if (Row == Settings::PaintRow)
            ApplyVehiclePaint(Old.Paint);
        MenuNotice = TEXT("Не удалось сохранить настройки");
        return false;
    }

    ApplyStudentVehicleSettings(Locked);
    MenuNotice = TEXT("Настройки сохранены");
    return true;
}
