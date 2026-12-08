// изолированные проверки условий запуска, прохода и физических стартов
#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"
#include "Components/BoxComponent.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

namespace
{
void Pose(FSchoolLessonSample& S, float X, float Y, float Yaw, float Speed)
{
    S.Position = FVector(X, Y, 65);
    S.Yaw = Yaw;
    S.Speed = Speed;
    S.ForwardMS = Speed / 3.6f;
    const FTransform T(FRotator(0, Yaw, 0), S.Position);
    for (int I = 0; I < 4; ++I)
    {
        const float CornerX = I < 2 ? SchoolCarGeometry::HalfLengthCm : -SchoolCarGeometry::HalfLengthCm;
        const float CornerY = I % 2 == 0 ? SchoolCarGeometry::HalfWidthCm : -SchoolCarGeometry::HalfWidthCm;
        S.Corners[I] = T.TransformPosition(FVector(CornerX, CornerY, 0));
        S.Grounded[I] = true;
    }
}

bool HasEmergencyError(const FSchoolLesson& L, FName Code)
{
    return L.Errors.ContainsByPredicate([Code](const FSchoolLessonError& E) { return E.Code == Code; });
}
}

void ASchoolVehiclePawn::RunEmergencyUnits()
{
    using namespace SchoolEmergency;
    const float Dt = 1.f / 60.f;
    FSchoolLesson L;
    FSchoolLessonSample S;
    auto Start = [&](int32 Zone, float X, float Y, float Yaw, float Speed)
    {
        L.Begin(Zone);
        S = FSchoolLessonSample();
        S.Belt = S.Lights = S.Engine = true;
        S.Gear = 1;
        S.Signal = -1;
        S.SignalAge = 1.f;
        Pose(S, X, Y, Yaw, Speed);
        L.Advance(Dt, S, nullptr);
        S.Signal = 0;
    };
    auto Step = [&](float X, float Y, float Yaw, float Speed)
    {
        Pose(S, X, Y, Yaw, Speed);
        L.Advance(Dt, S, nullptr);
    };
    auto Secure = [&](float X, float Y, float Yaw)
    {
        S.BrakeLatched = true;
        S.ParkingBrake = 1;
        S.Gear = 0;
        S.Signal = 0;
        for (int I = 0; I < 40; ++I)
            Step(X, Y, Yaw, 0);
        S.Engine = S.Lights = S.Belt = false;
        Step(X, Y, Yaw, 0);
        return L.IsFinished();
    };

    Start(8, 33300, StraightY, 180, 40);
    S.Wet[0] = S.Wet[1] = true;
    Step(27900, StraightY, 180, 40);
    const bool FrontOnly = !L.Emergency.Kicked && L.PendingKickMS == 0;
    S.Wet[2] = true;
    Step(27800, StraightY, 180, 40);
    const bool OneRear = !L.Emergency.Kicked;
    S.Wet[3] = true;
    Step(27750, StraightY, 180, 40);
    const bool RearEntry = L.Emergency.Kicked && FMath::IsNearlyEqual(L.PendingKickMS, KickMS);
    L.PendingKickMS = 0;
    Step(27730, StraightY, 180, 40);
    const bool Once = L.PendingKickMS == 0;
    for (int I = 0; I < 100; ++I)
        Step(27700 - I * 8, StraightY, 180, 39);
    const bool Recovery = L.Emergency.Recovered && L.Emergency.RecoveryTime >= 1.f;
    S.Steering = 1;
    Step(26000, StraightY, 180, 39);
    const bool FullInputNoPenalty = L.Errors.IsEmpty();
    const bool StraightFinish = Secure(StraightFinishX, StraightY, 180) && L.Grade() == 5;
    L.bPractice = true;
    const bool Comparison = L.WantsComparison();
    L.bSystemsOff = true;
    const bool NoLoop = !L.WantsComparison();

    Start(8, 33300, StraightY, 180, 9);
    for (bool& W : S.Wet)
        W = true;
    Step(27700, StraightY, 180, 9);
    const bool LowSpeed = !L.Emergency.Kicked;
    Start(8, 33300, StraightY, 180, 60);
    for (bool& W : S.Wet)
        W = true;
    Step(27700, StraightY, 180, 60);
    const bool EntryPenalty = L.Emergency.Kicked && HasEmergencyError(L, TEXT("kick_speed"));

    Start(7, -4500, AvoidY, 0, 38);
    Step(-1990, AvoidY, 0, 38);
    const bool Reveal = L.Emergency.HazardShown;
    Step(ObstacleX, AvoidY + 400, 0, 38);
    Step(GateX, AvoidY + 400, 0, 38);
    Step(ReturnX, AvoidY, 0, 38);
    const bool Avoid =
        L.Emergency.PassedGate && L.Emergency.Returned && Secure(AvoidFinishX, AvoidY, 0) && L.Grade() == 5;
    Start(7, -4500, AvoidY, 0, 38);
    Step(-1990, AvoidY, 0, 38);
    Step(ObstacleX, AvoidY, 0, 38);
    const bool Contact = HasEmergencyError(L, TEXT("avoid_contact"));
    Step(GateX, AvoidY, 0, 38);
    const bool WrongGate = HasEmergencyError(L, TEXT("avoid_gate"));

    Start(9, CircleX + CircleRadius, CircleY, 90, 35);
    for (int I = 1; I <= 3600; ++I)
    {
        const float A = I * .1f, T = FMath::DegreesToRadians(A);
        for (bool& W : S.Wet)
            W = FMath::Cos(T) > .02f;
        Step(CircleX + CircleRadius * FMath::Cos(T), CircleY + CircleRadius * FMath::Sin(T), A + 90, 35);
    }
    const bool Lap =
        L.Emergency.CircleComplete && L.Emergency.LapDegrees >= 355 && L.Emergency.WetSeconds > 5;
    const bool CircleFinish = Secure(CircleX + 4217.f, CircleY, 90) && L.Grade() == 5;
    Start(9, CircleX + CircleRadius, CircleY, 90, 35);
    for (int I = 0; I < 1000; ++I)
        Step(CircleX + CircleRadius, CircleY, 90, 0);
    const bool NoStationaryLap = !L.Emergency.CircleComplete;

    Start(7, -4500, AvoidY, 0, 55);
    for (int I = 0; I < 40; ++I)
        Step(-1990, AvoidY, 0, 55);
    const bool AvoidAtLimit = L.Emergency.HazardShown && !HasEmergencyError(L, TEXT("avoid_entry")) &&
                              !HasEmergencyError(L, TEXT("emergency_speed"));

    Start(7, -4500, AvoidY, 0, 56);
    for (int I = 0; I < 40; ++I)
        Step(-1990, AvoidY, 0, 56);
    const bool AvoidAboveLimit = HasEmergencyError(L, TEXT("avoid_entry")) &&
                                 HasEmergencyError(L, TEXT("emergency_speed"));

    Start(9, CircleX + CircleRadius, CircleY, 90, 48);
    for (int I = 0; I < 40; ++I)
        Step(CircleX + CircleRadius, CircleY, 90, 48);
    const bool CircleAtLimit = !HasEmergencyError(L, TEXT("emergency_speed"));
    for (int I = 0; I < 40; ++I)
        Step(CircleX + CircleRadius, CircleY, 90, 49);
    const bool CircleAboveLimit = HasEmergencyError(L, TEXT("emergency_speed"));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_EMERGENCY_SPEED avoid_55=%d avoid_56=%d circle_48=%d circle_49=%d"),
           AvoidAtLimit, AvoidAboveLimit, CircleAtLimit, CircleAboveLimit);

    const bool Pass = FrontOnly && OneRear && RearEntry && Once && Recovery && FullInputNoPenalty &&
                      StraightFinish && Comparison && NoLoop && LowSpeed && EntryPenalty && Reveal && Avoid &&
                      Contact && WrongGate && Lap && CircleFinish && NoStationaryLap &&
                      AvoidAtLimit && AvoidAboveLimit && CircleAtLimit && CircleAboveLimit;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"front_only\":%d,\"one_rear\":%d,\"rear_entry\":%d,\"once\":%d,\"recovery\":%d,\"full_input\":%d,\"straight_finish\":%d,\"comparison\":%d,\"no_loop\":%d,\"low_speed\":%d,\"entry_penalty\":%d,\"reveal\":%d,\"avoid_finish\":%d,\"contact\":%d,\"wrong_gate\":%d,\"lap\":%d,\"circle_finish\":%d,\"no_stationary_lap\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), FrontOnly, OneRear, RearEntry, Once, Recovery, FullInputNoPenalty,
        StraightFinish, Comparison, NoLoop, LowSpeed, EntryPenalty, Reveal, Avoid, Contact, WrongGate, Lap,
        CircleFinish, NoStationaryLap);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/EmergencyUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_EMERGENCY_UNITS %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

void ASchoolVehiclePawn::CheckEmergencyMap()
{
    using namespace SchoolEmergency;
    ASchoolCourseRules* Rules = nullptr;
    for (TActorIterator<ASchoolCourseRules> It(GetWorld()); It; ++It)
    {
        Rules = *It;
        break;
    }
    if (!Rules)
    {
        FPlatformMisc::RequestExit(false);
        return;
    }
    FCollisionQueryParams Params(SCENE_QUERY_STAT(EmergencyMap), true, this);
    FString CSV = TEXT("zone,x_cm,y_cm,yaw,contacts,wet,grass,blocked\n");
    int32 Count = 0, Bad = 0, FrontWetOnly = 0, RearWet = 0, Dry = 0;
    auto Check = [&](int Zone, FVector P, float Yaw)
    {
        int32 Contacts = 0, Wet = 0, Grass = 0;
        const FTransform T(FRotator(0, Yaw, 0), P);
        for (int I = 0; I < 4; ++I)
        {
            FHitResult Hit;
            const FVector W = T.TransformPosition(WheelMountsCm[I]);
            if (GetWorld()->LineTraceSingleByChannel(Hit, W + FVector(0, 0, 180), W - FVector(0, 0, 180),
                                                     ECC_Visibility, Params) &&
                Hit.ImpactNormal.Z > .5f)
            {
                ++Contacts;
                UpdateWheelSurface(I, Hit, true);
                Wet += WheelStates[I].bWet;
                Grass += FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, .55f);
            }
        }
        const bool Block = GetWorld()->OverlapBlockingTestByChannel(
            P, T.GetRotation(), ECC_PhysicsBody, FCollisionShape::MakeBox(Chassis->GetUnscaledBoxExtent()),
            Params);
        ++Count;
        Bad += Contacts != 4 || Grass || Block;
        if (Zone == 8)
        {
            Dry += Wet == 0;
            FrontWetOnly += Wet == 2 && WheelStates[0].bWet && WheelStates[1].bWet;
            RearWet += Wet == 4;
        }
        CSV += FString::Printf(TEXT("%d,%.1f,%.1f,%.1f,%d,%d,%d,%d\n"), Zone, P.X, P.Y, Yaw, Contacts, Wet,
                               Grass, Block);
    };
    Rules->ActivateCollisionZone(8, 1);
    for (float X = StraightStartX; X >= StraightFinishX; X -= 20.f)
        Check(8, FVector(X, StraightY, 65), 180);
    Rules->ActivateCollisionZone(9, 1);
    for (int I = 0; I <= 360; I += 3)
    {
        const float A = FMath::DegreesToRadians(float(I));
        Check(9, FVector(CircleX + CircleRadius * FMath::Cos(A), CircleY + CircleRadius * FMath::Sin(A), 65),
              I + 90.f);
    }
    Rules->ActivateCollisionZone(7, 1);
    for (float X = -4500; X <= AvoidFinishX; X += 50.f)
    {
        const float U = FMath::Clamp((X + 2000.f) / 3000.f, 0.f, 1.f);
        const float V = FMath::Clamp((X - GateX) / (ReturnX - GateX), 0.f, 1.f);
        const float Y = AvoidY + 400.f * (.5f - .5f * FMath::Cos(PI * U)) * (.5f + .5f * FMath::Cos(PI * V));
        Check(7, FVector(X, Y, 65), 0);
    }
    Rules->ActivateCollisionZone(1, 1);
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"poses\":%d,\"bad\":%d,\"straight_dry\":%d,\"straight_front_wet_only\":%d,\"straight_all_wet\":%d}\n"),
        !Bad && Dry && FrontWetOnly && RearWet ? TEXT("PASS") : TEXT("FAIL"), Count, Bad, Dry, FrontWetOnly,
        RearWet);
    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
    FFileHelper::SaveStringToFile(CSV, *(Dir / TEXT("EmergencyMapContacts.csv")));
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("EmergencyMapReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_EMERGENCY_MAP %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
