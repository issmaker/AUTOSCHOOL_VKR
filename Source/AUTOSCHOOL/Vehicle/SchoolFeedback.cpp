// нарастание и затухание вибрации геймпада

#include "Vehicle/SchoolFeedback.h"

void FSchoolFeedback::Pulse(ESchoolPulse Kind, float Seconds, float L, float H)
{
    // новый импульс заменяет текущий, если он такой же силы или сильнее
    if (Remaining > 0.f && FMath::Max(L, H) < FMath::Max(Low, High) * 0.65f)
        return;
    Event = Kind;
    Duration = Remaining = Seconds;
    Low = FMath::Clamp(L, 0.f, 0.25f);
    High = FMath::Clamp(H, 0.f, 0.25f);
}

void FSchoolFeedback::Advance(float Dt, const FSchoolFeedbackSample& S)
{
    Dt = FMath::Max(0.f, Dt);
    Remaining = FMath::Max(0.f, Remaining - Dt);
    BrakeCooldown = FMath::Max(0.f, BrakeCooldown - Dt);
    ShockCooldown = FMath::Max(0.f, ShockCooldown - Dt);
    StartCooldown = FMath::Max(0.f, StartCooldown - Dt);
    if (Remaining <= 0.f)
        Event = ESchoolPulse::None;
    if (!bInitialized)
    {
        bInitialized = true;
        Prev = S;
        Warmup = 0.8f;
        bMoving = S.Speed > 2.f;
        return;
    }
    if (S.bRunning != Prev.bRunning)
        Pulse(S.bRunning ? ESchoolPulse::Ignition : ESchoolPulse::EngineStop, S.bRunning ? 0.48f : 0.23f,
              S.bRunning ? 0.19f : 0.15f, 0.12f);
    if (S.Speed < 0.6f)
        bMoving = false;
    if (!bMoving && S.Speed > 2.f)
    {
        bMoving = true;
        if (S.Gas > 0.18f && S.bRunning && StartCooldown <= 0.f)
        {
            Pulse(ESchoolPulse::Launch, 0.16f, 0.12f, 0.08f);
            StartCooldown = 0.8f;
        }
    }
    if (S.Brake < 0.22f)
        bBrakeArmed = true;
    if (S.Brake > 0.58f && bBrakeArmed)
    {
        bBrakeArmed = false;
        if (Prev.Speed > 8.f && BrakeCooldown <= 0.f)
        {
            Pulse(ESchoolPulse::Brake, 0.20f, 0.16f, 0.10f);
            BrakeCooldown = 0.65f;
        }
    }
    Warmup = FMath::Max(0.f, Warmup - Dt);
    float Shock = 0;
    const float Quarter = FMath::Max(1.f, S.Weight * 0.25f);
    for (int I = 0; I < 4; ++I)
    {
        // берём прирост нагрузки и делим его на статическую нагрузку одного колеса
        const float Increase = FMath::Max(0.f, S.Loads[I] - Prev.Loads[I]);
        const float Rate = Increase / FMath::Max(Dt, 0.008f);
        if (Rate > 10000.f)
            Shock = FMath::Max(Shock, Increase / Quarter);
    }
    if (Shock < 0.13f)
        bShockArmed = true;
    if (Warmup <= 0.f && S.Speed > 2.f && Shock > 0.34f && bShockArmed && ShockCooldown <= 0.f)
    {
        const float Strength = FMath::Clamp(Shock * 0.14f, 0.10f, 0.25f);
        Pulse(ESchoolPulse::Suspension, 0.14f, Strength * 0.8f, Strength);
        ShockCooldown = 0.38f;
        bShockArmed = false;
    }
    if (Warmup <= 0.f && S.Impact > 0.15f && ShockCooldown <= 0.f)
    {
        Pulse(ESchoolPulse::Collision, 0.22f, FMath::Clamp(S.Impact * 0.2f, 0.14f, 0.25f), 0.22f);
        ShockCooldown = 0.45f;
    }
    // длительные эффекты следуют реальной активности системы и быстро затухают после её окончания
    Phase = FMath::Fmod(Phase + Dt, 100.f);
    ABSLevel = FMath::FInterpTo(ABSLevel, FMath::Clamp(S.ABS, 0.f, 1.f), Dt, S.ABS > ABSLevel ? 18.f : 24.f);
    ESCLevel = FMath::FInterpTo(ESCLevel, FMath::Clamp(S.ESC, 0.f, 1.f), Dt, S.ESC > ESCLevel ? 12.f : 22.f);
    SkidLevel =
        FMath::FInterpTo(SkidLevel, FMath::Clamp(S.Skid, 0.f, 1.f), Dt, S.Skid > SkidLevel ? 6.f : 24.f);
    if (S.ABS == 0 && ABSLevel < 0.012f)
        ABSLevel = 0;
    if (S.ESC == 0 && ESCLevel < 0.012f)
        ESCLevel = 0;
    if (S.Skid == 0 && SkidLevel < 0.012f)
        SkidLevel = 0;
    if (S.TCS > 0 && Prev.TCS <= 0)
        TCSPhase = 0;
    else
        TCSPhase = FMath::Fmod(TCSPhase + Dt, 0.75f);
    TCSLevel = FMath::FInterpTo(TCSLevel, FMath::Clamp(S.TCS, 0.f, 1.f), Dt, 18.f);
    if (S.TCS == 0 && TCSLevel < 0.012f)
        TCSLevel = 0;
    Prev = S;
}

void FSchoolFeedback::GetOutput(float& L, float& H) const
{
    const float Fade = Duration > 0.f ? FMath::Clamp(Remaining / Duration, 0.f, 1.f) : 0.f;
    float Shape = Fade;
    if (Event == ESchoolPulse::Ignition)
    {
        const float Elapsed = Duration - Remaining;
        Shape = Fade * (0.55f + 0.45f * FMath::Abs(FMath::Sin(Elapsed * 2.f * PI * 7.f)));
    }
    // при работе АБС геймпад пульсирует, при стабилизации даёт мягкие толчки
    // при скольжении шины добавляем вибрацию
    const float ABSWave = 0.28f + 0.72f * FMath::Square(FMath::Sin(Phase * PI * 9.f));
    const float ESCWave = 0.25f + 0.75f * FMath::Square(FMath::Sin(Phase * PI * 4.f));
    const float SkidWave = 0.65f + 0.35f * FMath::Square(FMath::Sin(Phase * PI * 6.f));
    L = FMath::Max(Low * Shape, FMath::Max(0.08f * ABSLevel * ABSWave, 0.12f * ESCLevel * ESCWave));
    H = FMath::Max(High * Shape, FMath::Max(0.20f * ABSLevel * ABSWave, 0.11f * SkidLevel * SkidWave));

    // при работе противобуксовочной системы чередуем короткие толчки и паузы
    const float Gate = TCSPhase < 0.19f ? FMath::Sin(PI * TCSPhase / 0.19f) : 0.f;
    H = FMath::Max(H, 0.11f * TCSLevel * Gate);
    L = FMath::Clamp(L, 0.f, 0.25f);
    H = FMath::Clamp(H, 0.f, 0.25f);
}
