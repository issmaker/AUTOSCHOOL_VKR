// проверяем правила на заданных действиях
#include "Training/SchoolLesson.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

namespace
{
void Pose(FSchoolLessonSample& S, float X, float Y, float Speed, float Pitch = 0)
{
    S.Position = FVector(X, Y, 65);
    S.Yaw = 0;
    S.Pitch = Pitch;
    S.Speed = Speed;
    S.ForwardMS = Speed / 3.6f;
    for (int I = 0; I < 4; ++I)
    {
        const float CornerX = I < 2 ? SchoolCarGeometry::HalfLengthCm : -SchoolCarGeometry::HalfLengthCm;
        const float CornerY = I % 2 == 0 ? SchoolCarGeometry::HalfWidthCm : -SchoolCarGeometry::HalfWidthCm;
        const float AxleX = I < 2 ? SchoolCarGeometry::FrontAxleCm : SchoolCarGeometry::RearAxleCm;
        const float WheelY = I % 2 == 0 ? -SchoolCarGeometry::HalfTrackCm : SchoolCarGeometry::HalfTrackCm;
        S.Corners[I] = S.Position + FVector(CornerX, CornerY, 0);
        S.Wheels[I] = S.Position + FVector(AxleX, WheelY, 0);
        S.Grounded[I] = true;
    }
}

bool HasLessonError(const FSchoolLesson& L, FName Code)
{
    return L.Errors.ContainsByPredicate([Code](const FSchoolLessonError& E) { return E.Code == Code; });
}
}

void RunSchoolRouteTests()
{
    const float Dt = 1.f / 60.f;
    FSchoolRouteArea Hill;
    Hill.Zone = 4;
    Hill.CenterY = 0;
    Hill.HalfWidth = 160;
    Hill.BeginX = 900;
    Hill.FinishX = 4150;
    Hill.StopPoint = FVector(1800, 0, 60);
    Hill.LimitKmh = 12;

    FSchoolLesson L;
    FSchoolLessonSample S;
    auto Start = [&](int32 Zone, const FSchoolRouteArea& R, float X)
    {
        L.Begin(Zone);
        S = FSchoolLessonSample();
        S.Belt = S.Lights = S.Engine = true;
        S.Gear = 1;
        S.Signal = -1;
        S.SignalAge = 1.f;
        Pose(S, X, R.CenterY, 3.6f);
        L.Advance(Dt, S, nullptr, &R);
        S.Signal = 0;
    };
    auto Step = [&](const FSchoolRouteArea& R, float X, float Y, float Speed, float Pitch = 0.f)
    {
        Pose(S, X, Y, Speed, Pitch);
        L.Advance(Dt, S, nullptr, &R);
    };
    auto Finish = [&](const FSchoolRouteArea& R)
    {
        S.Signal = 0;
        S.Gear = 0;
        S.BrakeLatched = true;
        S.ParkingBrake = 1.f;
        for (int I = 0; I < 40; ++I)
            Step(R, R.FinishX, R.CenterY, 0);
        S.Engine = S.Lights = S.Belt = false;
        Step(R, R.FinishX, R.CenterY, 0);
        return L.IsFinished();
    };

    constexpr float TargetGapCm = 39.5f;
    const float NearEdgeX = Hill.StopPoint.X - Hill.StopLineHalfLengthCm;
    const float StopX = NearEdgeX - SchoolCarGeometry::HalfLengthCm - TargetGapCm;
    Start(4, Hill, 950);
    Step(Hill, StopX, 0, 3.6f, 6.7f);
    S.BrakeLatched = true;
    S.ParkingBrake = 1;
    for (int I = 0; I < 65; ++I)
        Step(Hill, StopX, 0, 0, 6.7f);
    const bool HillStop = L.HillHeld && L.RouteIndex == 1;
    S.BrakeLatched = false;
    S.ParkingBrake = 0;
    Step(Hill, StopX - 10.f, 0, 0, 6.7f);
    for (int X = 1800; X <= 4100; X += 10)
        Step(Hill, X, 0, 6);
    const bool HillFinish = Finish(Hill) && L.Grade() == 5 && L.MaxRollbackCm <= 30;

    Start(4, Hill, 950);
    S.BrakeLatched = true;
    S.ParkingBrake = 1;
    for (int I = 0; I < 65; ++I)
        Step(Hill, StopX, 0, 0, 6.7f);
    S.BrakeLatched = false;
    S.ParkingBrake = 0;
    Step(Hill, StopX - 40.f, 0, 0, 6.7f);
    const bool Rollback = HasLessonError(L, TEXT("hill_rollback")) && L.MaxRollbackCm >= 40;

    Start(4, Hill, 950);
    Step(Hill, 2200, 0, 5);
    Step(Hill, 4150, 0, 0);
    const bool MissedHill = HasLessonError(L, TEXT("hill_missed")) && !L.HillHeld && !L.IsFinished();

    // остановка по центру линии и слишком ранняя остановка не засчитываются
    Start(4, Hill, 950);
    S.BrakeLatched = true;
    S.ParkingBrake = 1.f;
    for (int I = 0; I < 65; ++I)
        Step(Hill, 1800, 0, 0, 6.7f);
    const bool CenterRejected = !L.HillHeld && HasLessonError(L, TEXT("hill_missed"));

    Start(4, Hill, 950);
    S.BrakeLatched = true;
    S.ParkingBrake = 1.f;
    for (int I = 0; I < 65; ++I)
        Step(Hill, NearEdgeX - SchoolCarGeometry::HalfLengthCm - SchoolLessonLimits::HillMaxGapCm - 1.f, 0, 0, 6.7f);
    const bool EarlyRejected = !L.HillHeld && L.Errors.IsEmpty();

    Start(4, Hill, 950);
    S.BrakeLatched = true;
    S.ParkingBrake = 1.f;
    for (int I = 0; I < 65; ++I)
        Step(Hill, StopX, 0, 0, 6.7f);
    const bool GapCorrect = L.HillHeld && FMath::IsNearlyEqual(L.HillAcceptedGapCm, TargetGapCm, .01f);

    FSchoolRouteArea Bumps;
    Bumps.Zone = 5;
    Bumps.HalfWidth = 310;
    Bumps.BeginX = 0;
    Bumps.FinishX = 5000;
    Bumps.LimitKmh = 22;
    for (int I = 0; I < 3; ++I)
    {
        FSchoolRouteGate G;
        G.Center = FVector(1000 + I * 1000, 0, 0);
        G.HalfLength = 200;
        G.LimitKmh = 12;
        Bumps.Gates.Add(G);
    }
    Start(5, Bumps, 0);
    for (int X = 10; X <= 4900; X += 10)
        Step(Bumps, X, 0, 8);
    const bool BumpFinish = L.RouteIndex == 3 && Finish(Bumps) && L.Grade() == 5;
    Start(5, Bumps, 0);
    for (int X = 10; X <= 1500; X += 10)
        Step(Bumps, X, 0, 18);
    const bool BumpSpeed = HasLessonError(L, TEXT("bump_speed")) && L.RouteIndex == 1;
    Start(5, Bumps, 0);
    for (int X = 10; X <= 1700; X += 10)
        Step(Bumps, X, 500, 8);
    const bool Bypass = L.RouteIndex == 0 && HasLessonError(L, TEXT("route_missed_gate"));

    FSchoolRouteArea Slalom;
    Slalom.Zone = 6;
    Slalom.HalfWidth = 450;
    Slalom.BeginX = 0;
    Slalom.FinishX = 5000;
    Slalom.LimitKmh = 18;
    for (int I = 0; I < 3; ++I)
    {
        FSchoolRouteGate G;
        G.Center = FVector(1000 + I * 1200, 0, 0);
        G.Side = I % 2 ? 1 : -1;
        G.RadiusCm = 20;
        Slalom.Gates.Add(G);
    }
    Start(6, Slalom, 0);
    for (int X = 10; X <= 4900; X += 10)
        Step(Slalom, X, -190.f * FMath::Cos(PI * (X - 1000) / 1200.f), 9);
    const bool SlalomFinish = L.RouteIndex == 3 && Finish(Slalom) && L.Grade() == 5;
    Start(6, Slalom, 0);
    for (int X = 10; X <= 1100; X += 10)
        Step(Slalom, X, 0, 8);
    const bool Touch = HasLessonError(L, TEXT("cone_contact")) && L.TouchedCones.Num() == 1;
    const bool Side = HasLessonError(L, TEXT("cone_side"));
    // конус касается переднего угла кузова на расстоянии его радиуса
    const auto& Cone = Slalom.Gates[0];
    const float CornerX = Cone.Center.X - SchoolCarGeometry::HalfLengthCm - 12.f;
    const float CornerY = Cone.Center.Y - SchoolCarGeometry::HalfWidthCm - 16.f;
    Start(6, Slalom, 0);
    Step(Slalom, CornerX, CornerY - .1f, 8);
    const bool CornerMiss = !HasLessonError(L, TEXT("cone_contact"));
    Step(Slalom, CornerX, CornerY, 8);
    const bool CornerTouch = HasLessonError(L, TEXT("cone_contact")) && L.TouchedCones.Num() == 1;
    Start(6, Slalom, 0);
    for (int X = 10; X <= 1700; X += 10)
        Step(Slalom, X, 600, 8);
    const bool Skip = L.RouteIndex == 0 && HasLessonError(L, TEXT("route_missed_gate"));

    FSchoolRouteArea Corners;
    Corners.Zone = 6;
    Corners.CenterY = -1500.f;
    Corners.HalfWidth = 240.f;
    Corners.BeginX = 0.f;
    Corners.FinishX = 2700.f;
    Corners.CenterLine = {
        FVector(0, 0, 2), FVector(500, 0, 2), FVector(1000, -500, 2),
        FVector(1000, -1000, 2), FVector(1500, -1500, 2), FVector(2700, -1500, 2),
    };
    auto& FirstGate = Corners.Gates.AddDefaulted_GetRef();
    FirstGate.Center = FVector(1000, -750, 2);
    FirstGate.Forward = -FVector::RightVector;
    Corners.Gates.AddDefaulted_GetRef().Center = FVector(1900, -1500, 2);
    auto StepCorner = [&](float X, float Y, float Yaw)
    {
        Pose(S, X, Y, 6);
        S.Yaw = Yaw;
        const FRotator Rotation(0.f, Yaw, 0.f);
        for (auto& Corner : S.Corners)
            Corner = S.Position + Rotation.RotateVector(Corner - S.Position);
        L.Advance(Dt, S, nullptr, &Corners);
    };
    L.Begin(6);
    L.Variant = 2;
    S = FSchoolLessonSample();
    S.Belt = S.Lights = S.Engine = true;
    S.Gear = 1;
    S.Signal = -1;
    S.SignalAge = 1.f;
    StepCorner(0.f, 0.f, 0.f);
    S.Signal = 0;
    StepCorner(400.f, 0.f, 0.f);
    StepCorner(1000.f, -625.f, -90.f);
    StepCorner(1000.f, -850.f, -90.f);
    const bool FirstCorner = L.RouteIndex == 1;
    StepCorner(1650.f, -1500.f, 0.f);
    StepCorner(2050.f, -1500.f, 0.f);
    const bool SecondCorner = L.RouteIndex == 2 && Finish(Corners) && L.Grade() == 5;

    L.Begin(6);
    L.Variant = 2;
    L.Phase = ESchoolLessonPhase::Parking;
    S = FSchoolLessonSample();
    S.Belt = S.Lights = S.Engine = true;
    S.Gear = 1;
    StepCorner(1650.f, -1500.f, 0.f);
    StepCorner(2050.f, -1500.f, 0.f);
    const bool CannotSkipCorner = L.RouteIndex == 0 && HasLessonError(L, TEXT("route_missed_gate")) &&
                                  !Finish(Corners);
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_RIGHT_ANGLE_ROUTE first=%d second=%d cannot_skip=%d"),
           FirstCorner, SecondCorner, CannotSkipCorner);
    const bool Pass = HillStop && HillFinish && Rollback && MissedHill && BumpFinish && BumpSpeed && Bypass &&
                      SlalomFinish && Touch && Side && Skip && CenterRejected && EarlyRejected && GapCorrect &&
                      CornerMiss && CornerTouch && FirstCorner && SecondCorner && CannotSkipCorner;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"hill_stop\":%d,\"hill_finish\":%d,\"rollback\":%d,\"missed_hill\":%d,\"bump_finish\":%d,\"bump_speed\":%d,\"bump_bypass\":%d,\"slalom_finish\":%d,\"cone_contact\":%d,\"wrong_side\":%d,\"slalom_bypass\":%d,\"center_rejected\":%d,\"early_rejected\":%d,\"gap_correct\":%d,\"corner_miss\":%d,\"corner_touch\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), HillStop, HillFinish, Rollback, MissedHill, BumpFinish, BumpSpeed,
        Bypass, SlalomFinish, Touch, Side, Skip, CenterRejected, EarlyRejected, GapCorrect, CornerMiss, CornerTouch);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/RouteUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_ROUTE_UNIT %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
