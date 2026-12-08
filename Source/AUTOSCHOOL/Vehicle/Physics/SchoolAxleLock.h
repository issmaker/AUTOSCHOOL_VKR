#pragma once

#include "CoreMinimal.h"

struct FSchoolTireContact
{
    FVector Forward = FVector::ZeroVector;
    FVector Side = FVector::ZeroVector;
    float LongMS = 0.f;
    float SideMS = 0.f;
    float DriveNm = 0.f;
    float BrakeNm = 0.f;
};

namespace SchoolAxleLock
{
    // передаём крутящий момент от правой полуоси к левой, сохраняя суммарный момент
    template <typename TDifference>
    float TransferNm(TDifference&& OmegaDifference, float TorqueBound)
    {
        const float AtZero = OmegaDifference(0.f);
        if (FMath::Abs(AtZero) < 0.0001f)
            return 0.f;
        float Low = AtZero > 0.f ? -TorqueBound : 0.f;
        float High = AtZero > 0.f ? 0.f : TorqueBound;
        for (int32 Iteration = 0; Iteration < 18; ++Iteration)
        {
            const float Mid = 0.5f * (Low + High);
            const float Error = OmegaDifference(Mid);
            if (FMath::Abs(Error) < 0.0001f)
                return Mid;
            if (Error > 0.f)
                High = Mid;
            else
                Low = Mid;
        }
        return 0.5f * (Low + High);
    }
}
