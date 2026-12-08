// ориентиры парковки вычисляются из позы задней оси и геометрии кармана
// это подсказки для конкретного учебного автомобиля, а не ограничения экзамена

#include "Training/SchoolLesson.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"

void FSchoolLesson::UpdateParkingGuide(const FSchoolLessonSample& S, const FSchoolParkingArea& A)
{
    const auto Approach = A.ResolveApproach(S.ParkingRadiusCm);
    const FRotator Orientation(0, Approach.Yaw, 0);
    const FVector Forward = Orientation.Vector();
    const FVector Right = Orientation.RotateVector(FVector::RightVector);
    const FVector Rear = (S.Wheels[2] + S.Wheels[3]) * .5;
    const FVector GoalRear = A.Center + FRotator(0, A.FinalYaw, 0).Vector() * SchoolCarGeometry::RearAxleCm;

    // положительный зазор оси означает, что машина ещё впереди ориентира
    GuideAxleCm = float(FVector::DotProduct(Rear - Approach.RearAxle, Forward));
    GuideLateralCm = float(FVector::DotProduct(GoalRear - Rear, Right));
    GuideAngle = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, A.FinalYaw));

    bGuideInside = true;
    for (const FVector& P : S.Corners)
        bGuideInside &= A.Contains(P, 2.f);

    if (Phase == ESchoolLessonPhase::Approach || Phase == ESchoolLessonPhase::Preparation)
    {
        GuideStage = 0;
        return;
    }

    // когда машина уже в кармане, она может завершить манёвр по любой траектории
    // для завершения нужно выровнять колёса и остановиться
    if (bGuideInside && GuideAngle <= 12.f)
    {
        GuideStage = 4;
        Hint = TEXT("Выровняй колёса и остановись");
        Detail = TEXT("Кузов внутри места");
        return;
    }

    const float TurnAngle = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, Approach.Yaw));
    if (!Approach.bRecorded && !Approach.IsDiagonal() && GuideStage <= 1 && TurnAngle < 12.f && GuideAxleCm < -18.f)
    {
        GuideStage = 1;
        Hint = TEXT("Подъедь чуть вперёд до метки");
        Detail = FString::Printf(TEXT("Осталось %.2f м · руль прямо"), -GuideAxleCm * .01f);
        return;
    }

    if (S.Gear != -1)
    {
        Hint = TEXT("Оцени положение и включи R");
        Detail = TEXT("Поправь машину медленно, если нужно");
        return;
    }

    if (S.Speed > 8.f)
    {
        Hint = TEXT("Снизь скорость манёвра");
        Detail = TEXT("Рекомендуется 4–8 км/ч");
        return;
    }

    if (Approach.bRecorded)
    {
        // метка ставит машину в записанное положение
        // дальнейший поворот водитель выбирает по месту
        GuideStage = GuideAngle > 8.f ? 2 : 3;
        Hint = Zone == 2 ? TEXT("Сдавай назад и выравнивай кузов") : TEXT("Заезжай в карман задним ходом");
        Detail = FString::Printf(TEXT("Угол кузова к месту %.0f°"), GuideAngle);
        return;
    }

    if (Zone == 2)
    {
        // радиус задней оси при полном повороте колес
        const float NominalRadius = SchoolCarGeometry::ParallelGuideRadiusCm;
        const float Radius = S.ParkingRadiusCm > 0.f
                                 ? FMath::Clamp(S.ParkingRadiusCm, NominalRadius - 100.f, NominalRadius)
                                 : NominalRadius;
        const float RemainingArc = Radius * (1.f - FMath::Cos(FMath::DegreesToRadians(TurnAngle)));
        if (GuideStage < 2)
        {
            if (GuideAxleCm > 18.f && TurnAngle < 12.f)
            {
                GuideStage = 1;
                Hint = TEXT("Сдай назад до ориентира оси");
                Detail = FString::Printf(TEXT("Осталось %.2f м · руль прямо"), GuideAxleCm * .01f);
                return;
            }

            GuideStage = 2;
        }

        if (GuideStage == 2 && TurnAngle >= 25.f && GuideLateralCm <= RemainingArc + 8.f)
            GuideStage = 3;

        if (GuideStage == 2)
        {
            Hint = S.Steering < .85f ? TEXT("У метки поверни руль до упора вправо")
                                     : TEXT("Медленно двигайся назад");
            Detail = FString::Printf(TEXT("Угол кузова %.0f°"), TurnAngle);
        }
        else if (GuideAngle > 8.f)
        {
            Hint = S.Steering > -.85f ? TEXT("Остановись, поверни руль до упора влево")
                                      : TEXT("Медленно назад до выравнивания");
            Detail = FString::Printf(TEXT("До параллельного положения %.0f°"), GuideAngle);
        }
        else
        {
            Hint = TEXT("Руль прямо, поправь положение");
            Detail = TEXT("Убедись, что весь кузов в рамке");
        }
    }
    else
    {
        const FVector ToTurn = Rear - Approach.TurnRearAxle;
        const float StraightRemaining = float(FVector::DotProduct(ToTurn, Forward));
        if (Approach.IsDiagonal() && GuideStage <= 1)
        {
            const float SideError = float(FMath::Abs(FVector::DotProduct(ToTurn, Right)));
            if (StraightRemaining > 8.f)
                Hint = TEXT("Сдай по диагонали с прямыми колёсами");
            else if (StraightRemaining < -8.f || SideError > 8.f || TurnAngle > 4.f)
                Hint = TEXT("Совмести ось и кузов с меткой поворота");
            else if (S.Speed > .7f)
                Hint = TEXT("Остановись у метки поворота");
            else
                GuideStage = 2;

            if (GuideStage <= 1)
            {
                GuideStage = 1;
                Detail = FString::Printf(TEXT("До поворота %.2f м · разница угла %.0f°"),
                                         FMath::Abs(StraightRemaining) * .01f, TurnAngle);
                return;
            }
        }
        if (!Approach.IsDiagonal() && GuideStage <= 1 && TurnAngle < 12.f && GuideAxleCm > 18.f)
        {
            GuideStage = 1;
            Hint = TEXT("Сдай назад до линии оси");
            Detail = FString::Printf(TEXT("Осталось %.2f м · руль прямо"), GuideAxleCm * .01f);
        }
        else if (GuideAngle > 8.f)
        {
            GuideStage = 2;
            Hint = S.Steering * A.Signal >= .85f
                       ? TEXT("Медленно двигайся назад")
                       : A.Signal > 0 ? TEXT("Остановись, поверни руль до упора вправо")
                                      : TEXT("Остановись, поверни руль до упора влево");
            Detail = FString::Printf(TEXT("Осталось повернуть кузов на %.0f°"), GuideAngle);
        }
        else
        {
            GuideStage = 3;
            Hint = TEXT("Руль прямо — продолжай назад");
            Detail = TEXT("Проверь боковые границы кармана");
        }
    }
}
