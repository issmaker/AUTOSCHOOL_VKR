// данные скольжения шины

#pragma once
#include "CoreMinimal.h"

// классификация без изменения сил
struct FSchoolTireFeedback
{
    // скорости в м/с и нагрузка в ньютонах
    float LongMS = 0, SideMS = 0, SlipMS = 0, SlipRatio = 0, SlipAngleDeg = 0, Grip = 0, LoadN = 0;
    float SpeedKmh = 0;
    bool bGrounded = false, bWet = false, bSpin = false, bLocked = false, bDriven = false;
};

// интенсивность эффектов
struct FSchoolTireCue
{
    float Skid = 0, DriveSlip = 0;
};

FSchoolTireCue ClassifySchoolTire(const FSchoolTireFeedback& S);
