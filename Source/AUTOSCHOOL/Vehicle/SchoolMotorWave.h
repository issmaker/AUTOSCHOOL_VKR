#pragma once

#include "Vehicle/SchoolMotorTone.h"
#include "Sound/SoundWaveProcedural.h"
#include <atomic>
#include "SchoolMotorWave.generated.h"

UCLASS()
class USchoolMotorWave : public USoundWaveProcedural
{
    GENERATED_BODY()

public:
    USchoolMotorWave(const FObjectInitializer& ObjectInitializer);
    void SetEngine(float RPM, float Load);
    virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
    // игра передаёт обороты и нагрузку а звук хранит своё положение в цикле
    std::atomic<float> TargetRPM{850.f};
    std::atomic<float> TargetLoad{0.f};
    FSchoolMotorTone Tone;
};
