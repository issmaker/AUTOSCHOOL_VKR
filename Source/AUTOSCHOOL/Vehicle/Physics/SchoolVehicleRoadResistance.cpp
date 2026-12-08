// сопротивление движению

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"

void ASchoolVehiclePawn::ApplyRoadResistance()
{
    const FVector V = Chassis->GetPhysicsLinearVelocity();
    const FVector Forward = GetActorForwardVector();
    const float LongCms = FVector::DotProduct(V, Forward);

    // демпфирование боковой и вертикальной скорости
    AccumulateForce(-(V - Forward * LongCms) * (MassKg * 0.04f));
    const float LongMS = LongCms * 0.01f;
    // сумма нагрузок на колеса в контакте
    float Load = 0;
    for (const auto& W : WheelStates)
        if (W.bGrounded)
            Load += W.LoadN;

    // сопротивление качению
    const float Rolling = RollingResistanceCoefficient * Load * FMath::Clamp(LongMS / 0.5f, -1.f, 1.f);

    // сопротивление воздуха
    const float Air = 0.5f * 1.225f * DragAreaM2 * LongMS * FMath::Abs(LongMS);
    // сила против движения
    AccumulateForce(-Forward * (Rolling + Air) * 100.f);
}
