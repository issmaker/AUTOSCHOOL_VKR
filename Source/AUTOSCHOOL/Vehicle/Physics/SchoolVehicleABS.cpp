// антиблокировочная система

#include "Vehicle/Physics/SchoolSafety.h"
#include "Vehicle/SchoolVehiclePawn.h"

float FSchoolABSChannel::Modulate(float Dt, bool Enabled, bool Grounded, float LongV, float R,
                                  float OmegaBeforeBrake, float I, float Demand, float CurrentOmega,
                                  float AvailableFrictionN, float StiffnessN, float Drive)
{
    // условия отключения регулятора
    if (!Enabled || !Grounded || FMath::Abs(LongV) < 1.8f || Demand < 2.f)
    {
        Reset();
        return Demand;
    }
    const float Speed = FMath::Abs(LongV), Direction = FMath::Sign(LongV);
    const float Available = FMath::Max(0.f, AvailableFrictionN);

    // целевое скольжение
    const float TargetSlip = FMath::Clamp(Available / FMath::Max(1.f, StiffnessN) * 1.02f, 0.06f, 0.18f);

    // целевая скорость вращения колеса
    const float TargetOmega = (1.f - TargetSlip) * Speed / R;

    // реакция шины на торможение
    const float Reaction = FMath::Min(Available, StiffnessN * TargetSlip) * R;

    // допустимый тормозной момент
    const float Safe =
        FMath::Max(0.f, (CurrentOmega * Direction - TargetOmega) * I / FMath::Max(Dt, 0.00001f) +
                            Drive * Direction + Reaction);
    const float TargetPressure = FMath::Clamp(Safe / Demand, 0.f, 1.f);

    // сброс и восстановление давления
    Pressure = FMath::FInterpConstantTo(Pressure, TargetPressure, Dt, TargetPressure < Pressure ? 15.f : 8.f);
    const float Output = FMath::Min(Demand * Pressure, Safe);

    // задержка отключения индикатора
    if (Output < Demand * 0.98f)
        ActivityHold = 0.075f;
    else
        ActivityHold = FMath::Max(0.f, ActivityHold - Dt);
    bActive = ActivityHold > 0.f;
    return Output;
}
