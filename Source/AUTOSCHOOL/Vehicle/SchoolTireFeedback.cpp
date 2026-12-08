// признаки скольжения для звука и вибрации

#include "Vehicle/SchoolTireFeedback.h"

namespace
{
// плавный переход между порогами
float Ramp(float X, float Low, float High)
{
    return FMath::Clamp((X - Low) / FMath::Max(0.001f, High - Low), 0.f, 1.f);
}
}

// оценка скольжения шины
FSchoolTireCue ClassifySchoolTire(const FSchoolTireFeedback& S)
{
    FSchoolTireCue Out;
    // нет эффекта без контакта или нагрузки
    if (!S.bGrounded || S.LoadN < 250.f)
        return Out;
    const float Long = FMath::Abs(S.SlipMS);
    const float Lat = FMath::Abs(S.SideMS);
    const float Ratio = FMath::Abs(S.SlipRatio);
    const float Angle = FMath::Abs(S.SlipAngleDeg);

    // пробуксовка и блокировка на малой скорости
    if (S.bSpin && S.bDriven)
    {
        Out.DriveSlip = FMath::Max(Ramp(Long, 1.35f, 4.0f), 0.4f * Ramp(Ratio, 0.22f, 0.8f));
        return Out;
    }
    if (S.bLocked)
    {
        Out.Skid = Ramp(Long, 0.9f, 3.0f);
        return Out;
    }

    // пороги бокового скольжения
    const float Road = Ramp(S.SpeedKmh, 20.f, 42.f);
    const float LatStart = S.bWet ? FMath::Lerp(0.90f, 0.65f, Road) : FMath::Lerp(1.75f, 1.0f, Road);
    const float AngleStart = S.bWet ? FMath::Lerp(15.f, 10.f, Road) : FMath::Lerp(17.f, 10.f, Road);
    // проверка скорости угла и сцепления
    const float Lateral = Ramp(Lat, LatStart, LatStart + 1.6f) * Ramp(Angle, AngleStart, AngleStart + 13.f) *
                          Ramp(S.Grip, 0.84f, 0.99f);

    // порог продольного скольжения
    const float Longitudinal =
        Ramp(Long, 0.85f, 3.5f) * Ramp(Ratio, 0.23f, 0.80f) * Ramp(S.Grip, 0.78f, 0.99f);
    Out.Skid = FMath::Max(Longitudinal, Lateral);
    return Out;
}
