// проводим упражнение и считаем итоговую оценку

#include "SchoolLesson.h"

// начало попытки и названия этапов
void FSchoolLesson::Begin(int32 NewZone)
{
    *this = FSchoolLesson();
    Zone = NewZone;
    AttemptId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    Hint = IsGraded() ? TEXT("Пристегни ремень") : TEXT("Двигайся по правилам");
    Detail = IsGraded() ? TEXT("B / ○ на DualSense") : TEXT("2–6 — учебные упражнения");
}

FString FSchoolLesson::Title() const
{
    if (Zone == 2)
        return TEXT("Параллельная парковка");
    if (Zone == 3)
        return TEXT("Парковка под 90°");
    if (Zone == 4)
        return TEXT("Эстакада");
    if (Zone == 5)
        return TEXT("Неровности");
    if (Zone == 6)
        return Variant == 2 ? TEXT("Змейка: повороты 90°") : TEXT("Змейка");
    if (Zone == 7)
        return TEXT("Контраварийная зона");
    if (Zone == 8)
        return TEXT("Мокрая прямая");
    if (Zone == 9)
        return TEXT("Мокрый круг");
    if (Zone == 10)
        return TEXT("Перекрёсток");
    if (Zone == 11)
        return TEXT("Пешеходный переход");
    return TEXT("Свободная практика");
}

FString FSchoolLesson::PhaseName() const
{
    switch (Phase)
    {
    case ESchoolLessonPhase::Preparation:
        return TEXT("1 / 4 · ПОДГОТОВКА");
    case ESchoolLessonPhase::Approach:
        return IsParking() ? TEXT("2 / 4 · ПОДЪЕЗД") : TEXT("2 / 4 · НАЧАЛО");
    case ESchoolLessonPhase::Parking:
        return TEXT("3 / 4 · МАНЁВР");
    case ESchoolLessonPhase::Secure:
        return TEXT("4 / 4 · ЗАВЕРШЕНИЕ");
    case ESchoolLessonPhase::Finished:
        return TEXT("УПРАЖНЕНИЕ ЗАВЕРШЕНО");
    }
    return FString();
}

// ход упражнения и переходы между этапами
void FSchoolLesson::Advance(float Dt, const FSchoolLessonSample& S, const FSchoolParkingArea* Area,
                            const FSchoolRouteArea* Route, const FSchoolRoadArea* Road)
{
    if (IsFinished())
        return;

    Time += Dt;
    const bool Moving = S.Speed > 1.f;
    const bool Stopped = S.Speed < .7f;

    // проверяем общие нарушения для всех упражнений
    Condition(TEXT("belt"), Moving && !S.Belt, TEXT("Движение без ремня"), 10, TEXT("ПДД 2.1.2"));
    Condition(TEXT("light"), Moving && !S.Lights, TEXT("Движение без света"), 5, TEXT("ПДД 19.5"));
    Condition(TEXT("handbrake"), S.Speed > 2.f && S.ParkingBrake > .8f, TEXT("Движение с ручником"), 5,
              TEXT("Учебный критерий"));
    Condition(TEXT("engine_off_moving"), S.Speed > 3.f && !S.Engine, TEXT("Двигатель выключен в движении"), 5,
              TEXT("Учебный критерий"));

    GrassTime = Moving && S.OnGrass ? GrassTime + Dt : 0;
    Condition(TEXT("grass"), GrassTime > .25f, TEXT("Выезд на газон"), 10, TEXT("Граница учебной дороги"));

    // выбираем правила по виду упражнения
    if (IsEmergency())
    {
        AdvanceEmergency(Dt, S);
        LastGear = S.Gear;
        Previous = S;
        HasPrevious = true;
        return;
    }

    if (Road)
    {
        AdvanceRoad(Dt, S, *Road);
        LastGear = S.Gear;
        Previous = S;
        HasPrevious = true;
        return;
    }

    if (Route && Zone >= 4 && Zone <= 6)
    {
        AdvanceRoute(Dt, S, *Route);
        LastGear = S.Gear;
        Previous = S;
        HasPrevious = true;
        return;
    }

    if (!IsParking() || !Area)
    {
        Hint = TEXT("Двигайся по правилам");
        Detail = TEXT("2–6 — учебные упражнения");
        Previous = S;
        HasPrevious = true;
        return;
    }

    // проверяем скорость и этап парковки
    OverspeedTime = S.Speed > SchoolLessonLimits::ParkingSpeed ? OverspeedTime + Dt : 0.f;
    Condition(
        TEXT("parking_speed"), OverspeedTime > .5f, TEXT("Слишком быстро для парковки"), 5,
        TEXT("Учебный лимит"),
        FString::Printf(TEXT("Было %.1f · лимит %.0f км/ч"), S.Speed, SchoolLessonLimits::ParkingSpeed));

    if (Phase == ESchoolLessonPhase::Preparation || Phase == ESchoolLessonPhase::Approach)
        UpdateParkingGuide(S, *Area);

    if (Phase == ESchoolLessonPhase::Preparation)
        UpdatePreparation(S);

    if (Phase == ESchoolLessonPhase::Approach)
    {
        const FVector Rear = (S.Wheels[2] + S.Wheels[3]) * .5;
        const auto Approach = Area->ResolveApproach(S.ParkingRadiusCm);
        const float Distance = FVector::Dist2D(Rear, Approach.RearAxle);
        const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, Approach.Yaw));
        const bool bAngledAlign = Approach.IsDiagonal() || (Approach.bRecorded && Zone == 3);

        Hint = S.Signal == -1 && Time - DepartureTime > 2.f ? TEXT("Выключи левый сигнал")
                                                            : TEXT("Подъедь к метке задней оси");
        Detail = bAngledAlign
                     ? FString::Printf(TEXT("До метки %.2f м · довернуть кузов на %.0f°"), Distance * .01f, Angle)
                     : FString::Printf(TEXT("До позиции %.1f м · не более 15 км/ч"), Distance * .01f);

        if (Distance < (bAngledAlign ? 35.f : 70.f) && Angle < (bAngledAlign ? 8.f : 15.f))
        {
            Hint = TEXT("Остановись у метки");
            if (Stopped)
            {
                Phase = ESchoolLessonPhase::Parking;
            }
        }
        else if (S.ForwardMS < -.25f && FVector::Dist2D(S.Position, Area->Center) < 1300.f)
        {
            if (!bPractice)
                Add(TEXT("early_reverse"), TEXT("Не занята исходная позиция"), 5, TEXT("Учебный критерий"));
            Phase = ESchoolLessonPhase::Parking;
        }
    }

    if (Phase == ESchoolLessonPhase::Parking)
    {
        if (S.Gear == -1 && LastGear != -1)
        {
            ++ReverseEngagements;
            if (ReverseEngagements == 3)
                Add(TEXT("reverse_retries"), TEXT("Третье включение R"), 15,
                    Zone == 2 ? TEXT("Прил. 8, п. 17.1") : TEXT("Прил. 8, п. 12.1"));
        }

        if (S.ForwardMS < -.15f && S.Gear == -1)
        {
            ReverseDistance += -S.ForwardMS * Dt;
            if (!ReverseChecked)
            {
                ReverseChecked = true;
                if (S.Signal != Area->Signal || S.SignalAge < .5f)
                    Add(TEXT("parking_signal"), TEXT("Нет сигнала перед парковкой"), 5, TEXT("ПДД 8.1–8.2"));
            }
        }

        if (S.Signal != Area->Signal && ReverseDistance < .25f)
        {
            Hint = Area->Signal > 0 ? TEXT("Включи правый поворотник") : TEXT("Включи левый поворотник");
            Detail = Area->Signal > 0 ? TEXT("C / крестовина вправо") : TEXT("Z / крестовина влево");
        }
        else if (S.Gear != -1 && ReverseDistance < .25f)
        {
            Hint = TEXT("Включи заднюю передачу");
            Detail = TEXT("Остановись, затем R");
        }
        else
        {
            UpdateParkingGuide(S, *Area);
        }

        if (IsParked(S, *Area) && ReverseDistance > .5f)
        {
            StableTime += Dt;
            Hint = TEXT("Удерживай автомобиль неподвижно");
            if (StableTime >= .5f)
                Phase = ESchoolLessonPhase::Secure;
        }
        else
        {
            StableTime = 0;
        }
    }

    if (Phase == ESchoolLessonPhase::Secure)
    {
        if (!IsParked(S, *Area))
        {
            Phase = ESchoolLessonPhase::Parking;
            StableTime = 0;
            Hint = TEXT("Вернись в границы места");
            Detail = TEXT("Полностью остановись внутри рамки");
        }
        else
            UpdateSecure(S);
    }

    LastGear = S.Gear;
    Previous = S;
    HasPrevious = true;
}

void FSchoolLesson::UpdatePreparation(const FSchoolLessonSample& S)
{
    const bool Moving = S.Speed > 1.f;

    if (Moving)
    {
        // записываем ошибку и разрешаем курсанту продолжить урок
        if (S.Signal != -1 || S.SignalAge < .5f)
            Add(TEXT("departure_signal"), TEXT("Нет сигнала перед выездом"), 5, TEXT("ПДД 8.1–8.2"));
        DepartureChecked = true;
        Phase = ESchoolLessonPhase::Approach;
        DepartureTime = Time;
    }
    else if (!S.Belt)
    {
        Hint = TEXT("Пристегни ремень");
        Detail = TEXT("B / ○");
    }
    else if (!S.Lights)
    {
        Hint = TEXT("Включи ближний свет");
        Detail = TEXT("L / крестовина вверх");
    }
    else if (!S.Engine && S.Gear != 0)
    {
        Hint = TEXT("Включи нейтраль");
        Detail = TEXT("Q / E или L1 / R1");
    }
    else if (!S.Engine)
    {
        Hint = TEXT("Запусти двигатель");
        Detail = TEXT("I / R2 + L3");
    }
    else if (S.Gear != 1)
    {
        Hint = TEXT("Включи первую передачу");
        Detail = TEXT("В ручном режиме выжми сцепление");
    }
    else if (S.Signal != -1)
    {
        Hint = TEXT("Подай левый сигнал");
        Detail = TEXT("Перед выездом: Z / крестовина влево");
    }
    else if (S.ParkingBrake > .1f || S.BrakeLatched)
    {
        Hint = TEXT("Сними с ручника");
        Detail = TEXT("H / крестовина вниз");
    }
    else
    {
        Hint = TEXT("Плавно начни движение");
        Detail = TEXT("Держись полосы, двигайся к метке");
    }
}

bool FSchoolLesson::IsParked(const FSchoolLessonSample& S, const FSchoolParkingArea& Area) const
{
    // проверяем границы всего кузова
    for (const FVector& Corner : S.Corners)
    {
        if (!Area.Contains(Corner, 2.f))
            return false;
    }

    const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, Area.FinalYaw));
    return Angle <= 12.f && S.Speed < .7f;
}

void FSchoolLesson::UpdateSecure(const FSchoolLessonSample& S)
{
    if (!S.BrakeLatched || S.ParkingBrake < .85f)
    {
        Hint = TEXT("Затяни ручник");
        Detail = TEXT("H / крестовина вниз");
    }
    else if (S.Gear != 0)
    {
        Hint = TEXT("Включи нейтраль");
        Detail = TEXT("Не отпускай автомобиль");
    }
    else if (S.Signal != 0)
    {
        Hint = TEXT("Выключи поворотник");
        Detail = TEXT("Повтори нажатие");
    }
    else if (S.Engine)
    {
        Hint = TEXT("Заглуши двигатель");
        Detail = TEXT("I / R2 + L3");
    }
    else if (S.Lights)
    {
        Hint = TEXT("Выключи свет");
        Detail = TEXT("L / крестовина вверх");
    }
    else if (S.Belt)
    {
        Hint = TEXT("Отстегни ремень");
        Detail = TEXT("Только после остановки: B / ○");
    }
    else
    {
        Phase = ESchoolLessonPhase::Finished;
        Hint = TEXT("Упражнение завершено");
        Detail = FString::Printf(TEXT("Оценка %d из 5 · R — повторить"), Grade());
    }
}

// штрафы и итоговая оценка
void FSchoolLesson::Add(FName Code, const FString& Message, int32 Points, const FString& Reference,
                        const FString& Measurement)
{
    if (IsFinished())
        return;

    FSchoolLessonError E;
    E.Code = Code;
    E.Message = Message;
    E.Reference = Reference;
    E.Measurement = Measurement;
    E.Points = Points;
    E.Time = Time;
    Errors.Add(E);
    Penalty += Points;
}

void FSchoolLesson::Condition(FName Code, bool Active, const FString& Message, int32 Points,
                              const FString& Reference, const FString& Measurement)
{
    // засчитываем нарушение один раз за эпизод
    if (Active)
    {
        if (!ActiveConditions.Contains(Code))
        {
            ActiveConditions.Add(Code);
            Add(Code, Message, Points, Reference, Measurement);
        }
    }
    else
    {
        ActiveConditions.Remove(Code);
    }
}

int32 FSchoolLesson::Grade() const
{
    if (!IsFinished())
        return 1;
    if (Penalty == 0)
        return 5;
    if (Penalty <= 10)
        return 4;
    if (Penalty <= 25)
        return 3;
    return 2;
}
