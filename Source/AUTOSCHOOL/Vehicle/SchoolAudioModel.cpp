// громкость мотора дороги и помощников

#include "Vehicle/SchoolAudioModel.h"
const TCHAR* FSchoolAudioState::AssetNames[Assets] = {
    nullptr, TEXT("SW_Road_Dry"), TEXT("SW_Road_Wet"), TEXT("SW_Wind"), TEXT("SW_Skid_Dry"),
    TEXT("SW_Skid_Wet"), TEXT("SW_ABS"), TEXT("SW_ESC"), TEXT("SW_TCS"), TEXT("SW_Starter"),
    TEXT("SW_Ignition"), TEXT("SW_Engine_Stop"), TEXT("SW_Shift_1"), TEXT("SW_Shift_2"), TEXT("SW_Bump_1"),
    TEXT("SW_Bump_2"), TEXT("SW_Impact"), TEXT("SW_Indicator_On"), TEXT("SW_Indicator_Off"),
    TEXT("SW_Belt"), TEXT("SW_Switch"), TEXT("SW_Handbrake")};

namespace
{
float Soft(float T)
{
    T = FMath::Clamp(T, 0.f, 1.f);
    return T * T * (3.f - 2.f * T);
}

float Ramp(float X, float A, float B)
{
    return Soft((X - A) / FMath::Max(.001f, B - A));
}

float Follow(float Old, float Target, float Dt, float Tau)
{
    return FMath::Lerp(Old, Target, 1.f - FMath::Exp(-Dt / FMath::Max(.001f, Tau)));
}
}

// обновляем звуки по движению машины
void FSchoolAudioState::Advance(float Dt, const FSchoolAudioSample& S, float Master)
{
    Dt = FMath::Clamp(Dt, 0.f, .1f);
    Master = FMath::Clamp(Master, 0.f, 1.f);
    Events = 0;
    BumpStrength = ImpactStrength = 0;
    if (!Initialized)
    {
        Initialized = true;
        Prev = S;
        RPM = FMath::Clamp(S.RPM, 450.f, 6600.f);
        Warmup = .8f;
    }
    ShockCooldown = FMath::Max(0.f, ShockCooldown - Dt);
    ImpactCooldown = FMath::Max(0.f, ImpactCooldown - Dt);
    Warmup = FMath::Max(0.f, Warmup - Dt);
    if (S.Running && !Prev.Running)
    {
        Events |= SA_Starter;
        StarterDelay = .22f;
        RPM = 620.f;
    }
    else if (!S.Running && Prev.Running)
    {
        Events |= SA_Stop;
        StarterDelay = 0;
    }
    if (StarterDelay > 0)
    {
        StarterDelay = FMath::Max(0.f, StarterDelay - Dt);
        if (StarterDelay <= 0 && S.Running)
            Events |= SA_Catch;
    }
    if (S.Gear != Prev.Gear)
        Events |= SA_Shift;
    if (S.Signal != Prev.Signal)
    {
        Events |= S.Signal != 0 ? SA_IndicatorOn : SA_IndicatorOff;
    }
    else if (S.Signal != 0 && S.Blink != Prev.Blink)
        Events |= S.Blink ? SA_IndicatorOn : SA_IndicatorOff;
    if (S.Belt != Prev.Belt)
        Events |= SA_Belt;
    if (S.Lights != Prev.Lights)
        Events |= SA_Switch;
    if (S.Handbrake && !Prev.Handbrake)
        Events |= SA_Handbrake;
    if (Warmup <= 0 && S.Speed > 2.f && ShockCooldown <= 0)
    {
        float Shock = 0;
        for (int I = 0; I < 4; ++I)
            if (S.Loads[I] - Prev.Loads[I] > 10000.f * Dt)
                Shock = FMath::Max(Shock, (S.Loads[I] - Prev.Loads[I]) / FMath::Max(1.f, S.Weight * .25f));
        if (Shock > .32f)
        {
            Events |= SA_Bump;
            BumpStrength = FMath::Clamp(Shock * .65f, .15f, 1.f);
            ShockCooldown = .23f;
        }
    }
    if (Warmup <= 0 && S.Impact > .16f && ImpactCooldown <= 0)
    {
        Events |= SA_Impact;
        ImpactStrength = FMath::Clamp(S.Impact / 2.5f, .12f, 1.f);
        ImpactCooldown = .28f;
    }
    // смягчаем переходы между оборотами для звука
    const float RPMTarget =
        S.Running ? FMath::Clamp(S.RPM, 500.f, 6600.f) : FMath::Clamp(S.RPM, 420.f, 6600.f);
    RPM = Follow(RPM, RPMTarget, Dt, S.Running ? .085f : .17f);
    Load = Follow(Load, S.Running ? FMath::Clamp(S.Load, 0.f, 1.f) : 0.f, Dt, .14f);
    Envelope = Follow(Envelope, S.Running && StarterDelay <= 0 ? 1.f : 0.f, Dt, S.Running ? .24f : .18f);
    Speed = Follow(Speed, FMath::Max(0.f, S.Speed), Dt, .15f);
    Wet = Follow(Wet, FMath::Clamp(S.Wet, 0.f, 1.f), Dt, .18f);
    Skid = Follow(Skid, FMath::Clamp(S.Skid, 0.f, 1.f), Dt, S.Skid > Skid ? .085f : .15f);
    ABS = Follow(ABS, FMath::Clamp(S.ABS, 0.f, 1.f), Dt, .09f);
    ESC = Follow(ESC, FMath::Clamp(S.ESC, 0.f, 1.f), Dt, .12f);
    TCS = Follow(TCS, FMath::Clamp(S.TCS, 0.f, 1.f), Dt, .12f);
    float Target[Loops] = {};
    Target[Motor] = Envelope * (.49f + .07f * Load);
    // шум шин и ветра растёт со скоростью
    const float Rolling = .27f * Ramp(Speed, 1.2f, 95.f);
    Target[DryRoad] = Rolling * (1.f - Wet);
    Target[WetRoad] = Rolling * Wet;
    Target[Wind] = .15f * Ramp(Speed, 18.f, 125.f);
    Target[DrySkid] = .29f * Skid * (1.f - Wet);
    Target[WetSkid] = .27f * Skid * Wet;
    Target[Antilock] = .23f * ABS;
    Target[Stability] = .17f * ESC * (1.f - .8f * ABS);
    Target[Traction] = .13f * TCS * (1.f - .75f * FMath::Max(ABS, ESC));
    Pitch[DryRoad] = FMath::Lerp(.82f, 1.16f, Ramp(Speed, 0.f, 110.f));
    Pitch[WetRoad] = Pitch[DryRoad];
    Pitch[Wind] = FMath::Lerp(.85f, 1.15f, Ramp(Speed, 15.f, 125.f));
    Pitch[DrySkid] = Pitch[WetSkid] = FMath::Lerp(.82f, 1.08f, Ramp(Speed, 5.f, 90.f));
    Pitch[Antilock] = Pitch[Stability] = Pitch[Traction] = 1;
    for (int I = 0; I < Loops; ++I)
    {
        // громкость меняется плавно
        Gain[I] = Follow(Gain[I], Master * Target[I], Dt, I == Motor ? .07f : .095f);
        if (Target[I] == 0 && Gain[I] < .0001f)
            Gain[I] = 0;
    }
    Prev = S;
}
