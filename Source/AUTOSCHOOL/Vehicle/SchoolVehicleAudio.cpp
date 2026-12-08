// добавляем звук к машине

#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/SchoolMotorWave.h"
#include "SchoolDevelopment.h"
#include "Vehicle/SchoolTireFeedback.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Sound/SoundWave.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

// готовим мотор и загружаем звуки дороги и приборов
void ASchoolVehiclePawn::InitVehicleAudio()
{
    const TCHAR* Cmd = SchoolDevelopmentCommandLine();
    if (FParse::Param(Cmd, TEXT("SchoolNoAudio")))
        bVehicleAudioEnabled = false;
    float V = VehicleAudioVolume;
    if (FParse::Value(Cmd, TEXT("SchoolAudioVolume="), V))
        VehicleAudioVolume = FMath::Clamp(V, 0.f, 1.f);
    AudioWaves.SetNum(FSchoolAudioState::Assets);
    VehicleAudioLoops.SetNum(FSchoolAudioState::Loops);
    AudioWaves[FSchoolAudioState::Motor] = NewObject<USchoolMotorWave>(this);
    AudioAssetCount = 0;
    for (int I = 1; I < FSchoolAudioState::Assets; ++I)
    {
        const TCHAR* Name = FSchoolAudioState::AssetNames[I];
        AudioWaves[I] = LoadObject<USoundWave>(
            nullptr, *FString::Printf(TEXT("/Game/AUTOSCHOOL/Vehicle/Audio/%s.%s"), Name, Name));
        if (AudioWaves[I])
            ++AudioAssetCount;
        else
            UE_LOG(LogTemp, Warning, TEXT("SCHOOL_AUDIO_MISSING %s"), Name);
    }
    bVehicleAudioPlayback = bVehicleAudioEnabled && !FApp::IsUnattended() &&
                            !FParse::Param(Cmd, TEXT("NoSound")) && GetNetMode() != NM_DedicatedServer;
    if (bVehicleAudioPlayback)
    {
        for (int I = 0; I < FSchoolAudioState::Loops; ++I)
        {
            if (!AudioWaves[I])
                continue;
            UAudioComponent* C = NewObject<UAudioComponent>(this);
            AddInstanceComponent(C);
            C->SetupAttachment(Chassis);
            C->bAutoDestroy = false;
            C->bStopWhenOwnerDestroyed = true;
            C->bAllowSpatialization = false;
            C->SetAutoActivate(false);
            C->SetSound(AudioWaves[I]);
            C->SetVolumeMultiplier(0.f);
            C->RegisterComponent();
            C->Play();
            VehicleAudioLoops[I] = C;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_AUDIO_INIT assets=%d/%d loops=%d output=%d volume=%.2f"),
           AudioAssetCount, FSchoolAudioState::Assets - 1, VehicleAudioLoops.Num(), bVehicleAudioPlayback,
           VehicleAudioVolume);
}

void ASchoolVehiclePawn::StopVehicleAudio()
{
    for (auto& Sound : VehicleOneShots)
        if (Sound.IsValid())
            Sound->Stop();
    VehicleOneShots.Reset();
    for (auto& C : VehicleAudioLoops)
        if (C)
        {
            C->Stop();
            C->DestroyComponent();
            C = nullptr;
        }
    bVehicleAudioPlayback = false;
}

// читаем обороты скорость и состояние колёс
void ASchoolVehiclePawn::UpdateVehicleAudio(float Dt)
{
    FSchoolAudioSample S;
    S.Running = bEngineRunning;
    S.RPM = EngineRPM;
    S.Throttle = Throttle;
    S.Speed = SpeedKmh;
    S.Load = FMath::Clamp(
        FMath::Max(0.f, EngineTorqueNm) / FMath::Max(PeakTorqueNm, 1.f) * .72f + Throttle * .28f, 0.f, 1.f);
    S.Gear = Gear;
    S.Signal = TurnSignal;
    S.Blink = BlinkTime < .45f;
    S.Belt = bBeltFastened;
    S.Lights = bHeadlights;
    S.Handbrake = ParkingBrakeAmount > .5f;
    S.Impact = PendingImpact;
    S.Weight = MassKg * 9.81f;
    int Contacts = 0, Wet = 0;
    for (int I = 0; I < 4; ++I)
    {
        const auto& W = WheelStates[I];
        S.Loads[I] = W.LoadN;
        if (!W.bGrounded)
            continue;
        ++Contacts;
        if (W.bWet)
            ++Wet;
        FSchoolTireFeedback F;
        F.LongMS = W.ContactLongMS;
        F.SideMS = W.ContactSideMS;
        F.SlipMS = W.ContactSlipMS;
        F.SlipRatio = W.Slip;
        F.SlipAngleDeg = W.SlipAngleDeg;
        F.Grip = W.GripUsage;
        F.LoadN = W.LoadN;
        F.SpeedKmh = SpeedKmh;
        F.bGrounded = W.bGrounded;
        F.bWet = W.bWet;
        F.bSpin = W.bWheelSpin;
        F.bLocked = W.bWheelLocked;
        F.bDriven = WheelDriveShare(I) > 0.f;
        const auto Cue = ClassifySchoolTire(F);
        S.Skid = FMath::Max(S.Skid, FMath::Max(Cue.Skid, Cue.DriveSlip));
        if (W.bABSActive)
            S.ABS = FMath::Max(S.ABS, 1.f - W.ABSPressure);
    }
    S.Wet = Contacts ? float(Wet) / Contacts : 0.f;
    S.ESC = bESCActive ? FMath::Clamp(ESCBrakeNm / 420.f, 0.f, 1.f) : 0.f;
    float TCBrake = 0;
    for (const auto& W : WheelStates)
        TCBrake = FMath::Max(TCBrake, W.TCSBrakeNm);
    S.TCS =
        bTCSActive ? FMath::Clamp(FMath::Max(TCBrake / 300.f, (1.f - TCSTorqueScale) * .6f), 0.f, 1.f) : 0.f;
    if (bABSActive)
        S.ABS = FMath::Max(S.ABS, .2f);
    if (!Contacts)
    {
        S.Speed = 0;
        S.Skid = 0;
    }
    const bool Muted = IsVehicleAudioMuted();
    const float Master = bVehicleAudioEnabled && !Muted ? FMath::Clamp(VehicleAudioVolume, 0.f, 1.f) : 0.f;
    AudioState.Advance(Dt, S, Master);
    // в меню сразу отключаем звук
    if (Muted)
    {
        for (float& Gain : AudioState.Gain)
            Gain = 0.f;
        AudioState.Events = 0;
        for (auto& Sound : VehicleOneShots)
            if (Sound.IsValid())
                Sound->Stop();
        VehicleOneShots.Reset();
    }
    else
        VehicleOneShots.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Sound)
                                  { return !Sound.IsValid() || !Sound->IsPlaying(); });
    if (bVehicleAudioPlayback)
    {
        CastChecked<USchoolMotorWave>(AudioWaves[FSchoolAudioState::Motor])->SetEngine(AudioState.RPM, AudioState.Load);
        for (int I = 0; I < VehicleAudioLoops.Num(); ++I)
            if (auto* C = VehicleAudioLoops[I].Get())
            {
                C->SetVolumeMultiplier(AudioState.Gain[I]);
                C->SetPitchMultiplier(AudioState.Pitch[I]);
            }
        auto Play = [&](int EventIndex, float Gain, float Pitch = 1.f)
        {
            const int I = FSchoolAudioState::Loops + EventIndex;
            if (AudioWaves.IsValidIndex(I) && AudioWaves[I] && Master > 0.001f)
                if (auto* Sound = UGameplayStatics::SpawnSound2D(this, AudioWaves[I], Master * Gain, Pitch))
                    VehicleOneShots.Add(Sound);
        };
        const uint32 E = AudioState.Events;
        if (E & SA_Starter)
            Play(0, .45f);
        if (E & SA_Catch)
            Play(1, .35f);
        if (E & SA_Stop)
            Play(2, .39f);
        if (E & SA_Shift)
        {
            Play(3 + (AudioShiftVariant++ & 1), .32f);
        }
        if (E & SA_Bump)
        {
            Play(5 + (AudioBumpVariant++ & 1), .29f * AudioState.BumpStrength);
        }
        if (E & SA_Impact)
            Play(7, .48f * AudioState.ImpactStrength);
        if (E & SA_IndicatorOn)
            Play(8, .36f);
        if (E & SA_IndicatorOff)
            Play(9, .32f);
        if (E & SA_Belt)
            Play(10, .31f);
        if (E & SA_Switch)
            Play(11, .28f);
        if (E & SA_Handbrake)
            Play(12, .30f);
    }
}

void ASchoolVehiclePawn::RunAudioUnitTests()
{
    USchoolMotorWave* Motor = NewObject<USchoolMotorWave>(this);
    Motor->SetEngine(1600.f, .5f);
    int16 Samples[DEFAULT_PROCEDURAL_SOUNDWAVE_BUFFER_SIZE] = {};
    const int32 GeneratedBytes = Motor->GeneratePCMData(reinterpret_cast<uint8*>(Samples), UE_ARRAY_COUNT(Samples));
    int32 Peak = 0;
    for (int16 Sample : Samples)
        Peak = FMath::Max(Peak, FMath::Abs(static_cast<int32>(Sample)));
    const bool MotorPlays = GeneratedBytes > 0 && GeneratedBytes <= static_cast<int32>(sizeof(Samples)) &&
                            Peak > 100 && Peak < 32000;
    FSchoolAudioState A;
    FSchoolAudioSample S;
    for (float& N : S.Loads)
        N = 3065.f;
    const float Step = 1.f / 60.f;
    const float Master = .60f;
    A.Advance(Step, S, Master);
    bool Silent = true;
    for (float V : A.Gain)
        Silent &= V < .0001f;
    S.Running = true;
    A.Advance(Step, S, Master);
    const bool Start = (A.Events & SA_Starter) != 0;
    bool Catch = false;
    for (int I = 0; I < 90; ++I)
    {
        A.Advance(Step, S, Master);
        Catch |= (A.Events & SA_Catch) != 0;
    }
    const bool Idle = A.Gain[FSchoolAudioState::Motor] > .24f && A.Gain[FSchoolAudioState::DryRoad] == 0;
    float MaxGainStep = 0, MaxPitchStep = 0, MaxSum = 0;
    bool Finite = true;
    float PeakABS = 0, PeakESC = 0, PeakTCS = 0;
    int StartEdges = 0, ShiftEdges = 0;
    for (int I = 0; I < 720; ++I)
    {
        const float T = I * Step;
        S.RPM = T < 6 ? FMath::Lerp(850.f, 6300.f, T / 6) : FMath::Lerp(6300.f, 1100.f, (T - 6) / 6);
        S.Throttle = T < 6 ? .9f : 0.f;
        S.Load = S.Throttle;
        S.Speed = T < 6 ? 100 * T / 6 : 100 * (12 - T) / 6;
        S.Wet = I > 300 && I < 450 ? 1.f : 0.f;
        S.Skid = I > 360 && I < 420 ? .8f : 0.f;
        S.ABS = I > 500 && I < 540 ? .8f : 0.f;
        S.Gear = I < 240 ? 1 : I < 480 ? 2 : 3;
        S.ESC = I > 240 && I < 300 ? .7f : 0.f;
        S.TCS = I > 80 && I < 150 ? .8f : 0.f;
        float G[FSchoolAudioState::Loops], P[FSchoolAudioState::Loops];
        for (int J = 0; J < FSchoolAudioState::Loops; ++J)
        {
            G[J] = A.Gain[J];
            P[J] = A.Pitch[J];
        }
        A.Advance(Step, S, Master);
        float Sum = 0;
        for (int J = 0; J < FSchoolAudioState::Loops; ++J)
        {
            MaxGainStep = FMath::Max(MaxGainStep, FMath::Abs(A.Gain[J] - G[J]));
            MaxPitchStep = FMath::Max(MaxPitchStep, FMath::Abs(A.Pitch[J] - P[J]));
            Sum += A.Gain[J];
            Finite &= FMath::IsFinite(A.Gain[J]) && FMath::IsFinite(A.Pitch[J]) && A.Gain[J] >= 0 &&
                      A.Pitch[J] >= .45f && A.Pitch[J] <= 2.f;
        }
        MaxSum = FMath::Max(MaxSum, Sum);
        PeakABS = FMath::Max(PeakABS, A.Gain[FSchoolAudioState::Antilock]);
        PeakESC = FMath::Max(PeakESC, A.Gain[FSchoolAudioState::Stability]);
        PeakTCS = FMath::Max(PeakTCS, A.Gain[FSchoolAudioState::Traction]);
        StartEdges += (A.Events & SA_Starter) ? 1 : 0;
        ShiftEdges += (A.Events & SA_Shift) ? 1 : 0;
    }
    S.Signal = 1;
    S.Blink = true;
    A.Advance(Step, S, Master);
    bool Click = (A.Events & SA_IndicatorOn) != 0;
    S.Blink = false;
    A.Advance(Step, S, Master);
    Click &= (A.Events & SA_IndicatorOff) != 0;
    S.Running = false;
    S.Speed = 0;
    S.Skid = S.ABS = S.ESC = S.TCS = 0;
    S.RPM = 0;
    S.Signal = 0;
    A.Advance(Step, S, Master);
    const bool Stop = (A.Events & SA_Stop) != 0;
    for (int I = 0; I < 180; ++I)
        A.Advance(Step, S, Master);
    bool Fade = true;
    for (float V : A.Gain)
        Fade &= V < .001f;
    const bool Pass = MotorPlays && Silent && Start && Catch && Idle && Finite && MaxGainStep < .06f &&
                      MaxPitchStep < .10f && MaxSum < 1.10f && StartEdges == 0 && ShiftEdges == 3 && Click &&
                      Stop && Fade && PeakABS > .05f && PeakESC > .03f && PeakTCS > .03f &&
                      AudioAssetCount == FSchoolAudioState::Assets - 1 && AudioWaves[FSchoolAudioState::Motor] != nullptr;
    const FString R = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"assets\":%d,\"startup\":%d,\"catch\":%d,\"idle\":%d,\"stop\":%d,\"indicator\":%d,\"fade_to_silence\":%d,\"finite\":%d,\"shift_edges\":%d,\"max_gain_change_per_frame\":%.6f,\"max_pitch_change_per_frame\":%.6f,\"max_sum_gain\":%.6f,\"master\":%.2f,\"peak_abs_gain\":%.6f,\"peak_esc_gain\":%.6f,\"peak_tcs_gain\":%.6f}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), AudioAssetCount, Start, Catch, Idle, Stop, Click, Fade, Finite,
        ShiftEdges, MaxGainStep, MaxPitchStep, MaxSum, Master, PeakABS, PeakESC, PeakTCS);
    FFileHelper::SaveStringToFile(
        R, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/AudioUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_AUDIO_UNIT %s"), *R);
    FPlatformMisc::RequestExit(false);
}
