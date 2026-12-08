// силы шин

#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/Physics/SchoolAxleLock.h"
#include "Components/BoxComponent.h"

// вращение колеса и силы в пятне контакта
FVector ASchoolVehiclePawn::SolveTire(int32 I, const FSchoolTireContact& Contact, float R,
                                      float TransferNm, float Step, FSchoolWheelState& W,
                                      FSchoolABSChannel& Channel) const
{
    const float Drive = Contact.DriveNm + TransferNm;
    const float Braking = Contact.BrakeNm;
    const float Inertia = FMath::Max(0.1f, WheelInertiaKgM2);

    // вращение колеса без контакта с дорогой
    if (!W.bGrounded)
    {
        Channel.Reset();
        W.bABSActive = false;
        W.ABSPressure = 1.f;
        W.AngularSpeedRadS = FMath::FInterpConstantTo(W.AngularSpeedRadS + Drive * Step / Inertia,
                                                       0.f, Step, Braking / Inertia);
        W.Slip = W.ContactLongMS = W.ContactSideMS = W.ContactSlipMS = 0.f;
        W.SlipAngleDeg = W.GripUsage = 0.f;
        W.bWheelLocked = W.bWheelSpin = false;
        W.DriveTorqueNm = Drive;
        W.AppliedBrakeNm = Braking;
        W.ParkingTorqueNm = 0.f;
        return FVector::ZeroVector;
    }

    // скорость контакта и продольная жесткость шины
    const float LongV = Contact.LongMS;
    const float SideV = Contact.SideMS;
    const float Scale = FMath::Max(1.f, FMath::Abs(LongV));
    const float OldOmega = W.AngularSpeedRadS;
    const bool DynamicBrake = Braking > 2.f && FMath::Abs(LongV) > 1.8f;
    const float Stiffness =
        DynamicBrake
            ? 18000.f
            : FMath::Lerp(
                  LongitudinalStiffnessN, DriveLongitudinalStiffnessN,
                  FMath::Clamp(Throttle * 2.f, 0.f, 1.f) *
                      (WheelDriveShare(I) > 0.f && FMath::Abs(Contact.DriveNm) > 1.f && Braking < 1.f ? 1.f : 0.f));

    // оценка вращения до расчета тормозов
    const float C = FMath::Max(0.f, Stiffness) / Scale;
    const float FreeOmega = OldOmega + Drive * Step / Inertia;
    const float Omega = (FreeOmega + C * R * LongV * Step / Inertia) / (1.f + C * R * R * Step / Inertia);

    // рабочий тормоз с абс и отдельный момент ручника
    const float Parking = I >= 2 ? ParkingBrakeAmount * HandbrakeTorqueNm : 0.f;
    const float Service = FMath::Max(0.f, Braking - Parking);
    auto ServiceTorque = [&](float Available)
    {
        const float Output = Channel.Modulate(Step, bABSEnabled, true, LongV, R, Omega, Inertia, Service,
                                             OldOmega, Available, Stiffness, Drive);
        W.bABSActive = Channel.bActive;
        W.ABSPressure = Service > 1.f ? Output / Service : 1.f;
        return Output;
    };

    // боковая сила и предел сцепления
    const float Limit = FMath::Max(0.f, W.SurfaceMu * W.LoadN);
    const float LateralC = LateralStiffnessN / (1.f + FMath::Abs(LongV) / 20.f);
    const float Alpha = FMath::Atan2(SideV, FMath::Max(0.5f, FMath::Abs(LongV)));
    const float A = Alpha / 0.095f;

    // плавное насыщение боковой силы
    const float Shape = A / FMath::Sqrt(1.f + A * A);
    // переход между режимами бокового скольжения
    const float AngleFalloff =
        FMath::Lerp(1.f, 0.82f, FMath::Clamp((FMath::Abs(Alpha) - 0.20f) / 0.45f, 0.f, 1.f));
    const float SpeedBlend = FMath::Clamp((FMath::Abs(LongV) - 2.f) / 6.f, 0.f, 1.f);
    const float CornerForce = FMath::Lerp(-LateralC * SideV, -Limit * Shape * AngleFalloff, SpeedBlend);

    // торможение и расчет вращения колеса
    float Fx = 0.f, Fy = CornerForce;
    const float Direction = FMath::Sign(LongV);
    const float PrevSlip = (OldOmega * R - LongV) / Scale;
    float NoTire = FreeOmega, NewOmega = Omega;
    float ActualBrake = 0.f;
    if (DynamicBrake)
    {
        // уменьшение боковой силы при блокировке
        const float Lock = FMath::Clamp(-PrevSlip * Direction, 0.f, 1.f);
        const float CornerFactor = FMath::Lerp(1.f, 0.22f, FMath::Clamp((Lock - 0.2f) / 0.8f, 0.f, 1.f));
        const float LatUse = FMath::Clamp(FMath::Abs(Fy * CornerFactor) / FMath::Max(1.f, Limit), 0.f, 0.9f);

        // остаток сцепления для продольной силы
        const float Available = Limit * FMath::Sqrt(1.f - LatUse * LatUse);

        ActualBrake = ServiceTorque(Available) + Parking;
        // вращение колеса после торможения
        NoTire = FreeOmega - ActualBrake * Direction * Step / Inertia;
        NewOmega = (NoTire + C * R * LongV * Step / Inertia) / (1.f + C * R * R * Step / Inertia);
        NewOmega = Direction * FMath::Max(0.f, NewOmega * Direction);
    }
    else
    {
        ActualBrake = ServiceTorque(Limit) + Parking;
        // дорога и тормоз действуют на колесо в одном шаге
        const float CoupledInertia = Inertia + C * R * R * Step;
        NewOmega = FMath::FInterpConstantTo(Omega, 0.f, Step, ActualBrake / CoupledInertia);
    }
    // силы шины с учетом общего скольжения
    const float LinearFx = C * (NewOmega * R - LongV);
    const float PredSlip = (NewOmega * R - LongV) / Scale;
    const float SlipForFade = FMath::Max(FMath::Abs(PredSlip), FMath::Abs(PrevSlip) * 0.85f);
    const float SlideBlend = FMath::Clamp((SlipForFade - 0.20f) / 0.65f, 0.f, 1.f);
    const float SlideMuFactor = FMath::Lerp(1.f, W.bWet ? 0.74f : 0.82f, SlideBlend);
    const float Cap = Limit * SlideMuFactor;
    const float RawFy = CornerForce;
    Fx = LinearFx;
    Fy = RawFy;

    // ограничение суммарной силы по сцеплению
    const float RawMag = FMath::Sqrt(Fx * Fx + Fy * Fy);
    if (RawMag > Cap && RawMag > 0.f)
    {
        Fx *= Cap / RawMag;
        Fy *= Cap / RawMag;
    }

    // переход к силе скользящей шины
    if (SlideBlend > 0.f && FMath::Abs(LongV) > 1.f)
    {
        const FVector2D SlipVelocity(NewOmega * R - LongV, -SideV);
        const FVector2D SlidingForce = SlipVelocity.GetSafeNormal() * Cap;
        Fx = FMath::Lerp(Fx, SlidingForce.X, SlideBlend);
        Fy = FMath::Lerp(Fy, SlidingForce.Y, SlideBlend);
    }

    // удержание при малой скорости
    if (ActualBrake > 0 && FMath::Abs(LongV) < 1.f && FMath::Abs(Drive) < ActualBrake)
    {
        Fx = GetHoldingForce(I, LongV, Contact.Forward, ActualBrake, R, Step, Fx);
        Fx = FMath::Clamp(Fx, (Drive - ActualBrake) / R, (Drive + ActualBrake) / R);
    }
    const float FinalMag = FMath::Sqrt(Fx * Fx + Fy * Fy);
    if (FinalMag > Limit && FinalMag > 0.f)
    {
        Fx *= Limit / FinalMag;
        Fy *= Limit / FinalMag;
    }

    // уточнение вращения по фактической силе
    if (DynamicBrake)
    {
        NewOmega = Direction * FMath::Max(0.f, (NoTire - Fx * R * Step / Inertia) * Direction);
    }
    else if (FMath::Abs(LinearFx - Fx) > 0.01f)
    {
        NewOmega =
            FMath::FInterpConstantTo(FreeOmega - Fx * R * Step / Inertia, 0.f, Step, ActualBrake / Inertia);
    }

    // обновление состояния колеса
    W.AngularSpeedRadS = NewOmega;
    W.ContactLongMS = LongV;
    W.ContactSideMS = SideV;
    W.ContactSlipMS = NewOmega * R - LongV;
    W.Slip = (NewOmega * R - LongV) / Scale;
    W.LongitudinalN = Fx;
    W.LateralN = Fy;
    W.SlipAngleDeg = FMath::RadiansToDegrees(FMath::Atan2(SideV, FMath::Max(0.5f, FMath::Abs(LongV))));

    // доля использованного сцепления
    W.GripUsage = Limit > 1.f ? FMath::Clamp(FMath::Sqrt(Fx * Fx + Fy * Fy) / Limit, 0.f, 1.f) : 0.f;
    // признаки блокировки и пробуксовки
    W.bWheelLocked = FMath::Abs(LongV) > 2.f && FMath::Abs(NewOmega * R) < FMath::Abs(LongV) * 0.15f;
    W.bWheelSpin = FMath::Abs(NewOmega * R) > FMath::Abs(LongV) + 1.5f && FMath::Abs(W.Slip) > 0.22f &&
                   FMath::Abs(Contact.DriveNm) > 10.f;
    W.DriveTorqueNm = Drive;
    W.AppliedBrakeNm = ActualBrake;
    W.ParkingTorqueNm = Parking;

    // приложение силы в точке контакта
    return (Contact.Forward * Fx + Contact.Side * Fy) * 100.f;
}
