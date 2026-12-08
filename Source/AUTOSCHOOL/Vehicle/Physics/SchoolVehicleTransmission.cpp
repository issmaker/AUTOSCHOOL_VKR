// коробка передач и сцепление

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"

// передаточное число выбранной передачи
float ASchoolVehiclePawn::GearRatio() const
{
    if (Gear < 0)
        return -ReverseRatio;
    return ForwardRatios.IsValidIndex(Gear - 1) ? ForwardRatios[Gear - 1] : 0.f;
}

// условия переключения передачи
void ASchoolVehiclePawn::RequestGear(int32 Requested)
{
    Requested = FMath::Clamp(Requested, -1, ForwardRatios.Num());
    if (Requested == Gear || GearShiftRemaining > 0.f)
        return;

    // задний ход включаем и выключаем только на малой скорости
    if ((Gear == -1 || Requested == -1) && SpeedKmh > 3.f)
        return;
    if (!bAutomaticClutch && Requested != 0 && FMath::Max(Clutch, NativeClutch) < 0.8f)
        return;

    // при резком старте сокращаем паузу переключения
    bLaunchShift = Gear == 0 && Requested == 1 && EngineRPM > 3000.f && SpeedKmh < 5.f;
    Gear = Requested;
    GearShiftRemaining = bLaunchShift ? 0.12f : 0.28f;
}

// выбор соседней передачи
void ASchoolVehiclePawn::ShiftUp()
{
    RequestGear(Gear + 1);
}

void ASchoolVehiclePawn::ShiftDown()
{
    RequestGear(Gear - 1);
}

// переключение режима сцепления
void ASchoolVehiclePawn::ToggleClutchAssist()
{
    bAutomaticClutch = !bAutomaticClutch;
    NativeBrake = 0;
    NativeClutch = 1.f;
    ClutchEngagement = 0;
    bWaitPadPedals = true;
    GearShiftRemaining = FMath::Max(GearShiftRemaining, 0.15f);
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_CLUTCH_MODE %s"),
           bAutomaticClutch ? TEXT("ASSIST") : TEXT("MANUAL"));
}

// расчет степени замыкания сцепления
float ASchoolVehiclePawn::UpdateClutch(float Dt, float Ratio)
{
    // время до конца переключения
    GearShiftRemaining = FMath::Max(0.f, GearShiftRemaining - Dt);
    if (bLaunchShift && (SpeedKmh > 12.f || EngineRPM < 2200.f || Gear != 1))
        bLaunchShift = false;

    // команда сцепления от водителя
    float Target = 1.f - FMath::Max(Clutch, NativeClutch);
    if (bAutomaticClutch)
    {
        // скорость автомобиля и обороты вала при трогании
        const float ForwardKmh =
            FMath::Abs(FVector::DotProduct(Chassis->GetPhysicsLinearVelocity(), GetActorForwardVector())) *
            0.036f;

        const float ShaftRPM = FMath::Abs(FilteredShaftOmega * Ratio) * 60.f / (2.f * PI);
        const float LaunchRPM = IdleRPM + Throttle * 1500.f;

        // допустимое замыкание при трогании
        const float LaunchCapacity =
            FMath::Clamp((Throttle * PeakTorqueNm * 0.88f + (EngineRPM - LaunchRPM) * 0.22f) /
                             FMath::Max(1.f, ClutchCapacityNm),
                         0.f, 1.f);

        // переход к полному замыканию
        const float Blend = FMath::Clamp((ShaftRPM - (LaunchRPM - 300.f)) / 600.f, 0.f, 1.f);
        Target *= bLaunchShift ? 1.f : FMath::Lerp(LaunchCapacity, 1.f, Blend);
        if (Throttle < 0.03f && (ShaftRPM < IdleRPM + 160.f || ForwardKmh < 6.f))
            Target = 0;
        if (EngineRPM < IdleRPM * 0.86f)
            Target *= 0.2f;

        // при сильном торможении плавно выжимаем сцепление перед остановкой
        const float BrakeHold = FMath::GetMappedRangeValueClamped(FVector2D(.25f, .75f), FVector2D(0, 1), Brake);
        const float LowShaft = FMath::Clamp((IdleRPM + 250.f - ShaftRPM) / 250.f, 0.f, 1.f);
        Target *= 1.f - BrakeHold * LowShaft;
    }

    // нейтраль переключение и остановка двигателя размыкают сцепление
    if (FMath::IsNearlyZero(Ratio) || GearShiftRemaining > 0.f || !bEngineRunning)
        Target = 0;

    // плавное замыкание сцепления
    ClutchEngagement = FMath::FInterpConstantTo(
        ClutchEngagement, Target, Dt, Target < ClutchEngagement ? 12.f : (bLaunchShift ? 7.f : 3.f));
    return ClutchEngagement;
}
