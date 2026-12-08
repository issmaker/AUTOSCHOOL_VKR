// включаем проверочного водителя только в трёх дорожных упражнениях
// не задаёт координаты, скорость или успешный результат напрямую: использует газ,
// тормоз, руль, передачу и ручник обычной физической модели

#include "Vehicle/SchoolVehiclePawn.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::UpdateRouteDriveTest(float Dt)
{
    RouteDriveTime += Dt;
    const auto* R = CourseRules ? CourseRules->FindRoute(RouteDriveZone) : nullptr;
    if (!R || RouteDriveTime > 200.f || Lesson.IsFinished())
    {
        const FString Report = FString::Printf(
            TEXT(
                "{\"status\":\"%s\",\"zone\":%d,\"completed\":%d,\"grade\":%d,\"penalty\":%d,\"progress\":%d,\"time_s\":%.3f,\"stop_line_gap_cm\":%.3f,\"max_rollback_cm\":%.3f,\"max_bump_speed_kmh\":%.3f,\"cones_touched\":%d}\n"),
            Lesson.IsFinished() && Lesson.Grade() == 5 ? TEXT("PASS") : TEXT("FAIL"), RouteDriveZone,
            Lesson.IsFinished(), Lesson.Grade(), Lesson.Penalty, Lesson.RouteIndex, RouteDriveTime,
            Lesson.HillAcceptedGapCm, Lesson.MaxRollbackCm, Lesson.MaxBumpSpeed, Lesson.TouchedCones.Num());
        FFileHelper::SaveStringToFile(
            Report,
            *(FPaths::ProjectDir() /
              FString::Printf(TEXT("Verification/Vehicle/Stage29/RouteDrive_%d.json"), RouteDriveZone)));
        SaveLessonResult();
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_ROUTE_DRIVE %s"), *Report);
        FPlatformMisc::RequestExit(false);
        return;
    }

    NativeGas = NativeBrake = NativeSteer = NativeClutch = NativeHandbrake = 0;
    Clutch = Handbrake = SteeringTarget = GasTarget = 0;
    bAutomaticClutch = true;

    if (RouteDriveTime < 1.f)
    {
        BrakeTarget = .8f;
        return;
    }

    if (Lesson.Phase == ESchoolLessonPhase::Preparation && RouteDriveTime < 3.f)
    {
        bBeltFastened = bHeadlights = true;
        if (!bEngineRunning)
            ToggleIgnition();
        RequestGear(1);
        TurnSignal = -1;
        BrakeTarget = .8f;
        return;
    }

    const float X = GetActorLocation().X;
    const float Y = R->CenterY;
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

    if (Lesson.Phase != ESchoolLessonPhase::Preparation && Lesson.Time - Lesson.DepartureTime > 1.f)
        TurnSignal = 0;

    // сначала целью остановки служит жёлтая метка на уклоне
    // после остановки водитель направляется к концу полосы
    const bool HillStop = RouteDriveZone == 4 && !Lesson.HillHeld;
    const float Gap = HillStop ? FSchoolLesson::DistanceToHillLine(MakeLessonSample(), *R) : 0.f;
    const float GoalX = HillStop ? X + Gap - 25.f : R->FinishX;
    if (HillStop && Gap >= 10.f && Gap <= 100.f && SpeedKmh < .6f)
    {
        bParkingBrakeLatched = true;
        BrakeTarget = .7f;
        return;
    }

    if (RouteDriveZone == 4 && Lesson.HillHeld && !RouteHillReleased)
    {
        // сначала создаём тягу при удержании ручником, затем отпускаем его
        RouteHillLaunchTime += Dt;
        BrakeTarget = 0;
        GasTarget = .43f;
        if (RouteHillLaunchTime >= .30f || ClutchTorqueNm > 34.f)
        {
            bParkingBrakeLatched = false;
            RouteHillReleased = true;
        }
        return;
    }

    bParkingBrakeLatched = false;
    const float Cruise = RouteDriveZone == 4 ? 7.f : RouteDriveZone == 5 ? 12.f : 12.f;
    const float DistanceM = FMath::Max(0.f, (GoalX - X - 8.f) * .01f);
    // снижаем заданную скорость по мере приближения к отметке
    const float Desired = FMath::Min(Cruise, 3.6f * FMath::Sqrt(2.f * .7f * DistanceM));
    const float Error = Desired - SpeedKmh;
    const float Slope = FMath::Max(0.f, GetActorRotation().Pitch) * .038f;
    if (DistanceM < .35f)
    {
        BrakeTarget = .65f;
    }
    else
    {
        GasTarget = Error > -.25f ? FMath::Clamp(.07f + .11f * Error + Slope, 0.f, .65f) : 0.f;
        BrakeTarget = FMath::Clamp(-Error * .16f, 0.f, .7f);
    }

    // для змейки целевая линия плавно меняет сторону у каждого конуса
    auto DesiredY = [&](float PX)
    {
        if (RouteDriveZone != 6 || R->Gates.IsEmpty())
            return Y;
        const float First = R->Gates[0].Center.X;
        const float Last = R->Gates.Last().Center.X;
        if (PX < First)
        {
            const float U = FMath::Clamp((PX - (First - 1300.f)) / 1300.f, 0.f, 1.f);
            return Y - 230.f * (.5f - .5f * FMath::Cos(PI * U));
        }
        if (PX > Last)
        {
            const float U = FMath::Clamp((PX - Last) / 1600.f, 0.f, 1.f);
            return Y + R->Gates.Last().Side * 230.f * (.5f + .5f * FMath::Cos(PI * U));
        }
        const float Spacing = R->Gates.Num() > 1 ? R->Gates[1].Center.X - First : 1200.f;
        return Y - 230.f * FMath::Cos(PI * (PX - First) / Spacing);
    };

    const float LookX = X + 260.f;
    const FVector Local =
        GetActorTransform().InverseTransformPosition(FVector(LookX, DesiredY(LookX), GetActorLocation().Z));
    const float Den = FMath::Max(100.f, float(Local.X * Local.X + Local.Y * Local.Y));
    const float Angle = FMath::RadiansToDegrees(FMath::Atan(2.f * WheelbaseM * 100.f * float(Local.Y) / Den));
    SteeringTarget = FMath::Clamp(Angle / FMath::Max(1.f, SteeringLimitDeg()), -1.f, 1.f);
}
