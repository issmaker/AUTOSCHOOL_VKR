#pragma once

#include "CoreMinimal.h"

namespace SchoolCarGeometry
{
    // размеры кузова без зеркал и положение осей в системе шасси
    constexpr float HalfLengthCm = 249.f;
    constexpr float HalfWidthCm = 95.1f;
    constexpr float FrontAxleCm = 160.f;
    constexpr float RearAxleCm = -137.6f;
    constexpr float HalfTrackCm = 81.f;
    constexpr float TireRadiusCm = 35.6f;
    constexpr float WheelbaseCm = FrontAxleCm - RearAxleCm;
    constexpr float ParallelGuideRadiusCm = 485.f;
    constexpr float ReverseGuideRadiusCm = 480.f;
    inline float ParkingSteeringAngleDeg(float BaseAngleDeg)
    {
        return FMath::Min(BaseAngleDeg * (41.f / 34.f), 55.f);
    }
    inline FVector CollisionExtent() { return FVector(HalfLengthCm, HalfWidthCm, 38.f); }
}
