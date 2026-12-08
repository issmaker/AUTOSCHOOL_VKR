// состояния абс и эск

#pragma once
#include "CoreMinimal.h"

// регуляторы учебной модели
struct FSchoolABSChannel
{
    // доля тормозного момента и время индикации
    float Pressure = 1.f;
    float ActivityHold = 0.f;
    bool bActive = false;

    void Reset()
    {
        Pressure = 1.f;
        ActivityHold = 0.f;
        bActive = false;
    }

    // расчет допустимого тормозного момента
    float Modulate(float Dt, bool Enabled, bool Grounded, float LongV, float WheelRadius,
                   float OmegaBeforeBrake, float WheelInertia, float Demand, float CurrentOmega,
                   float AvailableFrictionN = 2000.f, float StiffnessN = 18000.f, float Drive = 0.f);
};

// результат коррекции курса
struct FSchoolESCDecision
{
    int32 Wheel = INDEX_NONE;
    float Torque = 0, Error = 0, DesiredYaw = 0;
    bool bUndersteer = false;
};

struct FSchoolESC
{
    // расчет коррекции по скоростям и геометрии
    static FSchoolESCDecision Solve(float Vx, float Vy, float ActualYaw, float SteerRad, float Wheelbase,
                                    float Track, float Mu, float Mass, const bool Ground[4],
                                    bool FrontAxleLocked = false, bool RearAxleLocked = false);
};
