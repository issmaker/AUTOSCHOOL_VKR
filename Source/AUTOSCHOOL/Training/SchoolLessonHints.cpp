#include "SchoolLessonHints.h"
#include "Training/SchoolLesson.h"

bool FSchoolHintInput::Observe(bool Keyboard, bool PadButton, bool Native, const float (&Axes)[5])
{
    const auto Before = Device;
    bool PadMoved = false;

    // мёртвая зона устраняет дрожание стиков и курков в покое
    // сравниваем положение с последним заметным движением
    // так распознаётся даже медленное отклонение стика
    for (int32 I = 0; I < 5; ++I)
    {
        const float Value = FMath::Abs(Axes[I]) < .10f ? 0.f : Axes[I];
        if (!bReady || Native != bNative)
            LastAxes[I] = Value;
        else if (FMath::Abs(Value - LastAxes[I]) >= .12f || (Value == 0.f && LastAxes[I] != 0.f))
        {
            PadMoved = true;
            LastAxes[I] = Value;
        }
    }

    if (PadButton || PadMoved)
        Device = Native ? ESchoolHintDevice::DualSense : ESchoolHintDevice::Gamepad;

    // при одновременных событиях в одном кадре предпочтение новой клавише
    // удерживаемая педаль без изменения не перехватывает подсказку обратно
    if (Keyboard || (bNative && !Native && !PadButton && !PadMoved && Device == ESchoolHintDevice::DualSense))
        Device = ESchoolHintDevice::Keyboard;

    bNative = Native;
    bReady = true;
    return Before != Device;
}

const TCHAR* SchoolHintKeyLabel(ESchoolHintKey Key)
{
    using K = ESchoolHintKey;
    switch (Key)
    {
    case K::B:
        return TEXT("B");
    case K::L:
        return TEXT("L");
    case K::I:
        return TEXT("I");
    case K::H:
        return TEXT("H");
    case K::Q:
        return TEXT("Q");
    case K::E:
        return TEXT("E");
    case K::Z:
        return TEXT("Z");
    case K::C:
        return TEXT("C");
    case K::W:
        return TEXT("W");
    case K::S:
        return TEXT("S");
    case K::A:
        return TEXT("A");
    case K::D:
        return TEXT("D");
    case K::Enter:
        return TEXT("Enter");
    case K::Escape:
        return TEXT("Esc");
    case K::UpArrow:
        return TEXT("↑");
    case K::DownArrow:
        return TEXT("↓");
    case K::Shift:
        return TEXT("Shift");
    case K::L1:
        return TEXT("L1");
    case K::R1:
        return TEXT("R1");
    case K::L2:
        return TEXT("L2");
    case K::R2:
        return TEXT("R2");
    case K::L3:
        return TEXT("L3");
    case K::PadB:
        return TEXT("B");
    case K::PadA:
        return TEXT("A");
    case K::LB:
        return TEXT("LB");
    case K::RB:
        return TEXT("RB");
    case K::LT:
        return TEXT("LT");
    case K::RT:
        return TEXT("RT");
    case K::LS:
        return TEXT("LS");
    default:
        return TEXT("");
    }
}

FSchoolLessonHint BuildSchoolHint(const FSchoolLesson& L, ESchoolHintDevice Device, bool bAssist, int32 Gear,
                                  int32 Signal, float Speed, const FSchoolRouteArea* Route)
{
    using K = ESchoolHintKey;
    FSchoolLessonHint H;
    if (L.bPractice || !L.IsGraded() || L.IsFinished())
        return H;

    const FString& Action = L.Hint;
    const bool Keyboard = Device == ESchoolHintDevice::Keyboard;
    const bool Sony = Device == ESchoolHintDevice::DualSense;

    auto Key = [&](K KB, K PS, K GP) { H.Keys.Add(Keyboard ? KB : Sony ? PS : GP); };
    auto Clutch = [&]()
    {
        if (!bAssist)
            Key(K::Shift, K::L2, K::LT);
    };
    auto ShiftTo = [&](int32 Target)
    {
        if (Gear != Target)
        {
            if (Target != 0)
                Clutch();
            if (Gear < Target)
                Key(K::E, K::R1, K::RB);
            else
                Key(K::Q, K::L1, K::LB);
        }
    };
    auto Brake = [&]()
    {
        if (bAssist)
            Key(K::S, K::L2, K::LT);
        else
            Key(K::S, K::Cross, K::PadA);
    };
    auto Turn = [&](int32 Side)
    {
        if (Side < 0)
            Key(K::Z, K::DLeft, K::DLeft);
        else if (Side > 0)
            Key(K::C, K::DRight, K::DRight);
    };

    // единственная таблица привязок подсказок к принятым действиям урока
    // сверяем обозначения с настройками ввода клавиатуры и геймпада
    H.Explanation = L.Detail;
    if (Action == TEXT("Пристегни ремень") || Action == TEXT("Отстегни ремень"))
    {
        Key(K::B, K::Circle, K::PadB);
        H.Explanation = Action == TEXT("Пристегни ремень") ? TEXT("Перед началом движения")
                                                           : TEXT("После закрепления автомобиля");
    }
    else if (Action == TEXT("Включи ближний свет") || Action == TEXT("Выключи свет"))
    {
        Key(K::L, K::DUp, K::DUp);
        H.Explanation = TEXT("Переключи свет");
    }
    else if (Action == TEXT("Запусти двигатель") || Action == TEXT("Заглуши двигатель"))
    {
        Key(K::I, K::R2, K::RT);
        if (!Keyboard)
            Key(K::I, K::L3, K::LS);
        H.Explanation = Keyboard ? TEXT("Удерживай машину на месте") : TEXT("Удерживай газ и нажми стик");
    }
    else if (Action == TEXT("Включи нейтраль") || Action == TEXT("Включи первую передачу") ||
             Action == TEXT("Включи заднюю передачу") || Action == TEXT("Оцени положение и включи R"))
    {
        const int32 Target = Action == TEXT("Включи нейтраль")          ? 0
                             : Action == TEXT("Включи первую передачу") ? 1
                                                                        : -1;
        ShiftTo(Target);
        H.Explanation = Target == 0 ? TEXT("Переключай до N")
                        : !bAssist  ? TEXT("Выжми сцепление и переключи передачу")
                                    : TEXT("Переключай до нужной передачи");
    }
    else if (Action.Contains(TEXT("ручник")) &&
             (Action.StartsWith(TEXT("Затяни")) || Action.StartsWith(TEXT("Сними"))))
    {
        Key(K::H, K::DDown, K::DDown);
        H.Explanation = Action.StartsWith(TEXT("Затяни")) ? TEXT("Закрепи автомобиль")
                                                          : TEXT("Убедись, что можно начать движение");
    }
    else if (Action.Contains(TEXT("левый сигнал")) || Action.Contains(TEXT("левый поворотник")))
    {
        Turn(-1);
        H.Explanation = TEXT("Левый указатель поворота");
    }
    else if (Action.Contains(TEXT("правый поворотник")) || Action.StartsWith(TEXT("Правый сигнал")))
    {
        Turn(1);
        H.Explanation = TEXT("Правый указатель поворота");
    }
    else if (Action == TEXT("Выключи поворотник"))
    {
        Turn(Signal);
        H.Explanation = TEXT("Повтори нажатие включённого указателя");
    }
    else if (Action.StartsWith(TEXT("Руль вправо")) || Action.StartsWith(TEXT("Руль влево")))
    {
        const bool Right = Action.StartsWith(TEXT("Руль вправо"));
        Key(Right ? K::D : K::A, Right ? K::StickRight : K::StickLeft, Right ? K::StickRight : K::StickLeft);
    }
    else if (Action.StartsWith(TEXT("Остановись")) || Action.StartsWith(TEXT("Снизь скорость")))
    {
        Brake();
    }
    else if (Action == TEXT("Плавно начни движение") || Action == TEXT("Начни движение без отката"))
    {
        Key(K::W, K::R2, K::RT);
        if (Action == TEXT("Начни движение без отката"))
            H.Explanation = TEXT("Создай тягу, затем отпусти ручник");
    }

    // в режиме обучения показываем численные подсказки
    // в контрольной попытке показываем только уже допущенные ошибки
    if (L.Phase != ESchoolLessonPhase::Preparation && L.Phase != ESchoolLessonPhase::Secure)
    {
        float Limit = 0.f;
        if (L.IsEmergency())
            Limit = L.Zone == 9   ? SchoolEmergency::CircleMax
                    : L.Zone == 8 ? SchoolEmergency::StraightMax
                                  : SchoolEmergency::AvoidMax;
        else if (L.IsParking())
            Limit = SchoolLessonLimits::ParkingSpeed;
        else if (Route)
            Limit = L.Zone == 5 && Route->Gates.IsValidIndex(L.RouteIndex)
                        ? Route->Gates[L.RouteIndex].LimitKmh
                        : Route->LimitKmh;
        else if ((L.Zone == 10 || L.Zone == 11) && !L.RoadPassed)
            Limit = SchoolLessonLimits::RoadSpeed;
        if (Limit > 0)
        {
            H.Target = FString::Printf(TEXT("Не более %.0f км/ч"), Limit);
            H.Actual = FString::Printf(TEXT("Сейчас %.1f км/ч"), Speed);
            H.bOverTarget = Speed > Limit;
        }
        if (L.Zone == 4 && !L.HillHeld)
        {
            H.Explanation =
                FString::Printf(TEXT("Скорость %.1f / до %.0f км/ч"), Speed, Route ? Route->LimitKmh : 12.f);
            H.Target = FString::Printf(TEXT("Зазор %.2f–%.2f м"), SchoolLessonLimits::HillMinGapCm * .01f,
                                       SchoolLessonLimits::HillMaxGapCm * .01f);
            H.Actual = FString::Printf(TEXT("Сейчас %.2f м"), L.HillStopGapCm * .01f);
            H.bOverTarget = L.HillStopGapCm < 0;
            if (L.HillHoldTime > 0)
                H.Explanation = FString::Printf(TEXT("Удержание %.1f / %.0f с"), L.HillHoldTime,
                                                SchoolLessonLimits::HillHoldSeconds);
        }
        else if (L.Zone == 4 && L.HillHeld && L.RouteIndex < 2)
        {
            H.Target = FString::Printf(TEXT("Откат не более %.0f см"), SchoolLessonLimits::HillRollbackCm);
            H.Actual = FString::Printf(TEXT("Сейчас %.1f см"), L.MaxRollbackCm);
            H.bOverTarget = L.MaxRollbackCm > SchoolLessonLimits::HillRollbackCm;
        }
    }
    return H;
}
