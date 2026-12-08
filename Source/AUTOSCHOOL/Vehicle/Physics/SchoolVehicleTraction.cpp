// противобуксовочная система

#include "Vehicle/SchoolVehiclePawn.h"

// ограничение тяги при пробуксовке
void ASchoolVehiclePawn::UpdateTraction(float Dt)
{
    for (auto& W : WheelStates)
        W.TCSBrakeNm = 0.f;
    bTCSActive = false;
    TCSTorqueScale = 1.f;

    // условия работы системы
    if (!bTCSEnabled || !bESCEnabled || SpeedKmh < 8.f || Throttle < 0.12f || Brake > 0.12f ||
        ParkingBrakeAmount > 0.25f || Gear == 0 || !bEngineRunning || GearShiftRemaining > 0.f)
    {
        TCSConfirm = TCSBlend = 0;
        return;
    }

    // скольжение ведущих осей
    const float Sign = FMath::Sign(float(Gear));
    float Peak = 0;
    bool Wet = false;
    for (int32 Left = 0; Left < 4; Left += 2)
    {
        if (WheelDriveShare(Left) <= 0.f)
            continue;
        // считаем вместе оба колеса оси чтобы учесть обычный поворот
        float ExcessMS = 0.f, SpeedScale = 0.f;
        for (int32 I = Left; I <= Left + 1; ++I)
        {
            const auto& W = WheelStates[I];
            if (W.bGrounded && W.LoadN > 1.f)
            {
                ExcessMS += W.ContactSlipMS * Sign;
                SpeedScale += FMath::Max(1.f, FMath::Abs(W.ContactLongMS));
                Wet |= W.bWet;
            }
        }
        if (SpeedScale > 0.f)
            Peak = FMath::Max(Peak, ExcessMS / SpeedScale);
    }

    // целевое скольжение на сухой и мокрой дороге
    const float TargetSlip = Wet ? 0.10f : 0.14f;
    const float Error = Peak - TargetSlip;

    // подтверждение пробуксовки по времени
    TCSConfirm =
        Peak > TargetSlip + 0.10f ? FMath::Min(0.2f, TCSConfirm + Dt) : FMath::Max(0.f, TCSConfirm - Dt);
    if (TCSConfirm < 0.05f && TCSBlend < 0.01f)
        return;

    // накопление ошибки скольжения
    TCSBlend = FMath::Clamp(TCSBlend + (FMath::Clamp(Error, -0.45f, 1.2f) * 1.6f - 0.18f * TCSBlend) * Dt,
                            0.f, 0.78f);

    // ограничение тяги
    const float Cut = FMath::Clamp(TCSBlend + 0.42f * Error, 0.f, 0.84f);
    TCSTorqueScale = 1.f - Cut;
    bTCSActive = Cut > 0.015f;
}
