// события и настройки вибрации геймпада

#pragma once
#include "CoreMinimal.h"

enum class ESchoolPulse : uint8
{
    None,
    Ignition,
    EngineStop,
    Launch,
    Brake,
    Suspension,
    Collision
};

struct FSchoolFeedbackSample
{
    bool bRunning = false;
    float Speed = 0, Gas = 0, Brake = 0, Impact = 0, Weight = 12262.5f;
    float Loads[4] = {0, 0, 0, 0};
    float ABS = 0, ESC = 0, Skid = 0, TCS = 0;
};

struct FSchoolFeedback
{
    bool bInitialized = false, bMoving = false, bBrakeArmed = true, bShockArmed = true;
    FSchoolFeedbackSample Prev;
    float Warmup = 0, Remaining = 0, Duration = 0, Low = 0, High = 0;
    float BrakeCooldown = 0, ShockCooldown = 0, StartCooldown = 0;
    ESchoolPulse Event = ESchoolPulse::None;
    float Phase = 0, ABSLevel = 0, ESCLevel = 0, SkidLevel = 0, TCSLevel = 0, TCSPhase = 0;

    void Reset()
    {
        *this = FSchoolFeedback();
    }

    void Pulse(ESchoolPulse Kind, float Seconds, float L, float H);
    void Advance(float Dt, const FSchoolFeedbackSample& Sample);
    void GetOutput(float& L, float& H) const;
};
