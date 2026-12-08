// подвеска

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"

// поиск контакта под колесом
bool ASchoolVehiclePawn::TraceSuspension(int32 I, const FTransform& T, const FVector& Up,
                                         const FCollisionQueryParams& Params, FHitResult& Hit, FVector& Mount,
                                         FVector& End, float& Length)
{
    auto& W = WheelStates[I];
    Mount = T.TransformPosition(WheelMountsCm[I]);

    // максимальная длина стойки в см
    const float MaxLen = RestLengthCm + DroopTravelCm;
    End = Mount - Up * (MaxLen + SchoolCarGeometry::TireRadiusCm);
    // проверка наклона поверхности
    const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Mount, End, ECC_Visibility, Params) &&
                      FVector::DotProduct(Hit.ImpactNormal, Up) > 0.35f;
    // длина стойки с учетом радиуса колеса
    Length = bHit ? FMath::Clamp(Hit.Distance - SchoolCarGeometry::TireRadiusCm, FMath::Max(0.f, RestLengthCm - BumpTravelCm),
                                 MaxLen)
                  : MaxLen;

    // сжатие подвески в см
    W.bGrounded = bHit;
    W.CompressionCm = RestLengthCm - Length;
    // сброс состояния контакта
    W.LoadN = 0;
    if (!bHit)
    {
        W.LongitudinalN = W.LateralN = 0.f;
        W.Slip = 0.f;
    }
    return bHit;
}

// сила подвески
void ASchoolVehiclePawn::ApplySuspension(int32 I, const FVector& V, const FVector& Up, const FVector& Mount)
{
    auto& W = WheelStates[I];

    // скорость сжатия подвески
    const float CompressionSpeed = -FVector::DotProduct(V, Up);

    // нагрузка от пружины и амортизатора
    W.LoadN = FMath::Clamp(SpringStiffnessNm * W.CompressionCm * 0.01f + DampingNsM * CompressionSpeed, 0.f,
                           MassKg * 9.81f * 2.f);

    // сила в точке крепления в единицах движка
    AccumulateForceAt(Up * (W.LoadN * 100.f), Mount);
}
