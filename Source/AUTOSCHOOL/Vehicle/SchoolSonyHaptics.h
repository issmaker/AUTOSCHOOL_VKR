// команды для геймпада и состояние подключения

#pragma once
#include "CoreMinimal.h"

struct FSchoolHapticStatus
{
    int32 CompletedWrites = 0, Failures = 0;
    uint32 LastError = 0;
    bool Configured = false, USB = false, Pending = false, Open = false;
};

class FSchoolSonyHaptics
{
  public:
    static void SetDevice(const FString& Path, int32 OutputSize, bool USB = false);
    static bool Update(float Low, float High, int32 BrakeLevel, int32 GasLevel,
                       bool bABSPulse = false, bool bTractionPulse = false);
    static FSchoolHapticStatus GetStatus();
    static void Reset();
    static bool PacketSelfTest();
};
