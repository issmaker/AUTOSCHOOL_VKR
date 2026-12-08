// тормоза

#include "Vehicle/SchoolVehiclePawn.h"
#include "Engine/World.h"

void ASchoolVehiclePawn::ToggleParkingBrake()
{
    bParkingBrakeLatched = !bParkingBrakeLatched;
}

// плавное изменение ручника
void ASchoolVehiclePawn::UpdateBrakes(float Dt)
{
    const float Target = FMath::Max(FMath::Max(Handbrake, NativeHandbrake), bParkingBrakeLatched ? 1.f : 0.f);
    ParkingBrakeAmount =
        FMath::FInterpConstantTo(ParkingBrakeAmount, Target, Dt, Target > ParkingBrakeAmount ? 9.f : 14.f);
}

// запрос момента рабочего и заднего стояночного тормозов
float ASchoolVehiclePawn::GetWheelBrakeTorque(int32 I) const
{
    return Brake * BrakeTorqueNm + (I >= 2 ? ParkingBrakeAmount * HandbrakeTorqueNm : 0.f);
}

// удержание на малой скорости
float ASchoolVehiclePawn::GetHoldingForce(int32 I, float LongV, const FVector& Forward, float Braking,
                                          float R, float Step, float ExistingFx) const
{
    if (Braking <= 0.f || FMath::Abs(LongV) >= 1.f)
        return ExistingFx;

    // удержание ручником на задней оси
    if (I >= 2 && ParkingBrakeAmount > 0.25f && Brake < 0.05f)
    {
        const FVector Gravity(0, 0, GetWorld()->GetGravityZ() * 0.01f);

        // компенсация силы тяжести на уклоне
        const float GravityComp = -0.5f * MassKg * FVector::DotProduct(Gravity, Forward);

        // гашение остаточной скорости
        const float VelocityComp = -LongV * MassKg * 0.5f / Step;
        return FMath::Clamp(GravityComp + VelocityComp, -Braking / R, Braking / R);
    }
    // предел удерживающей силы по тормозному моменту
    return FMath::Clamp(-LongV * MassKg * 0.25f / Step, -Braking / R, Braking / R);
}
