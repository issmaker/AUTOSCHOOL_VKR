// запускаем проверочную поездку с обычными органами управления
// положение, скорость и оценку вычисляет игра по действиям водителя
#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::UpdateEmergencyDriveTest(float Dt)
{
    using namespace SchoolEmergency;
    EmergencyDriveTime += Dt;
    if (Lesson.IsFinished() || EmergencyDriveTime > 160.f || !CourseRules)
    {
        const auto& M = Lesson.Emergency;
        const FString Report = FString::Printf(
            TEXT(
                "{\"status\":\"%s\",\"zone\":%d,\"systems_off\":%d,\"completed\":%d,\"grade\":%d,\"penalty\":%d,\"time_s\":%.3f,\"entry_kmh\":%.3f,\"kick\":%d,\"recovered\":%d,\"peak_beta\":%.3f,\"deviation_cm\":%.3f,\"lap_deg\":%.3f,\"gate\":%d,\"esc_s\":%.3f,\"abs_s\":%.3f,\"tcs_s\":%.3f}\n"),
            Lesson.IsFinished() && Lesson.Grade() >= 3 ? TEXT("PASS") : TEXT("FAIL"), EmergencyDriveZone,
            bEmergencyTestOff, Lesson.IsFinished(), Lesson.Grade(), Lesson.Penalty, EmergencyDriveTime,
            M.EntrySpeed, M.Kicked, M.Recovered, M.PeakBeta, M.MaxDeviationCm, M.LapDegrees, M.PassedGate,
            M.ESCSeconds, M.ABSSeconds, M.TCSSeconds);
        FFileHelper::SaveStringToFile(
            Report, *(FPaths::ProjectDir() /
                      FString::Printf(TEXT("Verification/Vehicle/Stage29/EmergencyDrive_%d_%s.json"),
                                      EmergencyDriveZone, bEmergencyTestOff ? TEXT("off") : TEXT("on"))));
        SaveLessonResult();
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_EMERGENCY_DRIVE %s"), *Report);
        FPlatformMisc::RequestExit(false);
        return;
    }
    NativeGas = NativeBrake = NativeSteer = NativeClutch = NativeHandbrake = 0;
    GasTarget = SteeringTarget = Clutch = Handbrake = 0;
    BrakeTarget = 0;
    bAutomaticClutch = true;
    if (EmergencyDriveTime < 1.f)
    {
        BrakeTarget = .8f;
        return;
    }
    if (EmergencyDriveTime < 3.f)
    {
        bBeltFastened = bHeadlights = true;
        if (!bEngineRunning)
            ToggleIgnition();
        RequestGear(1);
        TurnSignal = -1;
        BrakeTarget = .8f;
        return;
    }
    if (Lesson.Phase == ESchoolLessonPhase::Secure)
    {
        BrakeTarget = .8f;
        bParkingBrakeLatched = true;
        RequestGear(0);
        TurnSignal = 0;
        if (Gear == 0 && ParkingBrakeAmount > .85f)
        {
            if (bEngineRunning)
                ToggleIgnition();
            bHeadlights = bBeltFastened = false;
        }
        return;
    }
    bParkingBrakeLatched = false;
    if (Lesson.Phase != ESchoolLessonPhase::Preparation && Lesson.Time - Lesson.DepartureTime > 1.f)
        TurnSignal = 0;
    const FVector P = GetActorLocation();
    const FVector Velocity = Chassis->GetPhysicsLinearVelocity();
    const float Look = FMath::Clamp(SpeedKmh / 3.6f * 85.f, 260.f, 950.f);
    float Desired = EmergencyDriveZone == 9 ? 39.f : 46.f;
    FVector Goal = P;
    if (EmergencyDriveZone == 8)
    {
        Goal = FVector(P.X - Look, StraightY, P.Z);
        const float Distance = FMath::Max(0.f, float(P.X - StraightFinishX - 20.f) * .01f);
        if (Lesson.Emergency.Kicked)
        {
            // до восстановления курса не набираем скорость
            if (!Lesson.Emergency.Recovered)
                Desired = FMath::Min(Desired, SpeedKmh);
            Desired = FMath::Min(Desired, 3.6f * FMath::Sqrt(2.f * 1.1f * Distance));
        }
    }
    else if (EmergencyDriveZone == 9)
    {
        const float A = FMath::Atan2(P.Y - CircleY, P.X - CircleX) + Look / CircleRadius;
        Goal = FVector(CircleX + CircleRadius * FMath::Cos(A), CircleY + CircleRadius * FMath::Sin(A), P.Z);
        if (Lesson.Emergency.CircleComplete)
            Desired = 0;
    }
    else
    {
        const float X = P.X + Look;
        const float U = FMath::Clamp((X + 2000.f) / 3000.f, 0.f, 1.f);
        const float V = FMath::Clamp((X - GateX) / (ReturnX - GateX), 0.f, 1.f);
        const float Y = AvoidY + 400.f * (.5f - .5f * FMath::Cos(PI * U)) * (.5f + .5f * FMath::Cos(PI * V));
        Goal = FVector(X, Y, P.Z);
        const float Distance = FMath::Max(0.f, float(AvoidFinishX - P.X - 20.f) * .01f);
        Desired = FMath::Min(Desired, 3.6f * FMath::Sqrt(2.f * 1.2f * Distance));
    }
    if (Gear == 1 && EngineRPM > 5300.f)
        RequestGear(2);
    const float Error = Desired - SpeedKmh;
    GasTarget = Error > -.15f ? FMath::Clamp(.10f + .12f * Error, 0.f, .85f) : 0.f;
    BrakeTarget = FMath::Clamp(-Error * .12f, 0.f, .7f);
    if (Desired < .6f)
        BrakeTarget = .65f;

    // находим угол руля по положению цели относительно машины
    // учитываем боковой увод и скорость поворота кузова
    const FVector Local = GetActorTransform().InverseTransformPosition(Goal);
    const float Den = FMath::Max(100.f, float(Local.X * Local.X + Local.Y * Local.Y));
    float Angle = FMath::RadiansToDegrees(FMath::Atan(2.f * WheelbaseM * 100.f * float(Local.Y) / Den));
    if (EmergencyDriveZone == 8)
    {
        const FVector LV = GetActorTransform().InverseTransformVectorNoScale(Velocity);
        const float Beta = FMath::RadiansToDegrees(FMath::Atan2(LV.Y, FMath::Max(100., FMath::Abs(LV.X))));
        Angle += .45f * Beta - 8.f * Chassis->GetPhysicsAngularVelocityInRadians().Z;
    }
    SteeringTarget = FMath::Clamp(Angle / FMath::Max(1.f, MaxSteeringDeg), -1.f, 1.f);
}
