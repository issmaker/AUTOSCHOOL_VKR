// двигатель

#include "Vehicle/SchoolVehiclePawn.h"

// кривая момента двигателя
float ASchoolVehiclePawn::FullLoadTorque(float RPM) const
{
    // опорные данные лада веста 21129
    // 148 нм при 4200 об/мин и 78 квт при 5800 об/мин
    // остальные точки приближенные
    static const float X[] = {0, 850, 1500, 2000, 3000, 4200, 5000, 5800, 6200, 6500};
    static const float Y[] = {55, 85, 110, 125, 140, 148, 138, 128.419f, 111, 83};

    // интерполяция и масштабирование момента
    RPM = FMath::Clamp(RPM, X[0], X[9]);
    for (int i = 1; i < 10; ++i)
        if (RPM <= X[i])
            return FMath::Lerp(Y[i - 1], Y[i], (RPM - X[i - 1]) / (X[i] - X[i - 1])) * PeakTorqueNm / 148.f;
    return Y[9] * PeakTorqueNm / 148.f;
}

// расчет тяги после коробки передач
float ASchoolVehiclePawn::UpdatePowertrain(float Step)
{
    // связь двигателя с ведущими колесами
    const float Ratio = GearRatio() * FinalDrive;
    const float WheelOmega = DrivenWheelOmega();
    FilteredShaftOmega = FMath::FInterpTo(FilteredShaftOmega, WheelOmega, Step, bLaunchShift ? 30.f : 16.f);

    // скорость первичного вала
    const float ShaftOmega = FilteredShaftOmega * Ratio;
    const float Engagement = UpdateClutch(Step, Ratio);
    const float I = FMath::Max(0.10f, EngineInertiaKgM2);

    // перевод между оборотами в минуту и радианами в секунду
    constexpr float ToOmega = 2.f * PI / 60.f, ToRPM = 60.f / (2.f * PI);

    // сброс момента при остановке двигателя
    if (!bIgnition || !bEngineRunning)
    {
        EngineRPM = FMath::FInterpConstantTo(EngineRPM, 0.f, Step, 3000.f);
        EngineTorqueNm = 0;
        ClutchTorqueNm = 0;
        bRevLimiter = false;
        return 0;
    }

    // ограничитель возвращает тягу после снижения оборотов
    if (EngineRPM >= RedlineRPM)
        bRevLimiter = true;
    else if (EngineRPM < RedlineRPM - 300.f)
        bRevLimiter = false;

    // момент двигателя с учетом потерь и холостого хода
    const float TorqueCurve = FullLoadTorque(EngineRPM);
    const float Drag = 12.f + 0.0055f * EngineRPM;
    const float IdleSupport = FMath::Clamp(Drag + (IdleRPM - EngineRPM) * 0.24f, 0.f, 95.f);

    // ограничение газа при переключении и работе помощников
    const float AppliedThrottle = GearShiftRemaining > 0.f && !bLaunchShift
                                      ? 0.f
                                      : Throttle * FMath::Min(ESCTorqueScale, TCSTorqueScale);
    EngineTorqueNm =
        bRevLimiter ? -Drag : TorqueCurve * AppliedThrottle + (IdleSupport - Drag) * (1.f - AppliedThrottle);

    // нагрузка от сцепления
    const float FreeOmega = FMath::Max(0.f, EngineRPM * ToOmega + EngineTorqueNm * Step / I);
    const float Cap = FMath::Max(0.f, ClutchCapacityNm) * Engagement;
    const float K = FMath::Max(0.f, ClutchCouplingNmPerRadS);
    ClutchTorqueNm = FMath::Clamp(K * (FreeOmega - ShaftOmega) / (1.f + K * Step / I), -Cap, Cap);

    // нет тяги на холостом ходу при отпущенном газе
    if (bAutomaticClutch && Throttle < 0.03f && FMath::Abs(ShaftOmega) * ToRPM < IdleRPM + 160.f)
        ClutchTorqueNm = FMath::Min(0.f, ClutchTorqueNm);

    // обороты двигателя после нагрузки сцепления
    const float NextOmega = FreeOmega - ClutchTorqueNm * Step / I;
    EngineRPM = FMath::Clamp(NextOmega * ToRPM, 0.f, RedlineRPM + 350.f);

    // остановка двигателя при низких оборотах
    if (!bAutomaticClutch && Engagement > 0.5f && EngineRPM < StallRPM)
    {
        StallTime += Step;
        if (StallTime > 0.18f)
        {
            bEngineRunning = false;
            EngineTorqueNm = 0;
            ClutchTorqueNm = 0;
            return 0;
        }
    }
    else
        StallTime = 0;

    // момент после коробки передач
    return ClutchTorqueNm * Ratio * TransmissionEfficiency;
}

// запуск и остановка двигателя
void ASchoolVehiclePawn::ToggleIgnition()
{
    if (bEngineRunning)
    {
        bEngineRunning = false;
        bIgnition = false;
        return;
    }

    // проверка педали при запуске на передаче с ручным сцеплением
    if (Gear != 0 && !bAutomaticClutch && FMath::Max(Clutch, NativeClutch) < 0.8f)
        return;
    bIgnition = true;
    bEngineRunning = true;
    bRevLimiter = false;
    StallTime = 0;
    EngineRPM = IdleRPM;
}
