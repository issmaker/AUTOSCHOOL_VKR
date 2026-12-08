#include "Vehicle/SchoolMotorWave.h"

USchoolMotorWave::USchoolMotorWave(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    SetSampleRate(FSchoolMotorTone::SampleRate);
    NumChannels = 1;
    Duration = INDEFINITELY_LOOPING_DURATION;
    bLooping = true;
    VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
}

void USchoolMotorWave::SetEngine(float RPM, float Load)
{
    TargetRPM.store(RPM, std::memory_order_relaxed);
    TargetLoad.store(Load, std::memory_order_relaxed);
}

int32 USchoolMotorWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
    OutAudio.SetNumUninitialized(NumSamples * sizeof(int16));
    Tone.Render(reinterpret_cast<int16*>(OutAudio.GetData()), NumSamples,
                TargetRPM.load(std::memory_order_relaxed), TargetLoad.load(std::memory_order_relaxed));
    return NumSamples;
}
