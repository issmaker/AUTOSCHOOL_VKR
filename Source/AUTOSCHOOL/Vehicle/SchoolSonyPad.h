// состояние кнопок, осей и триггеров контроллера

#pragma once
#include "CoreMinimal.h"

struct FSchoolSonyFrame
{
    bool bConnected = false;
    float Steer = 0, LookX = 0, LookY = 0, Gas = 0, Brake = 0;
    uint8 Face = 0, Shoulders = 0, Extra = 0, Hat = 8;
    uint8 PressedFace = 0, PressedShoulders = 0, PressedExtra = 0;
};

class FSchoolSonyPad
{
  public:
    static FSchoolSonyFrame Poll();
    static void Close();
    static int32 ReportId();
    static int32 FeatureAttempts();
    static bool IsForeground();
};
