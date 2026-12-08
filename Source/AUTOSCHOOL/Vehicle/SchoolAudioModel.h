// звуки машины и их громкость

#pragma once
#include "CoreMinimal.h"

// здесь собраны короткие звуки которые водитель слышит один раз
enum ESchoolAudioEvent : uint32
{
    SA_Starter = 1,
    SA_Catch = 2,
    SA_Stop = 4,
    SA_Shift = 8,
    SA_Bump = 16,
    SA_Impact = 32,
    SA_IndicatorOn = 64,
    SA_IndicatorOff = 128,
    SA_Belt = 256,
    SA_Switch = 512,
    SA_Handbrake = 1024
};

struct FSchoolAudioSample
{
    bool Running = false, Belt = false, Lights = false, Blink = false, Handbrake = false;
    int32 Gear = 0, Signal = 0;
    float RPM = 850, Throttle = 0, Load = 0, Speed = 0, Wet = 0, Skid = 0, ABS = 0, ESC = 0, TCS = 0,
          Impact = 0, Weight = 12262.5f;
    float Loads[4] = {0, 0, 0, 0};
};

struct FSchoolAudioState
{
    enum ELoop : int32 { Motor, DryRoad, WetRoad, Wind, DrySkid, WetSkid, Antilock, Stability, Traction, Loops };
    static constexpr int32 Assets = Loops + 13;
    static const TCHAR* AssetNames[Assets];
    float Gain[Loops] = {}, Pitch[Loops] = {1, 1, 1, 1, 1, 1, 1, 1, 1};
    float RPM = 850, Load = 0, Envelope = 0, Speed = 0, Wet = 0, Skid = 0, ABS = 0, ESC = 0, TCS = 0;
    float StarterDelay = 0, ShockCooldown = 0, ImpactCooldown = 0, Warmup = 0, BumpStrength = 0,
          ImpactStrength = 0;
    bool Initialized = false;
    uint32 Events = 0;
    FSchoolAudioSample Prev;
    void Advance(float Dt, const FSchoolAudioSample& S, float Master);

    void Reseed()
    {
        Initialized = false;
        StarterDelay = 0;
        Warmup = 0.8f;
        Events = 0;
        ShockCooldown = ImpactCooldown = 0;
    }
};
