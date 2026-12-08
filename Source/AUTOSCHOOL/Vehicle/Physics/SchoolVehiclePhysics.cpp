// физика автомобиля

#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/Physics/SchoolAxleLock.h"
#include "SchoolDevelopment.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/Parse.h"

// основной расчет движения за кадр
void ASchoolVehiclePawn::Tick(float Dt)
{
    Super::Tick(Dt);

    // шаг расчета 1/60 секунды
    constexpr float Step = 1.f / 60.f;

    // проверки учебной карты
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCheckAutodrom")) && GetWorld()->GetTimeSeconds() > 1.f)
    {
        CheckAutodromContacts();
        return;
    }

    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolLessonMapCheck")) &&
        GetWorld()->GetTimeSeconds() > 1.f)
    {
        CheckLessonMap();
        return;
    }

    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCollisionTest")) && GetWorld()->GetTimeSeconds() > 1.f)
    {
        CheckCollisionLayout();
        return;
    }

    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolEmergencyMapCheck")) &&
        GetWorld()->GetTimeSeconds() > 1.f)
    {
        CheckEmergencyMap();
        return;
    }

    if (!Chassis->IsSimulatingPhysics() || WheelMountsCm.Num() != 4 || Dt <= 0)
        return;

    // команды для движения и испытаний
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCollisionImpacts")))
        UpdateCollisionDriveProbe(Step);
    else if (EmergencyDriveZone >= 7 && EmergencyDriveZone <= 9)
        UpdateEmergencyDriveTest(Step);
    else if (bHandlingTest)
        UpdateHandlingTest(Step);
    else if (bSafetyTest)
        UpdateSafetyTest(Step);
    else if (bAccelTest)
        UpdateAccelerationTest(Step);
    else if (bMechanicsTest)
        UpdateMechanicsTest(Step);
    else if (bSelfTest)
        UpdateSelfTest(Step);
    else if (RouteDriveZone >= 4 && RouteDriveZone <= 6)
        UpdateRouteDriveTest(Step);
    else
        UpdateTestControls(Step);

    // расчет и применение сил к кузову
    ModelForce = ModelTorque = FVector::ZeroVector;
    EvaluateVehicle(Step, true);
    Chassis->AddForce(ModelForce);
    Chassis->AddTorqueInRadians(ModelTorque);

    // обновление систем автомобиля и урока
    UpdateLamps(Step);
    UpdateVehicleAudio(Step);
    UpdateTrainingLesson(Step);
    ApplyEmergencyKick();
    UpdateHaptics(Step);
}

// накопление сил и моментов кузова
void ASchoolVehiclePawn::AccumulateForce(const FVector& Force)
{
    ModelForce += Force;
}

void ASchoolVehiclePawn::AccumulateForceAt(const FVector& Force, const FVector& Point)
{
    ModelForce += Force;
    // момент силы относительно центра масс
    ModelTorque += FVector::CrossProduct(Point - Chassis->GetCenterOfMass(), Force);
}

// сброс состояния расчета
void ASchoolVehiclePawn::ResetVehicleDynamics()
{
    ModelForce = ModelTorque = FVector::ZeroVector;
    TCSConfirm = TCSBlend = 0;
    TCSTorqueScale = 1.f;
    bTCSActive = false;
}

// расчет сил автомобиля
void ASchoolVehiclePawn::EvaluateVehicle(float Step, bool bVisualize)
{
    // скорость кузова и сглаживание команд водителя
    SpeedKmh = Chassis->GetPhysicsLinearVelocity().Size() * 0.036f;
    UpdatePedalInputs(Step);
    const float Target = FMath::Abs(NativeSteer) > FMath::Abs(SteeringTarget) ? NativeSteer : SteeringTarget;
    const float SteeringRate = 4.f - FMath::SmoothStep(8.f, 20.f, SpeedKmh);
    Steering = FMath::FInterpConstantTo(Steering, Target, Step, SteeringRate);

    // направление кузова
    const FTransform T = Chassis->GetComponentTransform();
    const FVector Up = T.GetUnitAxis(EAxis::Z);

    // выравнивание скорости колес на заблокированной оси
    const float R = FMath::Max(0.1f, WheelRadiusCm * 0.01f);
    const bool Locked[2] = {DriveMode != ESchoolDriveMode::RWD, DriveMode != ESchoolDriveMode::FWD};
    for (int32 Axle = 0; Axle < 2; ++Axle)
    {
        if (Locked[Axle])
        {
            auto& Left = WheelStates[2 * Axle].AngularSpeedRadS;
            auto& Right = WheelStates[2 * Axle + 1].AngularSpeedRadS;
            Left = Right = (Left + Right) * 0.5f;
        }
    }

    // контакты колес с дорогой и работа подвески
    FSchoolTireContact Contacts[4];
    FHitResult Hits[4];
    FQuat WheelHeading[4];
    float LengthCm[4];
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SchoolWheelContact), true, this);
    for (int32 I = 0; I < 4; ++I)
    {
        auto& W = WheelStates[I];
        auto& Contact = Contacts[I];
        const auto& Hit = Hits[I];
        FVector Mount, End;
        const bool bHit = TraceSuspension(I, T, Up, Params, Hits[I], Mount, End, LengthCm[I]);
        UpdateWheelSurface(I, Hit, bHit);
        WheelHeading[I] = FRotator(0, WheelSteeringDeg(I), 0).Quaternion();
        if (bHit)
        {
            const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
            const FVector V = Chassis->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint) * 0.01f;
            // колесо катится перпендикулярно оси ступицы вдоль плоскости дороги
            const FVector Axle = T.TransformVectorNoScale(WheelHeading[I].GetRightVector());
            Contact.Forward = FVector::CrossProduct(Axle, Normal).GetSafeNormal();
            if (Contact.Forward.IsNearlyZero())
            {
                const FVector FixedForward = T.TransformVectorNoScale(WheelHeading[I].GetForwardVector());
                Contact.Forward = FVector::VectorPlaneProject(FixedForward, Normal).GetSafeNormal();
            }
            Contact.Side = FVector::CrossProduct(Normal, Contact.Forward).GetSafeNormal();
            Contact.LongMS = FVector::DotProduct(V, Contact.Forward);
            Contact.SideMS = FVector::DotProduct(V, Contact.Side);
            W.ContactLongMS = Contact.LongMS;
            W.ContactSlipMS = W.AngularSpeedRadS * R - Contact.LongMS;
            W.Slip = W.ContactSlipMS / FMath::Max(1.f, FMath::Abs(Contact.LongMS));
            ApplySuspension(I, V, Up, Mount);
        }
    }

    // тяга торможение и электронные помощники
    UpdateBrakes(Step);
    UpdateStability(Step);
    UpdateTraction(Step);
    const float DrivenTorque = UpdatePowertrain(Step);
    for (int32 I = 0; I < 4; ++I)
    {
        Contacts[I].DriveNm = DrivenTorque * WheelDriveShare(I);
        Contacts[I].BrakeNm = GetWheelBrakeTorque(I) + WheelStates[I].ESCBrakeNm;
    }

    // расчет сил шин на каждой оси
    for (int32 Axle = 0; Axle < 2; ++Axle)
    {
        const int32 Left = Axle * 2, Right = Left + 1;
        float Transfer = 0.f;
        if (Locked[Axle])
        {
            // пробный расчет использует копию состояния абс
            auto TrialOmega = [&](int32 I, float Torque)
            {
                auto W = WheelStates[I];
                auto Channel = ABSChannels[I];
                SolveTire(I, Contacts[I], R, Torque, Step, W, Channel);
                return W.AngularSpeedRadS;
            };
            const float ContactTorque = R * (WheelStates[Left].SurfaceMu * WheelStates[Left].LoadN +
                                             WheelStates[Right].SurfaceMu * WheelStates[Right].LoadN);
            const float Bound = 1.f + ContactTorque + Contacts[Left].BrakeNm + Contacts[Right].BrakeNm +
                                FMath::Abs(Contacts[Left].DriveNm) + FMath::Abs(Contacts[Right].DriveNm);
            Transfer = SchoolAxleLock::TransferNm(
                [&](float Torque) { return TrialOmega(Left, Torque) - TrialOmega(Right, -Torque); }, Bound);
        }
        for (int32 I = Left; I <= Right; ++I)
        {
            const FVector Force = SolveTire(I, Contacts[I], R, I == Left ? Transfer : -Transfer,
                                            Step, WheelStates[I], ABSChannels[I]);
            if (WheelStates[I].bGrounded)
                AccumulateForceAt(Force, Hits[I].ImpactPoint);
            bABSActive |= WheelStates[I].bABSActive;
        }
        if (Locked[Axle])
        {
            // устраняем разницу скоростей после расчета блокировки
            const float CommonOmega = 0.5f * (WheelStates[Left].AngularSpeedRadS + WheelStates[Right].AngularSpeedRadS);
            WheelStates[Left].AngularSpeedRadS = WheelStates[Right].AngularSpeedRadS = CommonOmega;
        }
    }

    // состояние и положение колес после расчета
    for (int32 I = 0; I < 4; ++I)
    {
        auto& W = WheelStates[I];
        W.AngularSpeedRadS = FMath::Clamp(W.AngularSpeedRadS, -250.f, 250.f);
        if (W.bGrounded)
        {
            W.ContactSlipMS = W.AngularSpeedRadS * R - W.ContactLongMS;
            W.Slip = W.ContactSlipMS / FMath::Max(1.f, FMath::Abs(W.ContactLongMS));
        }
        const float VisualOmega = W.AngularSpeedRadS * WheelRadiusCm / SchoolCarGeometry::TireRadiusCm;
        WheelSpin[I] = FMath::Fmod(WheelSpin[I] + FMath::RadiansToDegrees(VisualOmega * Step), 360.f);
        if (bVisualize)
        {
            WheelVisuals[I]->SetRelativeLocation(WheelMountsCm[I] - FVector(0, 0, LengthCm[I]));
            WheelVisuals[I]->SetRelativeRotation(
                WheelHeading[I] * FQuat(FVector::RightVector, FMath::DegreesToRadians(WheelSpin[I])));
        }
    }

    ApplyRoadResistance();
}
