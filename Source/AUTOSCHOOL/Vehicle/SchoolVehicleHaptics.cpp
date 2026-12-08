// связь физики автомобиля с обратной связью контроллера

#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/SchoolTireFeedback.h"
#include "Vehicle/SchoolSonyHaptics.h"
#include "Vehicle/SchoolSonyPad.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Engine.h"
#include "InputCoreTypes.h"
#include "HAL/PlatformTime.h"
#include "Components/BoxComponent.h"

void ASchoolVehiclePawn::OnChassisImpact(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent* OtherComp,
                                         FVector Impulse, const FHitResult&)
{
    if (CollisionProbeBox.IsValid() && OtherComp == CollisionProbeBox.Get() && !Impulse.IsNearlyZero())
        bCollisionProbeHit = true;
    if (Other && Other != this && !Impulse.IsNearlyZero())
        PendingImpact = FMath::Max(PendingImpact, float(Impulse.Size()) * 0.01f / FMath::Max(1.f, MassKg));
}

// формируем тактильную обратную связь по реальному состоянию колёс и систем, вывод отделён от модели
void ASchoolVehiclePawn::UpdateHaptics(float Dt)
{
    const bool SimOnly = bSelfTest || bMechanicsTest || bAccelTest || bSafetyTest || bHandlingTest;
    auto* PC = Cast<APlayerController>(Controller);
    if (!SimOnly &&
        (!PC || !PC->IsLocalController() || !FSchoolSonyPad::IsForeground() || !bNativeSonyConnected))
    {
        FSchoolSonyHaptics::Update(0, 0, 0, 0);
        Feedback.Reset();
        PendingImpact = 0;
        HapticTestTime = 0;
        return;
    }
    FSchoolFeedbackSample S;
    S.bRunning = bEngineRunning;
    S.Speed = SpeedKmh;
    S.Gas = Throttle;
    S.Brake = Brake;
    S.Weight = MassKg * 9.81f;
    S.Impact = PendingImpact;
    PendingImpact = 0;
    float Skid = 0, DriveSlip = 0;
    bool bPoweredWheelSlip = false;
    const float DriveDirection = FMath::Sign(float(Gear));
    for (int I = 0; I < 4; ++I)
    {
        const auto& W = WheelStates[I];
        S.Loads[I] = W.LoadN;
        if (W.bGrounded && W.bABSActive)
            S.ABS = FMath::Max(S.ABS, 1.f - W.ABSPressure);
        FSchoolTireFeedback Sample;
        Sample.LongMS = W.ContactLongMS;
        Sample.SideMS = W.ContactSideMS;
        Sample.SlipMS = W.ContactSlipMS;
        Sample.SlipRatio = W.Slip;
        Sample.SlipAngleDeg = W.SlipAngleDeg;
        Sample.Grip = W.GripUsage;
        Sample.LoadN = W.LoadN;
        Sample.SpeedKmh = SpeedKmh;
        Sample.bGrounded = W.bGrounded;
        Sample.bWet = W.bWet;
        Sample.bSpin = W.bWheelSpin;
        Sample.bLocked = W.bWheelLocked;
        Sample.bDriven = WheelDriveShare(I) > 0.f;
        const FSchoolTireCue Cue = ClassifySchoolTire(Sample);
        Skid = FMath::Max(Skid, Cue.Skid);
        DriveSlip = FMath::Max(DriveSlip, Cue.DriveSlip);
        if (Sample.bGrounded && Sample.bDriven && Sample.LoadN >= 250.f &&
            W.DriveTorqueNm * DriveDirection > 1.f && Sample.SlipMS * DriveDirection > 0.6f)
            bPoweredWheelSlip |= Cue.DriveSlip > 0.08f || (bTCSActive && Sample.SlipRatio * DriveDirection > 0.12f);
    }
    S.ABS = bABSActive ? FMath::Max(S.ABS, 0.25f) : 0.f;
    S.ESC = bESCActive && ESCBrakeNm > 15.f ? FMath::Clamp(ESCBrakeNm / 600.f, 0.f, 1.f) : 0.f;
    S.TCS = bTCSActive ? FMath::Max(1.f - TCSTorqueScale, DriveSlip) : 0.f;
    S.Skid = FMath::Max(Skid, bTCSActive ? 0.f : DriveSlip);

    // противобуксовочная система даёт отдельные толчки, боковое скольжение ощущается независимо

    if (bABSActive)
        S.Skid *= 0.35f;
    Feedback.Advance(Dt, S);
    float Low = 0, High = 0;
    if (bRumbleEnabled)
        Feedback.GetOutput(Low, High);
    if (!SimOnly && bRumbleEnabled && PC && SpeedKmh < 2.f && PC->WasInputKeyJustPressed(EKeys::F8))
        HapticTestTime = .35f;
    if (HapticTestTime > 0.f)
    {
        HapticTestTime = FMath::Max(0.f, HapticTestTime - Dt);
        if (SpeedKmh < 2.f)
        {
            const float Env = FMath::Sin(PI * HapticTestTime / .35f);
            Low = FMath::Max(Low, .20f * Env);
            High = FMath::Max(High, .16f * Env);
        }
        else
            HapticTestTime = 0;
    }
    if (!SimOnly)
    {
        // при ручном сцеплении левый курок управляет сцеплением
        const bool bBrakePulse = bABSActive && bAutomaticClutch && !bWaitPadPedals && NativeBrake > 0.12f;
        const bool bGasPulse = bTCSEnabled && bESCEnabled && bTCSActive && bPoweredWheelSlip &&
                              bEngineRunning && Gear != 0 && !bStartGasLatch &&
                              ClutchEngagement > 0.1f && NativeGas > 0.12f && Throttle > 0.12f && Brake < 0.12f;
        const int32 TriggerLevel = bAdaptiveTriggersEnabled ? 2 : 0;
        FSchoolSonyHaptics::Update(Low, High, TriggerLevel, TriggerLevel, bBrakePulse, bGasPulse);
    }
}
