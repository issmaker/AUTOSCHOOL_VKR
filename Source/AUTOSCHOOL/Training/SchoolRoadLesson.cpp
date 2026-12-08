// учебная ситуация на перекрёстке или пешеходном переходе
// берём время, положение и сигнал из состояния машины

#include "Training/SchoolLesson.h"

void FSchoolLesson::AdvanceRoad(float Dt, const FSchoolLessonSample& S, const FSchoolRoadArea& R)
{
    const FVector Forward = FRotator(0, R.StartYaw, 0).Vector();
    double Front = -1.e9;
    for (const FVector& Corner : S.Corners)
        Front = FMath::Max(Front, FVector::DotProduct(Corner - R.Line, Forward));
    RoadGapCm = -float(Front);

    if (Phase == ESchoolLessonPhase::Preparation)
    {
        UpdatePreparation(S);
        if (Phase == ESchoolLessonPhase::Preparation)
            return;
    }

    const float Distance = FVector::Dist2D(R.HazardStart, R.HazardEnd);
    const float WalkTime = Distance / FMath::Max(1.f, R.HazardSpeedCm);

    // показываем участника, когда машина приблизится
    // выдерживаем паузу у края дороги в обоих режимах
    if (!RoadActivated && RoadGapCm < 950.f && RoadGapCm > -1200.f)
        RoadActivated = true;
    if (RoadActivated)
        RoadClock += Dt;
    RoadHazardAlpha = FMath::Clamp((RoadClock - .5f) / WalkTime, 0.f, 1.f);
    const float ClearTime = .5f + WalkTime;
    const float GreenTime = ClearTime + (R.SignalGroup ? 2.6f : .45f);
    RoadBlocked = !RoadActivated || RoadClock < GreenTime;

    if (R.SignalGroup)
    {
        // пока поперечное направление занято, водитель видит красный
        // после освобождения выжидаем время переключения и разрешаем движение
        RoadSignal = RoadBlocked ? 0 : 2;
    }

    if (RoadActivated && RoadBlocked && RoadGapCm >= 0.f && RoadGapCm <= 250.f && S.Speed < .7f)
        RoadWaited = true;

    const bool Pedestrian = Zone == 11;
    Condition(TEXT("road_speed"),
              RoadGapCm < 1500.f && RoadGapCm > -300.f && S.Speed > SchoolLessonLimits::RoadSpeed,
              TEXT("Слишком быстрый подъезд"), 5, TEXT("Учебный темп"),
              FString::Printf(TEXT("Было %.1f · лимит %.0f км/ч"), S.Speed, SchoolLessonLimits::RoadSpeed));

    if (!RoadPassed && RoadActivated && RoadGapCm < -1.f)
    {
        RoadPassed = true;
        if (RoadBlocked)
            Add(Pedestrian ? TEXT("pedestrian_yield") : TEXT("red_signal"),
                Pedestrian ? TEXT("Не дождался освобождения перехода") : TEXT("Пересечена линия на красный"),
                15, Pedestrian ? TEXT("ПДД 14.1; учебная ситуация") : TEXT("ПДД 6.13"));
    }

    if (Phase == ESchoolLessonPhase::Secure)
    {
        const float Error = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, R.ExitYaw));
        if (FVector::Dist2D(S.Position, R.Exit) > 240.f || Error > 25.f || S.Speed > .7f)
        {
            Phase = ESchoolLessonPhase::Parking;
            StableTime = 0;
        }
        else
            UpdateSecure(S);
        return;
    }

    if (!RoadPassed)
    {
        Phase = ESchoolLessonPhase::Approach;
        if (RoadBlocked)
        {
            Hint = Pedestrian ? TEXT("Уступи дорогу пешеходу") : TEXT("Остановись перед красным");
            Detail = FString::Printf(TEXT("До границы %.1f м · снизить скорость"),
                                     FMath::Max(0.f, RoadGapCm) * .01f);
            if (RoadWaited && S.Speed < .7f)
            {
                Hint = TEXT("Дождись освобождения дороги");
                Detail = Pedestrian ? TEXT("Пешеход ещё на переходе") : TEXT("Следи за сигналом светофора");
            }
        }
        else
        {
            Hint = R.Turn > 0 ? TEXT("Правый сигнал, затем поворот") : TEXT("Проверь, что дорога свободна");
            Detail = TEXT("Продолжай движение плавно");
        }
        return;
    }

    Phase = ESchoolLessonPhase::Parking;
    Hint = R.Turn ? TEXT("Заверши поворот в свою полосу") : TEXT("Проедь переход полностью");
    Detail = TEXT("Затем остановись у финиша");

    const float ExitDistance = FVector::Dist2D(S.Position, R.Exit);
    const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, R.ExitYaw));
    StableTime =
        !RoadBlocked && ExitDistance < 200.f && Angle < 20.f && S.Speed < .7f ? StableTime + Dt : 0.f;
    if (StableTime >= .5f)
    {
        Phase = ESchoolLessonPhase::Secure;
        UpdateSecure(S);
    }
}
