// рулевое управление

#include "Vehicle/SchoolVehiclePawn.h"

float ASchoolVehiclePawn::SteeringReferenceDeg() const
{
    return Steering * SteeringLimitDeg();
}

float ASchoolVehiclePawn::SteeringLimitDeg() const
{
    const float SpeedMagnitudeKmh = FMath::Abs(SpeedKmh);
    float NormalAngle = MaxSteeringDeg;
    if (bSpeedSteeringAssist)
    {
        const float SpeedLimitedAngle = MaxSteeringDeg / (1.f + 0.015f * SpeedMagnitudeKmh);
        const float Speed = FMath::Max(1.f, SpeedMagnitudeKmh / 3.6f);

        // ограничение угла руля по скорости
        const float RoadAngle =
            FMath::RadiansToDegrees(FMath::Atan(1.35f * 9.81f * FMath::Max(.1f, WheelbaseM) / (Speed * Speed)));
        NormalAngle = FMath::Min(SpeedLimitedAngle, RoadAngle);
    }

    // дополнительный угол для манёвра вперёд и назад
    // на скорости двадцать километров в час запас плавно исчезает
    const float ParkingAngle = SchoolCarGeometry::ParkingSteeringAngleDeg(MaxSteeringDeg);
    const float ParkingWeight = 1.f - FMath::SmoothStep(8.f, 20.f, SpeedMagnitudeKmh);
    return FMath::Lerp(NormalAngle, FMath::Max(NormalAngle, ParkingAngle), ParkingWeight);
}

// углы поворота передних колес
float ASchoolVehiclePawn::WheelSteeringDeg(int32 I) const
{
    if (I < 0 || I >= 2)
        return 0;
    const float A = SteeringReferenceDeg();
    if (FMath::Abs(A) < 0.01f)
        return 0;
    const float L = FMath::Max(WheelbaseM, 0.1f);

    // геометрия аккермана
    const float R = L / FMath::Tan(FMath::DegreesToRadians(FMath::Abs(A)));
    // выбор внутреннего колеса
    const bool Inner = (A > 0 && I == 1) || (A < 0 && I == 0);
    return FMath::Sign(A) *
           FMath::RadiansToDegrees(FMath::Atan(L / FMath::Max(0.2f, R + (Inner ? -0.5f : 0.5f) * TrackM)));
}
