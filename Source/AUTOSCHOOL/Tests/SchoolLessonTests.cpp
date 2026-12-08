// проверяем шаги урока и положение машины на заданных примерах

#include "Vehicle/SchoolVehiclePawn.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::RunLessonUnitTests()
{
    const float Dt = 1.f / 60.f;
    FSchoolParkingArea Area;
    Area.Center = FVector(2190, -850, 0);
    Area.Approach = FVector(1500, -450, 0);
    Area.FinalYaw = Area.ApproachYaw = 180;

    auto Pose = [](FSchoolLessonSample& S, FVector Point, float Yaw)
    {
        S.Position = Point;
        S.Yaw = Yaw;
        const FTransform T(FRotator(0, Yaw, 0), Point);
        const float L = SchoolCarGeometry::HalfLengthCm, W = SchoolCarGeometry::HalfWidthCm;
        S.Corners[0] = T.TransformPosition(FVector(L, W, 0));
        S.Corners[1] = T.TransformPosition(FVector(L, -W, 0));
        S.Corners[2] = T.TransformPosition(FVector(-L, W, 0));
        S.Corners[3] = T.TransformPosition(FVector(-L, -W, 0));
        for (int32 I = 0; I < 4; ++I)
            S.Wheels[I] = T.TransformPosition(FVector(
                I < 2 ? SchoolCarGeometry::FrontAxleCm : SchoolCarGeometry::RearAxleCm,
                (I % 2 ? 1.f : -1.f) * SchoolCarGeometry::HalfTrackCm, 0.f));
    };

    FSchoolLesson L;
    FSchoolLessonSample S;
    L.Begin(2);
    Pose(S, FVector(2900, -450, 60), 180);
    S.BrakeLatched = true;
    S.ParkingBrake = 1;
    L.Advance(Dt, S, &Area);
    const bool ColdStart = L.Phase == ESchoolLessonPhase::Preparation && L.Errors.IsEmpty();

    // подготавливаем машину и начинаем движение
    S.Belt = S.Lights = S.Engine = true;
    S.Gear = 1;
    S.Signal = -1;
    S.SignalAge = 1;
    S.BrakeLatched = false;
    S.ParkingBrake = 0;
    S.Speed = 4;
    S.ForwardMS = 1.1f;
    L.Advance(Dt, S, &Area);
    const bool Departure = L.Phase == ESchoolLessonPhase::Approach && L.Errors.IsEmpty();

    // останавливаемся у начальной отметки
    Pose(S, Area.Approach, 180);
    S.Speed = S.ForwardMS = 0;
    S.Signal = 1;
    S.SignalAge = 1;
    L.Advance(Dt, S, &Area);
    const bool Approach = L.Phase == ESchoolLessonPhase::Parking;

    // включаем заднюю передачу и ставим машину в карман
    S.Gear = -1;
    S.Speed = 3.6f;
    S.ForwardMS = -1;
    for (int32 I = 0; I < 60; ++I)
        L.Advance(Dt, S, &Area);
    Pose(S, Area.Center, 180);
    S.Speed = S.ForwardMS = 0;
    for (int32 I = 0; I < 40; ++I)
        L.Advance(Dt, S, &Area);
    const bool Parked = L.Phase == ESchoolLessonPhase::Secure && L.ReverseEngagements == 1;
    S.BrakeLatched = true;
    S.ParkingBrake = 1;
    S.Gear = 0;
    S.Signal = 0;
    S.Engine = S.Lights = S.Belt = false;
    L.Advance(Dt, S, &Area);
    const bool Complete = L.IsFinished() && L.Grade() == 5 && L.Errors.IsEmpty();

    // все углы кузова должны быть внутри места
    Pose(S, Area.Center + FVector(250, 0, 0), 180);
    const bool RejectOverhang = !L.IsParked(S, Area);
    Pose(S, Area.Center, 90);
    const bool RejectAngle = !L.IsParked(S, Area);

    // проверяем ошибки после начала движения
    FSchoolLesson E;
    E.Begin(2);
    S = FSchoolLessonSample();
    Pose(S, FVector(2900, -450, 60), 180);
    S.Engine = true;
    S.Gear = 1;
    S.Speed = 5;
    S.ForwardMS = 1.4f;
    for (int32 I = 0; I < 90; ++I)
        E.Advance(Dt, S, &Area);
    const bool NoSpam = E.Errors.Num() == 3 && E.Penalty == 20;
    S.Belt = S.Lights = true;
    E.Advance(Dt, S, &Area);
    S.Belt = false;
    E.Advance(Dt, S, &Area);
    const bool NewEpisode = E.Errors.Num() == 4;

    // проверяем, что движение пересекает саму линию разметки
    const FVector A(0, -100, 0), B(0, 100, 0);
    const bool Crossing = ASchoolCourseRules::Crosses(FVector(-10, 0, 0), FVector(10, 0, 0), A, B);
    const bool Extension = !ASchoolCourseRules::Crosses(FVector(-10, 200, 0), FVector(10, 200, 0), A, B);
    const bool SameSide = !ASchoolCourseRules::Crosses(FVector(-20, 0, 0), FVector(-10, 0, 0), A, B);
    const bool Parallel = !ASchoolCourseRules::Crosses(FVector(0, -50, 0), FVector(0, 50, 0), A, B);

    // три включения задней передачи дают одну ошибку
    FSchoolLesson R;
    R.Begin(2);
    R.Phase = ESchoolLessonPhase::Parking;
    S = FSchoolLessonSample();
    S.Belt = S.Lights = S.Engine = true;
    S.Signal = 1;
    S.SignalAge = 1;
    Pose(S, Area.Approach, 180);
    for (int32 I = 0; I < 3; ++I)
    {
        S.Gear = -1;
        R.Advance(Dt, S, &Area);
        S.Gear = 0;
        R.Advance(Dt, S, &Area);
    }
    const bool ReverseCount =
        R.ReverseEngagements == 3 && R.Errors.Num() == 1 && R.Errors[0].Code == TEXT("reverse_retries");

    // пересечение разметки не мешает поправить положение машины
    auto ParkingEdgeAllowsCorrection = [&](int32 Zone, bool bPractice)
    {
        FSchoolParkingArea Bay;
        Bay.Zone = Zone;
        Bay.FinalYaw = Zone == 2 ? 180.f : 0.f;
        Bay.EntranceSide = Zone == 2 ? 1 : 2;

        FSchoolLesson Parking;
        Parking.Begin(Zone);
        Parking.bPractice = bPractice;
        Parking.Phase = ESchoolLessonPhase::Parking;
        Parking.ReverseDistance = 1.f;

        FSchoolLessonSample Car;
        Car.Belt = Car.Lights = Car.Engine = true;
        Car.Gear = -1;
        Car.Signal = Bay.Signal;
        Car.SignalAge = 1.f;
        Car.Speed = 3.6f;
        Car.ForwardMS = -1.f;
        const FVector ManeuverPoints[] = {
            Bay.Center,
            Bay.Center - FVector(Bay.HalfSize.X + 10.f, 0, 0),
            Bay.Center,
            Bay.Center - FVector(0, Bay.HalfSize.Y + 10.f, 0),
        };
        for (const FVector& Point : ManeuverPoints)
        {
            Pose(Car, Point, Bay.FinalYaw);
            Parking.Advance(Dt, Car, &Bay);
        }

        // проверяем остановку снаружи и затем внутри кармана
        Car.Speed = Car.ForwardMS = 0.f;
        for (int32 I = 0; I < 40; ++I)
            Parking.Advance(Dt, Car, &Bay);
        const bool StaysInManeuver = Parking.Phase == ESchoolLessonPhase::Parking;

        Pose(Car, Bay.Center, Bay.FinalYaw);
        for (int32 I = 0; I < 40; ++I)
            Parking.Advance(Dt, Car, &Bay);
        return StaysInManeuver && Parking.Phase == ESchoolLessonPhase::Secure &&
               Parking.Penalty == 0 && Parking.Errors.IsEmpty();
    };
    const bool ParkingEdgeRules =
        ParkingEdgeAllowsCorrection(2, false) && ParkingEdgeAllowsCorrection(2, true) &&
        ParkingEdgeAllowsCorrection(3, false) && ParkingEdgeAllowsCorrection(3, true);

    // проверяем повороты на учебном перекрёстке
    auto* RuleActor = GetWorld()->SpawnActor<ASchoolCourseRules>();
    FSchoolJunctionArea J;
    J.Center = FVector::ZeroVector;
    J.HalfSize = FVector2D(1000, 1000);
    RuleActor->Junctions.Add(J);
    CourseRules = RuleActor;
    auto TurnCase = [&](int32 Signal, float Age, float Turn, bool Reverse)
    {
        Lesson.Begin(1);
        ActiveJunction = -1;
        JunctionTurn = 0;
        FSchoolLessonSample X;
        X.Position = FVector(-1010, 0, 60);
        X.Yaw = 0;
        X.ForwardMS = 3;
        X.Speed = 10;
        X.Signal = Signal;
        X.SignalAge = Age;
        Lesson.Previous = X;
        Lesson.HasPrevious = true;
        X.Position.X = -990;
        CheckRoadRules(X);
        Lesson.Previous = X;
        for (int32 I = 1; I <= 20; ++I)
        {
            X.Position.X = -990 + I * 49.5;
            X.Yaw = Turn * I / 20.f;
            if (Reverse && I > 15)
                X.ForwardMS = -1;
            CheckRoadRules(X);
            Lesson.Previous = X;
        }
        X.ForwardMS = 3;
        for (int32 I = 1; I <= 21; ++I)
        {
            X.Position = FVector(0, I * 50, 60);
            X.Yaw = Turn;
            CheckRoadRules(X);
            Lesson.Previous = X;
        }
        return Lesson.Errors.Num();
    };
    const bool SignalCorrect = TurnCase(1, 1, 90, false) == 0;
    const bool SignalWrong = TurnCase(-1, 1, 90, false) == 1;
    const bool SignalAbsent = TurnCase(0, 0, -90, false) == 1;
    const bool SignalLate = TurnCase(1, .1f, 90, false) == 1;
    const bool Straight = TurnCase(0, 0, 0, false) == 0;
    const bool ReverseInJunction = TurnCase(1, 1, 90, true) == 1;
    CourseRules = nullptr;
    RuleActor->Destroy();
    Lesson.Begin(1);

    const FString Signals = FString::Printf(
        TEXT(
            "{\"correct\":%d,\"wrong\":%d,\"absent\":%d,\"late\":%d,\"straight\":%d,\"reverse_in_core\":%d}\n"),
        SignalCorrect, SignalWrong, SignalAbsent, SignalLate, Straight, ReverseInJunction);
    FFileHelper::SaveStringToFile(
        Signals, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/JunctionUnitReport.json")));
    const bool Pass = ColdStart && Departure && Approach && Parked && Complete && RejectOverhang &&
                      RejectAngle && NoSpam && NewEpisode && Crossing && Extension && SameSide && Parallel &&
                      ReverseCount && SignalCorrect && SignalWrong && SignalAbsent && SignalLate &&
                      Straight && ReverseInJunction && ParkingEdgeRules;

    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"cold_start\":%d,\"departure\":%d,\"approach\":%d,\"parked\":%d,\"complete_grade5\":%d,\"reject_overhang\":%d,\"reject_angle\":%d,\"deduplication\":%d,\"repeat_episode\":%d,\"solid_crossing\":%d,\"finite_segment\":%d,\"same_side\":%d,\"parallel\":%d,\"reverse_count\":%d,\"parking_edge_rules\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), ColdStart, Departure, Approach, Parked, Complete, RejectOverhang,
        RejectAngle, NoSpam, NewEpisode, Crossing, Extension, SameSide, Parallel, ReverseCount, ParkingEdgeRules);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/LessonUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_LESSON_UNIT %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

// проверяем место для кузова и колёс на карте по точкам парковочного манёвра
void ASchoolVehiclePawn::CheckLessonMap()
{
    const ASchoolCourseRules* Rules = nullptr;
    for (TActorIterator<ASchoolCourseRules> It(GetWorld()); It; ++It)
    {
        Rules = *It;
        break;
    }

    FString Report = TEXT("lesson,point,x_cm,y_cm,yaw_deg,contacts,grass,blocking\n");
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(SchoolLessonMap), true, this);
    int32 Total = 0, Bad = 0;
    auto CheckPose = [&](int32 Zone, const TCHAR* Name, FVector P, float Yaw)
    {
        const FTransform Pose(FRotator(0, Yaw, 0), P);
        int32 Contacts = 0, Grass = 0;

        for (int32 I = 0; I < 4; ++I)
        {
            FHitResult Hit;
            const FVector W = Pose.TransformPosition(WheelMountsCm[I]);
            if (GetWorld()->LineTraceSingleByChannel(Hit, W + FVector(0, 0, 180), W - FVector(0, 0, 180),
                                                     ECC_Visibility, Params) &&
                Hit.ImpactNormal.Z > .5f)
            {
                ++Contacts;
                UpdateWheelSurface(I, Hit, true);
                Grass += FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, .55f);
            }
        }

        // проверяем место для кузова над дорогой
        const bool Blocking = GetWorld()->OverlapBlockingTestByChannel(
            P, Pose.GetRotation(), ECC_WorldDynamic, FCollisionShape::MakeBox(SchoolCarGeometry::CollisionExtent()), Params);

        ++Total;
        Bad += Contacts != 4 || Grass != 0 || Blocking;
        Report += FString::Printf(TEXT("%d,%s,%.2f,%.2f,%.2f,%d,%d,%d\n"), Zone, Name, P.X, P.Y, Yaw,
                                  Contacts, Grass, Blocking);
    };

    if (Rules)
    {
        for (const auto& Area : Rules->ParkingAreas)
        {
            FVector P = Area.Center;
            P.Z = 65;
            CheckPose(Area.Zone, TEXT("goal"), P, Area.FinalYaw);
            P = Area.Approach;
            P.Z = 65;
            CheckPose(Area.Zone, TEXT("approach"), P, Area.ApproachYaw);
        }

        FString Data;
        const FString Path =
            FPaths::ProjectDir() / TEXT("Source/AUTOSCHOOL/Tests/Fixtures/ParkingPathCandidates.csv");
        if (FFileHelper::LoadFileToString(Data, *Path))
        {
            TArray<FString> Rows;
            Data.ParseIntoArrayLines(Rows);
            for (int32 I = 1; I < Rows.Num(); ++I)
            {
                TArray<FString> Parts;
                Rows[I].ParseIntoArray(Parts, TEXT(","), false);
                if (Parts.Num() != 5)
                    continue;
                CheckPose(FCString::Atoi(*Parts[0]), *Parts[1],
                          FVector(FCString::Atod(*Parts[2]), FCString::Atod(*Parts[3]), 65),
                          FCString::Atof(*Parts[4]));
            }
        }
    }

    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("ParkingPathContacts.csv")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_LESSON_MAP_CHECK poses=%d bad=%d"), Total, Bad);
    FPlatformMisc::RequestExit(false);
}
