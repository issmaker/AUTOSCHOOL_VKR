// типы привода
// порядок колес переднее левое переднее правое заднее левое заднее правое

#include "Vehicle/SchoolVehiclePawn.h"
#include "Engine/Engine.h"

// доля момента на колесо
float ASchoolVehiclePawn::WheelDriveShare(int32 I) const
{
    if (I < 0 || I >= 4)
        return 0;
    if (DriveMode == ESchoolDriveMode::FWD)
        return I < 2 ? 0.5f : 0.f;
    if (DriveMode == ESchoolDriveMode::RWD)
        return I >= 2 ? 0.5f : 0.f;
    // распределение момента по осям
    const float Front = FMath::Clamp(AWDFrontShare, 0.f, 1.f);
    return (I < 2 ? Front : 1.f - Front) * 0.5f;
}

// взвешенная скорость ведущих колес
float ASchoolVehiclePawn::DrivenWheelOmega() const
{
    float W = 0;
    for (int I = 0; I < 4; ++I)
        W += WheelStates[I].AngularSpeedRadS * WheelDriveShare(I);
    return W;
}

const TCHAR* ASchoolVehiclePawn::DriveModeName() const
{
    switch (DriveMode)
    {
    case ESchoolDriveMode::RWD:
        return TEXT("RWD");
    case ESchoolDriveMode::AWD:
        return TEXT("AWD");
    default:
        return TEXT("FWD");
    }
}

// переключение привода почти на месте
void ASchoolVehiclePawn::CycleDriveMode()
{
    if (SpeedKmh > 2.f || FMath::Max(GasTarget, NativeGas) > 0.05f)
    {
        return;
    }
    DriveMode = ESchoolDriveMode((uint8(DriveMode) + 1) % 3);
    FilteredShaftOmega = DrivenWheelOmega();
    ClutchEngagement = 0;
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_DRIVE_MODE %s"), DriveModeName());
}
