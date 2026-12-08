// три упражнения на потерю сцепления и обход препятствия
// оцениваем путь машины и её устойчивость, руль остаётся у водителя
#include "Training/SchoolLesson.h"

namespace
{
bool ForwardCross(float From, float To, float Mark)
{
    return From < Mark && To >= Mark;
}
}

FVector FSchoolLesson::EmergencyGoal() const
{
    using namespace SchoolEmergency;
    if (Zone == 7)
        return FVector(!Emergency.HazardShown  ? -2000.f
                       : !Emergency.PassedGate ? GateX
                       : !Emergency.Returned   ? ReturnX
                                               : AvoidFinishX,
                       Emergency.HazardShown && !Emergency.PassedGate ? AvoidY + 400.f : AvoidY, 2);
    if (Zone == 8)
        return FVector(Emergency.Kicked ? StraightFinishX : 27890.f, StraightY, 2);
    const float A = FMath::DegreesToRadians(Emergency.LastCircleAngle + 20.f);
    return FVector(CircleX + CircleRadius * FMath::Cos(A), CircleY + CircleRadius * FMath::Sin(A), 2);
}

bool FSchoolLesson::WantsComparison() const
{
    return IsEmergency() && bPractice && !bSystemsOff;
}

void FSchoolLesson::AdvanceEmergency(float Dt, const FSchoolLessonSample& S)
{
    using namespace SchoolEmergency;
    auto& M = Emergency;
    if (Phase == ESchoolLessonPhase::Preparation)
    {
        UpdatePreparation(S);
        if (Phase == ESchoolLessonPhase::Preparation)
            return;
    }
    const bool Securing = Phase == ESchoolLessonPhase::Secure;
    const bool Stop = S.Speed < .7f;
    const bool Moving = S.Speed > 3.f;
    const bool AllGround = S.Grounded[0] && S.Grounded[1] && S.Grounded[2] && S.Grounded[3];
    const bool AllWet = S.Wet[0] && S.Wet[1] && S.Wet[2] && S.Wet[3];
    const bool RearWet = S.Wet[2] && S.Wet[3] && S.Grounded[2] && S.Grounded[3];
    const bool OldRearWet = Previous.Wet[2] && Previous.Wet[3];
    const float SpeedLimit = Zone == 9 ? CircleMax : Zone == 8 ? StraightMax : AvoidMax;

    M.PeakBeta = FMath::Max(M.PeakBeta, FMath::Abs(S.BetaDeg));
    M.PeakYaw = FMath::Max(M.PeakYaw, FMath::Abs(S.YawRate));
    M.PeakSteering = FMath::Max(M.PeakSteering, FMath::Abs(S.Steering));
    M.ESCSeconds += S.ESC ? Dt : 0.f;
    M.ABSSeconds += S.ABS ? Dt : 0.f;
    M.TCSSeconds += S.TCS ? Dt : 0.f;
    M.WetSeconds += AllWet && Moving ? Dt : 0.f;
    OverspeedTime = S.Speed > SpeedLimit ? OverspeedTime + Dt : 0.f;
    Condition(TEXT("emergency_speed"), OverspeedTime > .5f, TEXT("Превышен учебный темп"), 5,
              TEXT("Учебный критерий"),
              FString::Printf(TEXT("Было %.1f · лимит %.0f км/ч"), S.Speed, SpeedLimit));
    // не штрафуем за полный руль сам по себе: оценивается фактическая потеря устойчивости
    Condition(TEXT("emergency_loss"), S.Speed > 8.f && FMath::Abs(S.BetaDeg) > 35.f,
              TEXT("Потеря устойчивости"), 15, TEXT("Учебный критерий"),
              FString::Printf(TEXT("Угол скольжения %.0f° · предел 35°"), FMath::Abs(S.BetaDeg)));

    bool Finish = false;
    if (Zone == 8)
    {
        M.MaxDeviationCm = FMath::Max(M.MaxDeviationCm, float(FMath::Abs(S.Position.Y - StraightY)));
        if (!RearWet && S.Position.X > 27890 && AllGround)
            M.SeenDry = true;
        // реальное событие контакта двух задних колёс с мокрым покрытием
        // один импульс за попытку, только при движении в направлении участка
        if (!M.Kicked && M.SeenDry && HasPrevious && RearWet && !OldRearWet &&
            S.Position.X < Previous.Position.X && S.ForwardMS > 2.f && S.Speed >= 15.f &&
            FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 180.f)) < 25.f)
        {
            M.Kicked = true;
            M.EntrySpeed = S.Speed;
            PendingKickMS = KickMS;
            Phase = ESchoolLessonPhase::Parking;
            if (S.Speed < StraightMin || S.Speed > StraightMax)
                Add(TEXT("kick_speed"), TEXT("Неверная скорость входа"), 5, TEXT("Учебный критерий"),
                    FString::Printf(TEXT("%.1f км/ч · нужно %.0f–%.0f"), S.Speed, StraightMin, StraightMax));
        }
        if (!M.Kicked)
        {
            Hint = TEXT("Разгонись до 40–55 км/ч");
            Detail = TEXT("Держись центра сухого подъезда");
            if (S.Position.X < 27600.f)
            {
                Hint = TEXT("Вход не засчитан — повтори заезд");
                Detail = TEXT("Входи на мокрый участок от 15 км/ч");
                Condition(TEXT("kick_missed"), true, TEXT("Пропущен вход на мокрую прямую"), 10,
                          TEXT("Учебный критерий"));
            }
        }
        else
        {
            M.SinceKick += Dt;
            const float Heading = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 180.f));
            const bool Stable = M.SinceKick > .35f && FMath::Abs(S.BetaDeg) < 3.f &&
                                FMath::Abs(S.YawRate) < .15f && Heading < 10.f && AllGround;
            if (!M.Recovered)
            {
                M.Stable = Stable ? M.Stable + Dt : 0.f;
                if (M.Stable >= 1.f)
                {
                    M.Recovered = true;
                    M.RecoveryTime = M.SinceKick;
                }
                Hint = TEXT("Поймай машину, затем выровняй руль");
                Detail = TEXT("Руль в сторону увода задней оси");
            }
            else
            {
                Hint = TEXT("Плавно остановись у финиша");
                Detail = TEXT("Стабилизация подтверждена");
            }
            Condition(TEXT("straight_deviation"), FMath::Abs(S.Position.Y - StraightY) > 350.f,
                      TEXT("Уход от центра полосы"), 10, TEXT("Учебный коридор ±3,5 м"),
                      FString::Printf(TEXT("%.1f м от центра"), FMath::Abs(S.Position.Y - StraightY) * .01f));
            Finish = M.Recovered && Stop && Heading < 15.f &&
                     FMath::Abs(S.Position.X - StraightFinishX) < 350.f &&
                     FMath::Abs(S.Position.Y - StraightY) < 650.f;
        }
    }
    else if (Zone == 9)
    {
        const FVector2D V(S.Position.X - CircleX, S.Position.Y - CircleY);
        const float R = V.Size(), Angle = FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X));
        const float Deviation = FMath::Abs(R - CircleRadius);
        M.MaxDeviationCm = FMath::Max(M.MaxDeviationCm, Deviation);
        // засчитываем проезд по всей ширине асфальта
        // отклонение от заданного пути проверяем отдельно
        const bool InRing = R >= 2400.f && R <= 4500.f && !S.OnGrass;
        M.StopRadius = R;
        if (!M.CircleStarted)
        {
            M.CircleStarted = true;
            M.LastCircleAngle = Angle;
        }
        const float Delta = FMath::FindDeltaAngleDegrees(M.LastCircleAngle, Angle);
        if (!M.CircleComplete && InRing && AllGround && S.ForwardMS > .1f && FMath::Abs(Delta) < 5.f)
            M.LapDegrees = FMath::Clamp(M.LapDegrees + Delta, 0.f, 360.f);
        M.LastCircleAngle = Angle;
        if (M.EntrySpeed == 0 && AllWet && S.Speed >= 20.f)
            M.EntrySpeed = S.Speed;
        M.CircleComplete = M.CircleComplete || (M.LapDegrees >= 355.f && M.WetSeconds > 5.f);
        Phase = ESchoolLessonPhase::Parking;
        Condition(TEXT("circle_line"), !M.CircleComplete && Deviation > 450.f, TEXT("Отклонение от круга"),
                  10, TEXT("Учебный коридор ±4,5 м"),
                  FString::Printf(TEXT("%.1f м от линии"), Deviation * .01f));
        Condition(TEXT("circle_reverse"), !M.CircleComplete && Delta < -.03f && Moving,
                  TEXT("Движение против направления"), 5, TEXT("Учебный критерий"));
        Hint =
            M.CircleComplete ? TEXT("Круг завершён — остановись") : TEXT("Удерживай круг, управляй плавно");
        Detail = M.CircleComplete ? TEXT("Остановка на асфальте внутри кольца")
                                  : FString::Printf(TEXT("Пройдено %.0f%% · цель 35–48 км/ч"),
                                                    FMath::Clamp(M.LapDegrees / 355.f * 100.f, 0.f, 100.f));
        Finish = M.CircleComplete && Stop && InRing && AllGround;
    }
    else
    {
        M.MaxDeviationCm = FMath::Max(M.MaxDeviationCm, float(FMath::Abs(S.Position.Y - AvoidY)));
        if (!M.HazardShown && S.Position.X >= -2000.f)
        {
            M.HazardShown = true;
            M.EntrySpeed = S.Speed;
            if (S.Speed < 35.f || S.Speed > AvoidMax)
                Add(TEXT("avoid_entry"), TEXT("Неверный темп въезда"), 5, TEXT("Учебный критерий"),
                    FString::Printf(TEXT("%.1f км/ч · нужно 35–55"), S.Speed));
        }
        if (M.HazardShown)
        {
            Phase = ESchoolLessonPhase::Parking;
            // проверяем всю ширину кузова, которая на плане занимает два метра и тридцать сантиметров
            // непрерывное касание считаем один раз
            double LoX = 1.e9, HiX = -1.e9, LoY = 1.e9, HiY = -1.e9;
            for (const auto& P : S.Corners)
            {
                LoX = FMath::Min(LoX, P.X);
                HiX = FMath::Max(HiX, P.X);
                LoY = FMath::Min(LoY, P.Y);
                HiY = FMath::Max(HiY, P.Y);
            }
            Condition(TEXT("avoid_contact"),
                      LoX < ObstacleX + 30.f && HiX > ObstacleX - 30.f && LoY < AvoidY + 115.f &&
                          HiY > AvoidY - 115.f,
                      TEXT("Задето препятствие"), 15, TEXT("Учебный критерий"));
            if (!M.PassedGate && HasPrevious && ForwardCross(Previous.Position.X, S.Position.X, GateX))
            {
                M.PassedGate = true;
                if (S.Position.Y < AvoidY + 240.f)
                    Add(TEXT("avoid_gate"), TEXT("Не выполнен обход справа"), 10, TEXT("Учебный критерий"));
            }
            if (M.PassedGate && HasPrevious && ForwardCross(Previous.Position.X, S.Position.X, ReturnX))
            {
                M.Returned = true;
                if (FMath::Abs(S.Position.Y - AvoidY) > 240.f)
                    Add(TEXT("avoid_return"), TEXT("Не вернулся в свою полосу"), 10,
                        TEXT("Учебный критерий"));
            }
        }
        Hint = !M.HazardShown  ? TEXT("Разгонись до 35–55 км/ч")
               : !M.PassedGate ? TEXT("Объедь препятствие справа")
               : !M.Returned   ? TEXT("Плавно вернись в полосу")
                               : TEXT("Остановись у финиша");
        Detail = !M.HazardShown  ? TEXT("Следи за дорогой")
                 : !M.PassedGate ? TEXT("Не держи руль на упоре без необходимости")
                                 : TEXT("Сохраняй устойчивость");
        Finish = M.Returned && Stop && FMath::Abs(S.Position.X - AvoidFinishX) < 260.f &&
                 FMath::Abs(S.Position.Y - AvoidY) < 250.f &&
                 FMath::Abs(FMath::FindDeltaAngleDegrees(S.Yaw, 0.f)) < 15.f;
    }
    if (Securing)
    {
        if (!Finish)
        {
            Phase = ESchoolLessonPhase::Parking;
            StableTime = 0;
        }
        else
        {
            Phase = ESchoolLessonPhase::Secure;
            UpdateSecure(S);
        }
        return;
    }
    StableTime = Finish ? StableTime + Dt : 0.f;
    if (StableTime >= .5f)
    {
        Phase = ESchoolLessonPhase::Secure;
        M.ExitSpeed = S.Speed;
        UpdateSecure(S);
    }
}
