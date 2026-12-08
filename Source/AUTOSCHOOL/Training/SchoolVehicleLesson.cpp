// собираем данные о машине и проверяем ход урока

#include "Vehicle/SchoolVehiclePawn.h"
#include "SchoolDevelopment.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Training/SchoolCourseRules.h"
#include "Components/BoxComponent.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/Parse.h"

// запуск курса и выбор упражнения
void ASchoolVehiclePawn::InitTrainingCourse()
{
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCheckAutodrom")) ||
        FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolLessonMapCheck")) ||
        FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCollisionTest")) ||
        FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCollisionImpacts")) ||
        FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolEmergencyMapCheck")))
        return;
    if (bSelfTest || bMechanicsTest || bHandlingTest || bSafetyTest || bAccelTest)
        return;

    for (TActorIterator<ASchoolCourseRules> It(GetWorld()); It; ++It)
    {
        CourseRules = *It;
        break;
    }

    if (CourseRules)
    {
        if (EmergencyDriveZone >= 7 && EmergencyDriveZone <= 9)
        {
            Student.Ready = true;
            SelectTrainingZone(EmergencyDriveZone, 1, true, bEmergencyTestOff);
            return;
        }
        int32 Zone = 2;
        const bool Explicit = FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolStartZone="), Zone);

        // в проверках маршрута сразу начинаем поездку
        if (RouteDriveZone >= 4 && RouteDriveZone <= 6)
        {
            SelectTrainingZone(RouteDriveZone);
            return;
        }

        if (!OnlineMode() && !Student.LoadOrCreate(StudentStorageRoot()))
            UE_LOG(LogTemp, Error, TEXT("SCHOOL_PROFILE_LOAD_FAILED"));
        float ExplicitVolume = 0.f;
        if (Student.Ready && !FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolAudioVolume="), ExplicitVolume))
            VehicleAudioVolume = Student.Volume;
        RefreshStudent();
        LoadTheoryProgress();

        // ждём выбора урока и результата теста
        SelectTrainingZone(1);
        bParkingBrakeLatched = true;
        ParkingBrakeAmount = 1.f;
        Gear = 0;
        bIgnition = bEngineRunning = false;
        EngineRPM = EngineTorqueNm = ClutchTorqueNm = 0.f;
        bHasDrivingSession = false;
        OpenMainMenu();
        SelectedLessonZone = FMath::Clamp(Zone, 1, 14);
        SelectedLessonVariant = 1;
        if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolShowLessonMenu")))
            MenuPage = ESchoolMenuPage::Lessons;
        if (OnlineMode())
        {
            OpenOnlineLogin();
            return;
        }
        if (Explicit && !FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolShowLessonMenu")))
            RequestLessonStart(SelectedLessonZone, 1);
    }
}

bool ASchoolVehiclePawn::SelectTrainingZone(int32 Zone, int32 Variant, bool bPractice, bool bSystemsOff)
{
    if (!CourseRules)
        return false;

    if (OnlineMode() && Zone >= 2 && Zone <= 11 &&
        (!Network() || !Network()->Allows(Zone) || !Student.bServerAccount))
    {
        MenuNotice = TEXT("Нет подтверждённого допуска от сервера.");
        return false;
    }
    if (OnlineMode() && (bFullCourse || (Zone >= 7 && Zone <= 9)) &&
        Zone >= 2 && Zone <= 11 && (!Network() || !Network()->ExtendedReady()))
    {
        MenuNotice = TEXT("Требуется обновление серверной аналитики (этап 33).");
        return false;
    }

    // проверяем наличие площадки на карте
    const FSchoolRoadArea* Road = CourseRules->FindRoad(Zone, Variant);
    if ((Zone == 10 || Zone == 11) && !Road)
        return false;
    const FSchoolParkingArea* Parking = CourseRules->FindParking(Zone, Variant);
    if ((Zone == 2 || Zone == 3) && !Parking)
        return false;
    const auto* Route = CourseRules->FindRoute(Zone, Variant);
    if (Zone == 6 && Variant == 2 && !Route)
        return false;

    const FName Tag(*FString::Printf(TEXT("VehicleTestZone%d"), Zone));
    for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
    {
        if (!It->ActorHasTag(Tag))
            continue;

        // сохраняем итог завершённой попытки перед переходом
        SaveLessonResult();
        if (Lesson.IsFinished() && !Lesson.Saved)
        {
            MenuNotice = TEXT("Не удалось сохранить текущую попытку.");
            return false;
        }
        ResetRoadVisuals();
        ResetEmergencyVisuals();
        const FString PreviousTraining = bPractice && Lesson.Zone == Zone && Lesson.Variant == Variant &&
                                                 Lesson.IsFinished() && !Lesson.bPractice
                                             ? Lesson.AttemptId
                                             : Lesson.TrainingAttemptId;
        const bool Same = Lesson.Zone == Zone && Lesson.Variant == Variant;
        const FString BaselineId =
            bSystemsOff && Same && (Lesson.bSystemsOff || (Lesson.IsFinished() && Lesson.bPractice))
                ? (Lesson.bSystemsOff ? Lesson.AssistedAttemptId : Lesson.AttemptId)
                : FString();
        const FSchoolEmergencyMetrics Baseline =
            Same ? (Lesson.bSystemsOff ? Lesson.AssistedMetrics : Lesson.Emergency)
                 : FSchoolEmergencyMetrics();

        // выбираем стартовую точку для машины
        TestResetPose = It->GetActorTransform();
        if (Route && Route->IsRightAngle())
        {
            FVector Start = Route->CenterLine[0];
            Start.Z = TestResetPose.GetLocation().Z;
            TestResetPose = FTransform(FRotator::ZeroRotator, Start);
        }
        else if (Zone == 3 && Variant == 1)
        {
            constexpr float SpawnOffsetForwardCm = 100.f;
            constexpr float SpawnOffsetRightCm = 122.f;
            TestResetPose.AddToTranslation(TestResetPose.GetUnitAxis(EAxis::X) * SpawnOffsetForwardCm
                                         + TestResetPose.GetUnitAxis(EAxis::Y) * SpawnOffsetRightCm);
        }
        else if (Parking && Variant > 1)
        {
            // для другого кармана сохраняем расстояние до начала манёвра
            const auto* Original = CourseRules->FindParking(Zone, 1);
            const double ApproachLength = FVector::DotProduct(Original->Approach - TestResetPose.GetLocation(),
                                                              FRotator(0, Original->ApproachYaw, 0).Vector());
            FVector Start =
                Parking->Approach - FRotator(0, Parking->ApproachYaw, 0).Vector() * ApproachLength;
            Start.Z = TestResetPose.GetLocation().Z;
            TestResetPose = FTransform(FRotator(0, Parking->ApproachYaw, 0), Start);
        }
        if (Road)
            TestResetPose = FTransform(FRotator(0, Road->StartYaw, 0), Road->Start);

        // переносим машину и настраиваем новую попытку
        CourseRules->ActivateCollisionZone(Zone, Variant);
        ResetCar(TestResetPose);
        ApplyMenuControlHold(false);
        Lesson.Begin(Zone);
        if (bFullCourse && Lesson.IsGraded())
        {
            Lesson.CourseRunId = CourseRunId;
            Lesson.CourseStep = CourseIndex + 1;
        }
        Lesson.bSystemsOff = Lesson.IsEmergency() && bSystemsOff;
        Lesson.AssistedAttemptId = BaselineId;
        if (Lesson.bSystemsOff)
            Lesson.AssistedMetrics = Baseline;
        ApplyStudentVehicleSettings(Lesson.IsGraded());
        bHasDrivingSession = true;
        Lesson.Variant = Variant;
        Lesson.bPractice = bPractice;
        if (const FString* Id = PassedTheory.Find(Zone))
            Lesson.TheoryAttemptId = *Id;
        if (bPractice && !bFullCourse)
            Lesson.TrainingAttemptId = PreviousTraining;

        // сбрасываем счётчики и подсказки урока
        PracticeDelay = 0.f;
        bLessonSelectorOpen = false;
        SelectedLessonZone = Zone;
        SelectedLessonVariant = Variant;
        SelectorNoticeTime = 0.f;
        LessonSignal = 0;
        LessonSignalAge = 0;
        LastSolidError.Reset();
        ActiveJunction = -1;
        JunctionTurn = 0;
        LastCollisionTime = -100.f;
        LessonSettleTime = .8f;

        // в начале урока мотор выключен и машина стоит на ручнике
        if (Lesson.IsGraded())
        {
            Gear = 0;
            bIgnition = bEngineRunning = false;
            EngineRPM = EngineTorqueNm = ClutchTorqueNm = 0.f;
            bBeltFastened = bHeadlights = false;
            TurnSignal = 0;
            bParkingBrakeLatched = true;
            ParkingBrakeAmount = 1.f;
        }

        InitRoadVisuals();
        InitEmergencyVisuals();
        return true;
    }

    return false;
}

void ASchoolVehiclePawn::RestartTrainingAttempt()
{
    if (!CourseRules)
    {
        ResetCar(TestResetPose);
        return;
    }
    if (bFullCourse && Lesson.IsFinished())
    {
        // после завершения упражнения переходим к следующему
        SaveLessonResult();
        if (bFullCourseFinished)
            OpenMainMenu();
        else
            AdvanceFullCourse();
        return;
    }
    // если новая попытка недоступна, продолжаем текущую
    if (!SelectTrainingZone(Lesson.Zone, Lesson.Variant, Lesson.bPractice, Lesson.bSystemsOff))
    {
        if (MenuNotice.IsEmpty())
            MenuNotice = TEXT("Не удалось начать новую попытку.");
        bLessonSelectorOpen = true;
        MenuPage = ESchoolMenuPage::Main;
    }
}

// обновление урока по состоянию автомобиля
void ASchoolVehiclePawn::UpdateTrainingLesson(float Dt)
{
    if (!CourseRules || NeedsMenuControlHold())
        return;

    // записываем результаты обучения и контрольной поездки отдельно
    if (Lesson.IsFinished())
    {
        if (!Lesson.Saved)
            SaveLessonResult();
        if ((!Lesson.bPractice || Lesson.WantsComparison() || (bFullCourse && !bFullCourseFinished)) &&
            Lesson.Saved && !RouteDriveZone && SpeedKmh < .7f)
        {
            PracticeDelay += Dt;
            PracticeDelay = FMath::Min(PracticeDelay, 3.f);
        }
        return;
    }

    if (LessonSettleTime > 0.f)
    {
        LessonSettleTime -= Dt;
        return;
    }

    // считаем время с момента включения поворотника
    if (TurnSignal != LessonSignal)
    {
        LessonSignal = TurnSignal;
        LessonSignalAge = 0.f;
    }
    else if (TurnSignal != 0)
        LessonSignalAge += Dt;

    // проверяем нарушения до обновления этапа
    const auto S = MakeLessonSample();
    const auto* Area = CourseRules->FindParking(Lesson.Zone, Lesson.Variant);

    CheckRoadRules(S);

    if (PendingImpact > .3f && Lesson.Time - LastCollisionTime > 1.5f)
    {
        LastCollisionTime = Lesson.Time;
        Lesson.Add(TEXT("impact"), TEXT("Столкновение с препятствием"), 15, TEXT("Учебный критерий"));
    }

    // обновляем этап и подсказки упражнения
    Lesson.Advance(Dt, S, Area, CourseRules->FindRoute(Lesson.Zone, Lesson.Variant),
                   CourseRules->FindRoad(Lesson.Zone, Lesson.Variant));
    UpdateRoadVisuals();
    UpdateEmergencyVisuals();

    if (Lesson.IsFinished())
        SaveLessonResult();
}

FSchoolLessonSample ASchoolVehiclePawn::MakeLessonSample() const
{
    FSchoolLessonSample S;
    const FTransform Pose = Chassis->GetComponentTransform();
    S.Position = Pose.GetLocation();
    S.Yaw = Pose.Rotator().Yaw;
    S.Pitch = Pose.Rotator().Pitch;
    S.Brake = Brake;
    S.Steering = Steering;
    S.Speed = SpeedKmh;
    if (Lesson.IsParking())
    {
        // постоянный радиус на малой скорости для метки начала поворота
        const float ParkingAngle = SchoolCarGeometry::ParkingSteeringAngleDeg(MaxSteeringDeg);
        const float ParkingTangent = FMath::Tan(FMath::DegreesToRadians(ParkingAngle));
        if (ParkingTangent > UE_SMALL_NUMBER)
            S.ParkingRadiusCm = FMath::Max(.1f, WheelbaseM) * 100.f / ParkingTangent;
    }
    S.ForwardMS = FVector::DotProduct(Chassis->GetPhysicsLinearVelocity(), Pose.GetUnitAxis(EAxis::X)) * .01f;
    S.Gear = Gear;
    S.Signal = TurnSignal;
    S.SignalAge = LessonSignalAge;
    S.ParkingBrake = ParkingBrakeAmount;
    S.Belt = bBeltFastened;
    S.Lights = bHeadlights;
    S.Engine = bEngineRunning;
    S.Ignition = bIgnition;
    S.BrakeLatched = bParkingBrakeLatched;

    // четыре угла кузова без зеркал
    const float X = SchoolCarGeometry::HalfLengthCm, Y = SchoolCarGeometry::HalfWidthCm;
    const FVector LocalCorners[] = {FVector(X, Y, 0), FVector(X, -Y, 0), FVector(-X, Y, 0), FVector(-X, -Y, 0)};

    for (int32 I = 0; I < 4; ++I)
    {
        S.Corners[I] = Pose.TransformPosition(LocalCorners[I]);
        S.Wheels[I] = Pose.TransformPosition(WheelMountsCm[I]);
        S.Grounded[I] = WheelStates[I].bGrounded;
        S.Wet[I] = S.Grounded[I] && WheelStates[I].bWet;
        S.OnGrass |= S.Grounded[I] && FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, .55f);
    }

    // считываем занос и работу систем помощи
    const FVector Local = Pose.InverseTransformVectorNoScale(Chassis->GetPhysicsLinearVelocity());
    S.BetaDeg = S.Speed > 3.f
                    ? FMath::RadiansToDegrees(FMath::Atan2(Local.Y, FMath::Max(20., FMath::Abs(Local.X))))
                    : 0.f;
    S.YawRate = Chassis->GetPhysicsAngularVelocityInRadians().Z;
    S.ABS = bABSActive;
    S.ESC = bESCActive;
    S.TCS = bTCSActive;
    return S;
}

// проверка правил движения
void ASchoolVehiclePawn::CheckRoadRules(const FSchoolLessonSample& S)
{
    if (!CourseRules || !Lesson.HasPrevious)
        return;

    const FSchoolLessonSample& Prev = Lesson.Previous;

    // после переноса машины начинаем следить за дорогой с новой точки
    if (FVector::Dist2D(Prev.Position, S.Position) > 400.f)
    {
        ActiveJunction = -1;
        return;
    }

    if (S.Speed > .5f)
    {
        for (const FSchoolMarkingSegment& Line : CourseRules->SolidLines)
        {
            for (int32 I = 0; I < 4; ++I)
            {
                if (Prev.Grounded[I] && S.Grounded[I] &&
                    ASchoolCourseRules::Crosses(Prev.Wheels[I], S.Wheels[I], Line.A, Line.B))
                {
                    const float* Last = LastSolidError.Find(Line.Group);
                    const bool NewCrossing = !Last || Lesson.Time - *Last > 3.f;
                    LastSolidError.Add(Line.Group, Lesson.Time);
                    if (NewCrossing)
                        Lesson.Add(TEXT("solid_line"), TEXT("Пересечение сплошной"), 15,
                                   TEXT("ПДД, прил. 2, разметка 1.1"));
                    break;
                }
            }
        }
    }

    // определяем поворот по траектории машины
    if (ActiveJunction < 0 && S.ForwardMS > .25f)
    {
        for (int32 I = 0; I < CourseRules->Junctions.Num(); ++I)
        {
            const auto& Area = CourseRules->Junctions[I];
            if (Area.Contains(S.Position) && !Area.Contains(Prev.Position))
            {
                ActiveJunction = I;
                JunctionTurn = 0.f;
                JunctionSignal = 0;
                JunctionSignalAge = 0.f;
                JunctionTurnCaptured = false;
                JunctionEntry = S.Position;
                break;
            }
        }
    }

    if (!CourseRules->Junctions.IsValidIndex(ActiveJunction))
        return;

    const auto& Area = CourseRules->Junctions[ActiveJunction];
    JunctionTurn += FMath::FindDeltaAngleDegrees(Prev.Yaw, S.Yaw);
    if (!JunctionTurnCaptured && FMath::Abs(JunctionTurn) > 7.f)
    {
        JunctionTurnCaptured = true;
        // берём сигнал, который был включён перед началом поворота
        JunctionSignal = Prev.Signal;
        JunctionSignalAge = Prev.SignalAge;
    }

    Lesson.Condition(TEXT("junction_reverse"), Area.ContainsCore(S.Position) && S.ForwardMS < -.3f,
                     TEXT("Задний ход на перекрёстке"), 15, TEXT("ПДД 8.12"));

    if (!Area.Contains(S.Position))
    {
        if (FMath::Abs(JunctionTurn) > 40.f && FVector::Dist2D(JunctionEntry, S.Position) > 300.f)
        {
            // положительный угол означает поворот вправо
            const int32 Expected = JunctionTurn > 0 ? 1 : -1;
            if (JunctionSignal != Expected)
                Lesson.Add(TEXT("junction_signal"), TEXT("Поворот без нужного сигнала"), 5, TEXT("ПДД 8.1"));
            else if (JunctionSignalAge < .5f)
                Lesson.Add(TEXT("junction_signal_late"), TEXT("Поздний сигнал поворота"), 3,
                           TEXT("ПДД 8.2; учебный порог"),
                           FString::Printf(TEXT("Было %.2f с · нужно 0.5 с"), JunctionSignalAge));
        }

        ActiveJunction = -1;
        Lesson.ActiveConditions.Remove(TEXT("junction_reverse"));
    }
}
