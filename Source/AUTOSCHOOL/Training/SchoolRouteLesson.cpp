// учебные манёвры на эстакаде, неровностях и змейке
// оцениваем наблюдаемые действия, силы и управление не изменяем

#include "Training/SchoolLesson.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"

namespace
{
bool InLane(const FSchoolLessonSample& S, const FSchoolRouteArea& R)
{
    for (const FVector& Corner : S.Corners)
    {
        if (!R.IsRightAngle())
        {
            if (FMath::Abs(Corner.Y - R.CenterY) > R.HalfWidth)
                return false;
            continue;
        }

        const FVector Point(Corner.X, Corner.Y, R.CenterLine[0].Z);
        bool Inside = false;
        for (int32 I = 1; I < R.CenterLine.Num() && !Inside; ++I)
        {
            FVector Start = R.CenterLine[I - 1], End = R.CenterLine[I];
            if (I == 1 || I == R.CenterLine.Num() - 1)
            {
                // передний и задний габариты могут выступать за створ
                const FVector Extension = (End - Start).GetSafeNormal() * SchoolCarGeometry::HalfLengthCm;
                if (I == 1)
                    Start -= Extension;
                if (I == R.CenterLine.Num() - 1)
                    End += Extension;
            }
            Inside = FMath::PointDistToSegmentSquared(Point, Start, End) <= FMath::Square(R.HalfWidth);
        }
        if (!Inside)
            return false;
    }
    return true;
}

bool CrossForward(float From, float To, float X)
{
    return From < X && To >= X;
}

bool TouchCone(const FSchoolLessonSample& S, const FVector& Cone, float Radius)
{
    // переводим центр конуса в систему координат кузова
    // находим расстояние от центра конуса до ближайшего края кузова
    const FVector Local = FRotator(0, -S.Yaw, 0).RotateVector(Cone - S.Position);
    const float Dx = FMath::Max(0.f, float(FMath::Abs(Local.X)) - SchoolCarGeometry::HalfLengthCm);
    const float Dy = FMath::Max(0.f, float(FMath::Abs(Local.Y)) - SchoolCarGeometry::HalfWidthCm);
    return Dx * Dx + Dy * Dy <= Radius * Radius;
}
}

float FSchoolLesson::DistanceToHillLine(const FSchoolLessonSample& S, const FSchoolRouteArea& R)
{
    // координаты углов уже учитывают поворот и наклон кузова
    // дистанция положительна, пока передняя часть не достигла линии
    double FrontX = S.Corners[0].X;
    for (const FVector& Corner : S.Corners)
        FrontX = FMath::Max(FrontX, Corner.X);

    return float(R.StopPoint.X - R.StopLineHalfLengthCm - FrontX);
}

FVector FSchoolLesson::RouteGoal(const FSchoolRouteArea& R) const
{
    if (Zone == 4 && !HillHeld)
        return R.StopPoint - FVector(R.StopLineHalfLengthCm, 0, 0);
    if (Zone != 4 && RouteIndex < R.Gates.Num())
    {
        const auto& G = R.Gates[RouteIndex];
        return G.Center + FVector(0, G.Side * 190.f, 4.f);
    }
    return R.FinishPoint();
}

void FSchoolLesson::AdvanceRoute(float Dt, const FSchoolLessonSample& S, const FSchoolRouteArea& R)
{
    if (Zone == 4 && !HillHeld)
        HillStopGapCm = DistanceToHillLine(S, R);

    if (Zone != 4 && R.Gates.IsEmpty())
    {
        Hint = TEXT("Маршрут не настроен");
        return;
    }

    if (Phase == ESchoolLessonPhase::Preparation)
    {
        UpdatePreparation(S);
        if (Phase == ESchoolLessonPhase::Preparation)
            return;
    }

    const float X = S.Position.X;
    const bool InCourse = X >= R.BeginX - 250.f && X <= R.FinishX + 400.f;
    const bool Lane = InLane(S, R);
    const bool Stopped = S.Speed < .7f;
    const bool Forward = S.ForwardMS > .1f;
    const bool NearFinish = (R.IsRightAngle() ? FVector::Dist2D(S.Position, R.FinishPoint()) < 150.f
                                               : FMath::Abs(X - R.FinishX) < 150.f) && Lane &&
                            FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 0)) < 20.f;
    const bool Moving = S.Speed > 1.f;
    const bool AllGround = S.Grounded[0] && S.Grounded[1] && S.Grounded[2] && S.Grounded[3];
    const bool HeadingOK = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 0.f)) < 45.f;

    Condition(TEXT("route_boundary"), InCourse && !Lane, TEXT("Выход за границу маршрута"), 10,
              TEXT("Учебный критерий"));
    Condition(TEXT("route_reverse"), InCourse && S.ForwardMS < -.3f && Zone != 4,
              TEXT("Движение назад на маршруте"), 5, TEXT("Учебный критерий"));

    OverspeedTime = InCourse && S.Speed > R.LimitKmh ? OverspeedTime + Dt : 0.f;
    Condition(TEXT("route_speed"), OverspeedTime > .5f, TEXT("Превышен темп упражнения"), 5,
              TEXT("Учебный лимит"),
              FString::Printf(TEXT("Было %.1f · лимит %.0f км/ч"), S.Speed, R.LimitKmh));

    if (Phase == ESchoolLessonPhase::Secure)
    {
        if (!NearFinish || !Stopped)
        {
            Phase = ESchoolLessonPhase::Parking;
            StableTime = 0;
            Hint = TEXT("Вернись к финишной метке");
            Detail = TEXT("Остановись в пределах полосы");
        }
        else
            UpdateSecure(S);
        return;
    }

    const float Entry = Zone == 4        ? R.StopPoint.X - 400.f
                        : R.IsRightAngle() ? R.BeginX
                        : R.Gates.Num()    ? R.Gates[0].Center.X - R.Gates[0].HalfLength - 400.f
                                           : R.BeginX;
    if (Phase == ESchoolLessonPhase::Approach && X < Entry)
    {
        Hint = S.Signal == -1 && Time - DepartureTime > 2.f ? TEXT("Выключи левый сигнал")
                                                            : TEXT("Подъедь к началу упражнения");
        Detail = TEXT("Держись полосы, двигайся плавно");
        return;
    }
    Phase = ESchoolLessonPhase::Parking;
    if (S.Signal == -1 && Time - DepartureTime > 2.f)
    {
        Hint = TEXT("Выключи левый сигнал");
        Detail = TEXT("После начала движения");
    }

    if (Zone == 4)
    {
        // засчитываем остановку перед ближним краем линии
        // оставляем бамперу от 10 до 100 сантиметров до линии
        // центр машины не является критерием остановки
        const bool AtStop = HillStopGapCm >= SchoolLessonLimits::HillMinGapCm &&
                            HillStopGapCm <= SchoolLessonLimits::HillMaxGapCm && Lane &&
                            FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 0)) < 15.f && S.Pitch > 3.f &&
                            AllGround;

        if (!HillHeld)
        {
            Hint = TEXT("Остановись перед линией");
            Detail =
                FString::Printf(TEXT("До линии от бампера: %.2f м"), FMath::Max(0.f, HillStopGapCm) * .01f);
            if (HillStopGapCm < 0.f)
            {
                Hint = TEXT("Передняя часть за линией");
                Detail = TEXT("Аккуратно вернись за линию");
            }
            else if (AtStop && Stopped)
            {
                Hint = S.BrakeLatched && S.ParkingBrake > .85f ? TEXT("Удерживай машину на уклоне")
                                                               : TEXT("Затяни ручник на уклоне");
                Detail = FString::Printf(TEXT("До линии %.0f см"), HillStopGapCm);
            }
            HillHoldTime =
                AtStop && Stopped && S.BrakeLatched && S.ParkingBrake > .85f ? HillHoldTime + Dt : 0.f;
            if (HillHoldTime >= SchoolLessonLimits::HillHoldSeconds)
            {
                HillHeld = true;
                HillMaxX = X;
                HillAcceptedGapCm = HillStopGapCm;
                RouteIndex = 1;
            }

            Condition(TEXT("hill_missed"), HillStopGapCm < -0.5f, TEXT("Передний габарит за линией"), 15,
                      TEXT("Остановка перед стоп-линией"),
                      FString::Printf(TEXT("За линией %.0f см"), -HillStopGapCm));
        }

        if (HillHeld)
        {
            // находим откат по разнице между самой дальней и текущей точками подъёма
            // на карте измеряем откат в сантиметрах
            if (RouteIndex < 2)
            {
                HillMaxX = FMath::Max(HillMaxX, X);
                MaxRollbackCm = FMath::Max(MaxRollbackCm, HillMaxX - X);
            }
            if (MaxRollbackCm > SchoolLessonLimits::HillRollbackCm && !RollbackReported)
            {
                RollbackReported = true;
                Add(TEXT("hill_rollback"), TEXT("Откат более 30 см"), 15, TEXT("Учебный критерий"),
                    FString::Printf(TEXT("Было %.1f · до %.0f см"), MaxRollbackCm,
                                    SchoolLessonLimits::HillRollbackCm));
            }
            Hint = S.BrakeLatched ? TEXT("Начни движение без отката") : TEXT("Плавно проедь эстакаду");
            Detail = FString::Printf(TEXT("Макс. откат %.0f см"), MaxRollbackCm);
            // фиксируем прохождение подъёма, вершины и спуска по центру полосы
            if (Lane && Forward && HeadingOK && AllGround && HasPrevious &&
                CrossForward(Previous.Position.X, X, R.StopPoint.X + 500.f))
                RouteIndex = FMath::Max(RouteIndex, 2);
            if (Lane && Forward && HeadingOK && AllGround && HasPrevious && RouteIndex >= 2 &&
                CrossForward(Previous.Position.X, X, R.FinishX - 280.f))
                RouteIndex = 3;
        }
    }
    else if (Zone == 5)
    {
        if (R.Gates.IsValidIndex(RouteIndex))
        {
            const auto& G = R.Gates[RouteIndex];
            const float Start = G.Center.X - G.HalfLength;
            const float End = G.Center.X + G.HalfLength;
            const float Front = FMath::Max(S.Wheels[0].X, S.Wheels[1].X);
            const float Rear = FMath::Min(S.Wheels[2].X, S.Wheels[3].X);
            const float PrevFront = FMath::Max(Previous.Wheels[0].X, Previous.Wheels[1].X);
            if (HasPrevious && Forward && Lane && HeadingOK && AllGround &&
                CrossForward(PrevFront, Front, Start))
                GateEntered = true;

            Hint = FString::Printf(TEXT("Неровность %d / %d"), RouteIndex + 1, R.Gates.Num());
            Detail = GateEntered ? TEXT("Проезжай плавно, не разгоняйся")
                                 : TEXT("Заранее снизь скорость до 15 км/ч");

            if (GateEntered && (!Lane || !HeadingOK || X < Start - 300.f))
                GateEntered = false;

            if (GateEntered && Front >= Start && Rear <= End)
            {
                MaxBumpSpeed = FMath::Max(MaxBumpSpeed, S.Speed);
                if (S.Speed > G.LimitKmh + SchoolLessonLimits::BumpToleranceKmh && !GateError)
                {
                    GateError = true;
                    Add(TEXT("bump_speed"), TEXT("Слишком быстро на неровности"), 5,
                        TEXT("Учебный темп неровности"),
                        FString::Printf(TEXT("Было %.1f · лимит %.0f км/ч"), S.Speed, G.LimitKmh));
                }
                if (S.Brake > .6f && S.Speed > 3.f && !BumpBrakeReported)
                {
                    BumpBrakeReported = true;
                    // это рекомендация к технике вождения, не штраф за необходимое торможение
                    Detail = TEXT("По возможности тормози до неровности");
                }
            }

            if (GateEntered && Lane && Forward && HeadingOK && AllGround && Rear > End)
            {
                ++RouteIndex;
                GateEntered = GateError = BumpBrakeReported = false;
            }
            else
                Condition(TEXT("route_missed_gate"), X > End + 300.f && !GateEntered,
                          TEXT("Пропущена неровность"), 10, TEXT("Вернись к препятствию"));
        }
    }
    else if (R.IsRightAngle())
    {
        if (R.Gates.IsValidIndex(RouteIndex))
        {
            const auto& Gate = R.Gates[RouteIndex];
            const float BeforeGate = FVector::DotProduct(Previous.Position - Gate.Center, Gate.Forward);
            const float AfterGate = FVector::DotProduct(S.Position - Gate.Center, Gate.Forward);
            const bool Aligned = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, Gate.Forward.Rotation().Yaw)) < 35.f;
            const FVector Side = FVector::CrossProduct(FVector::UpVector, Gate.Forward);
            const bool AtGate = FMath::Abs(FVector::DotProduct(S.Position - Gate.Center, Side)) < R.HalfWidth;
            Hint = RouteIndex == 0 ? TEXT("Следуй по стрелкам в левый поворот")
                                   : TEXT("Поверни направо по разметке");
            Detail = TEXT("Держись внутри маршрута");
            if (HasPrevious && Forward && Lane && AllGround && Aligned && AtGate &&
                CrossForward(BeforeGate, AfterGate, 0.f))
                ++RouteIndex;
            else
                Condition(TEXT("route_missed_gate"), AfterGate > 300.f, TEXT("Пропущен створ поворота"), 10,
                          TEXT("Вернись к пропущенному створу"));
        }
    }
    else if (Zone == 6)
    {
        // для касания декоративного конуса учитываем только его положение
        // проверяем, касается ли конуса повёрнутый кузов
        for (int32 I = 0; I < R.Gates.Num() + R.ExtraCones.Num(); ++I)
        {
            const FVector Cone = I < R.Gates.Num() ? R.Gates[I].Center : R.ExtraCones[I - R.Gates.Num()];
            const float Radius = I < R.Gates.Num() ? R.Gates[I].RadiusCm : 20.f;
            if (!TouchedCones.Contains(I) && FMath::Abs(Cone.X - X) < 300.f && TouchCone(S, Cone, Radius))
            {
                TouchedCones.Add(I);
                Add(TEXT("cone_contact"), TEXT("Задет конус"), 10, TEXT("Учебный критерий"));
            }
        }

        if (R.Gates.IsValidIndex(RouteIndex))
        {
            const auto& G = R.Gates[RouteIndex];
            Hint = FString::Printf(TEXT("Конус %d / %d: %s"), RouteIndex + 1, R.Gates.Num(),
                                   G.Side < 0 ? TEXT("слева") : TEXT("справа"));
            Detail = TEXT("Обойди конус с указанной стороны");

            if (HasPrevious && Forward && Lane && HeadingOK && AllGround &&
                CrossForward(Previous.Position.X, X, G.Center.X))
            {
                // проверяем сторону в момент пересечения створа конуса
                const float T = (G.Center.X - Previous.Position.X) / (X - Previous.Position.X);
                const float Y = FMath::Lerp(float(Previous.Position.Y), float(S.Position.Y), T);
                if ((Y - G.Center.Y) * G.Side < 115.f)
                    Add(TEXT("cone_side"), TEXT("Конус обойдён неверно"), 10, TEXT("Чередование сторон"));
                ++RouteIndex;
            }
            Condition(TEXT("route_missed_gate"), X > G.Center.X + 300.f, TEXT("Пропущен створ конуса"), 10,
                      TEXT("Вернись к пропущенному створу"));
        }
    }

    const bool Done = Zone == 4 ? RouteIndex >= 3 : RouteIndex >= R.Gates.Num();
    if (Done)
    {
        Hint = TEXT("Остановись у финишной метки");
        Detail = TEXT("Полностью остановись, затем закрепи машину");
        StableTime = NearFinish && Stopped && AllGround ? StableTime + Dt : 0.f;
        if (StableTime >= .5f)
        {
            Phase = ESchoolLessonPhase::Secure;
            UpdateSecure(S);
        }
    }
    else if (Moving && S.Signal == -1 && Time - DepartureTime > 2.f)
    {
        Hint = TEXT("Выключи левый сигнал");
        Detail = TEXT("Затем продолжай упражнение");
    }
}
