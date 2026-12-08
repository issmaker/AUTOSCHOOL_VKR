// курсовая устойчивость

#include "Vehicle/Physics/SchoolSafety.h"
#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"

// расчет нужной коррекции курса
FSchoolESCDecision FSchoolESC::Solve(float Vx, float Vy, float ActualYaw, float SteerRad, float Wheelbase,
                                     float Track, float Mu, float Mass, const bool Ground[4],
                                     bool FrontAxleLocked, bool RearAxleLocked)
{
    FSchoolESCDecision D;
    if (Vx < 5.56f)
        return D; // только вперед примерно от 20 км/ч

    // ожидаемая скорость поворота кузова с учетом сцепления
    const float MaxYaw = FMath::Max(0.05f, Mu) * 9.81f / Vx;
    D.DesiredYaw = FMath::Clamp(Vx * FMath::Tan(SteerRad) / FMath::Max(0.1f, Wheelbase), -MaxYaw, MaxYaw);

    // боковое скольжение задней части кузова
    const float RearSlip = FMath::Atan2(Vy - ActualYaw * Wheelbase * 0.5f, Vx);
    const float ExcessSlip = FMath::Sign(RearSlip) *
                             FMath::Max(0.f, FMath::Abs(RearSlip) - FMath::DegreesToRadians(2.f));

    // отклонение от ожидаемого поворота кузова
    D.Error = D.DesiredYaw - ActualYaw + 1.15f * ExcessSlip;
    if (FMath::Abs(D.Error) < 0.12f)
        return D;
    const bool RightCorrection = D.Error > 0.f;
    D.bUndersteer = FMath::Abs(D.DesiredYaw) > 0.10f && D.Error * D.DesiredYaw > 0.f &&
                    D.DesiredYaw * ActualYaw >= 0.f && FMath::Abs(ActualYaw) < FMath::Abs(D.DesiredYaw);

    // выбор колеса для торможения
    const int32 Preferred = D.bUndersteer ? (RightCorrection ? 3 : 2) : (RightCorrection ? 1 : 0);
    const int32 Alternate = D.bUndersteer ? (RightCorrection ? 1 : 0) : (RightCorrection ? 3 : 2);

    // на заблокированной оси колеса нельзя тормозить по отдельности
    const auto CanBrakeOneWheel = [&](int32 I) {
        return Ground[I] && !(I < 2 ? FrontAxleLocked : RearAxleLocked);
    };
    D.Wheel = CanBrakeOneWheel(Preferred) ? Preferred : (CanBrakeOneWheel(Alternate) ? Alternate : INDEX_NONE);
    if (D.Wheel == INDEX_NONE)
        return D;

    // тормозной момент для коррекции курса
    const float YawNm = FMath::Clamp(Mass * 1.8f * FMath::Abs(D.Error), 0.f, 2200.f);
    D.Torque = FMath::Clamp(YawNm / FMath::Max(0.3f, Track * 0.5f) * 0.32f, 0.f, 900.f);
    return D;
}

// включение стабилизации и применение коррекции
void ASchoolVehiclePawn::UpdateStability(float Dt)
{
    // сброс команд помощников
    bABSActive = false;
    bESCActive = false;
    ESCWheel = INDEX_NONE;
    ESCBrakeNm = 0;
    ESCTorqueScale = 1.f;
    for (auto& W : WheelStates)
    {
        W.bABSActive = false;
        W.ABSPressure = 1.f;
        W.ESCBrakeNm = 0;
    }

    // скорости в локальных осях кузова
    const FTransform T = Chassis->GetComponentTransform();
    const FVector V = T.InverseTransformVectorNoScale(Chassis->GetPhysicsLinearVelocity()) * 0.01f;
    const float Yaw =
        FVector::DotProduct(Chassis->GetPhysicsAngularVelocityInRadians(), T.GetUnitAxis(EAxis::Z));
    ActualYawRate = Yaw;
    SideSlipDeg = FMath::RadiansToDegrees(FMath::Atan2(V.Y, FMath::Max(0.1f, FMath::Abs(V.X))));
    DesiredYawRate = 0;

    // условия отключения стабилизации
    if (!bESCEnabled || Gear < 0 || ParkingBrakeAmount > 0.25f || V.X < 5.56f)
    {
        ESCConfirm = ESCRelease = 0;
        bESCIntervening = false;
        return;
    }

    // опорные колеса и доступное сцепление
    const float Angle = FMath::DegreesToRadians(SteeringReferenceDeg());
    bool Ground[4];
    float Mu = 0;
    int N = 0;
    for (int I = 0; I < 4; ++I)
    {
        Ground[I] = WheelStates[I].bGrounded && WheelStates[I].LoadN > 0.04f * MassKg * 9.81f;
        if (Ground[I])
        {
            Mu += WheelStates[I].SurfaceMu;
            ++N;
        }
    }
    if (N < 2)
    {
        ESCConfirm = ESCRelease = 0;
        bESCIntervening = false;
        return;
    }

    // поправка на недостаточную поворачиваемость
    const float ReferenceAngle = FMath::Atan(FMath::Tan(Angle) / (1.f + 0.22f * FMath::Square(V.X / 22.f)));
    const auto D = FSchoolESC::Solve(V.X, V.Y, Yaw, ReferenceAngle, WheelbaseM, TrackM, Mu / N, MassKg,
                                     Ground, DriveMode != ESchoolDriveMode::RWD, DriveMode != ESchoolDriveMode::FWD);
    DesiredYawRate = D.DesiredYaw;

    // пороги и задержки включения и отключения
    const float Enter = 0.22f + 0.18f * FMath::Abs(D.DesiredYaw);
    const float Exit = Enter * 0.55f;
    const bool Serious = FMath::Abs(D.Error) > 0.65f && FMath::Abs(SideSlipDeg) > 5.f;

    // при смене направления начинаем подтверждение заново
    if (ESCConfirm * D.Error < 0.f)
    {
        ESCConfirm = ESCRelease = 0.f;
        bESCIntervening = false;
    }
    // подтверждение ошибки по времени
    if (!bESCIntervening)
    {
        const float Duration = FMath::Abs(D.Error) > Enter ? FMath::Abs(ESCConfirm) + Dt
                                                           : FMath::Max(0.f, FMath::Abs(ESCConfirm) - 2.f * Dt);
        ESCConfirm = FMath::Sign(D.Error) * Duration;
        if (Duration >= (Serious ? 0.05f : 0.16f))
        {
            bESCIntervening = true;
            ESCRelease = 0;
        }
    }
    else
    {
        ESCRelease = FMath::Abs(D.Error) < Exit ? ESCRelease + Dt : 0.f;
        if (ESCRelease > 0.18f)
        {
            bESCIntervening = false;
            ESCConfirm = 0;
        }
    }

    // торможение колеса и снижение тяги
    if (bESCIntervening)
    {
        const float Gain = FMath::Clamp((FMath::Abs(D.Error) - Exit) / 0.45f, 0.f, 1.f);
        if (D.Wheel != INDEX_NONE)
        {
            auto& Wheel = WheelStates[D.Wheel];
            const float GripN = Wheel.SurfaceMu * Wheel.LoadN;
            // продольная сила берёт только запас сцепления после боковой нагрузки
            const float AvailableN = FMath::Sqrt(FMath::Max(0.f, FMath::Square(GripN) -
                                                                    FMath::Square(Wheel.LateralN)));
            ESCBrakeNm = FMath::Min(D.Torque * Gain, AvailableN * WheelRadiusCm * 0.01f);
            if (ESCBrakeNm > 10.f)
            {
                ESCWheel = D.Wheel;
                Wheel.ESCBrakeNm = ESCBrakeNm;
                bESCActive = true;
            }
            else
                ESCBrakeNm = 0.f;
        }
        if (bEngineRunning && Gear > 0 && ClutchEngagement > 0.1f && Throttle > 0.04f)
        {
            ESCTorqueScale = 1.f - 0.6f * Gain;
            bESCActive |= ESCTorqueScale < 0.98f;
        }
    }
}
