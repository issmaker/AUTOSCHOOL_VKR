// проверяем подсказки на заданных событиях
#include "Training/SchoolLessonHints.h"
#include "Training/SchoolLesson.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void RunSchoolHintUnits()
{
    using D = ESchoolHintDevice;
    using K = ESchoolHintKey;
    FSchoolHintInput Input;
    float Axes[5] = {};
    Input.Observe(false, false, true, Axes);
    const bool Connect = Input.Device == D::Keyboard;
    Input.Observe(false, true, true, Axes);
    const bool Pad = Input.Device == D::DualSense;
    Axes[0] = .6f;
    Input.Observe(false, false, true, Axes);
    Input.Observe(true, false, true, Axes);
    const bool Keyboard = Input.Device == D::Keyboard;
    Input.Observe(false, false, true, Axes);
    Axes[0] = .62f;
    Input.Observe(false, false, true, Axes);
    const bool NoSteal = Input.Device == D::Keyboard;
    Axes[0] = .85f;
    Input.Observe(false, false, true, Axes);
    const bool Analog = Input.Device == D::DualSense;
    Input.Observe(false, false, false, Axes);
    const bool Disconnect = Input.Device == D::Keyboard;
    Input.Observe(false, true, false, Axes);
    const bool Generic = Input.Device == D::Gamepad;

    FSchoolLesson L;
    L.Begin(2);
    auto Hint = [&](D Device, bool Assist, int32 Gear = 0, int32 Signal = 0, float Speed = 0.f)
    { return BuildSchoolHint(L, Device, Assist, Gear, Signal, Speed, nullptr); };
    const bool Belt = Hint(D::Keyboard, true).Keys == TArray<K>{K::B} &&
                      Hint(D::DualSense, true).Keys == TArray<K>{K::Circle};
    L.Hint = TEXT("Включи ближний свет");
    const bool Lights = Hint(D::DualSense, true).Keys == TArray<K>{K::DUp};
    L.Hint = TEXT("Запусти двигатель");
    const bool Start = Hint(D::Keyboard, true).Keys == TArray<K>{K::I} &&
                       Hint(D::DualSense, true).Keys == TArray<K>{K::R2, K::L3};
    L.Hint = TEXT("Включи первую передачу");
    const bool Manual = Hint(D::DualSense, false, 0).Keys == TArray<K>{K::L2, K::R1} &&
                        Hint(D::Keyboard, false, 0).Keys == TArray<K>{K::Shift, K::E};
    L.Hint = TEXT("Включи нейтраль");
    const bool Direction = Hint(D::DualSense, true, 1).Keys == TArray<K>{K::L1} &&
                           Hint(D::DualSense, true, -1).Keys == TArray<K>{K::R1};
    L.Hint = TEXT("Сними с ручника");
    const bool Handbrake = Hint(D::Keyboard, true).Keys == TArray<K>{K::H} &&
                           Hint(D::DualSense, true).Keys == TArray<K>{K::DDown};
    L.Phase = ESchoolLessonPhase::Parking;
    L.Hint = TEXT("Остановись у метки");
    const auto ManualBrake = Hint(D::DualSense, false, 1, 0, 18);
    const auto AssistBrake = Hint(D::DualSense, true, 1, 0, 18);
    const bool Pedals = ManualBrake.Keys == TArray<K>{K::Cross} && AssistBrake.Keys == TArray<K>{K::L2};
    const bool Speed = ManualBrake.Target.Contains(TEXT("15")) && ManualBrake.Actual.Contains(TEXT("18.0")) &&
                       ManualBrake.bOverTarget;
    L.bPractice = true;
    const auto Hidden = Hint(D::DualSense, true, 1, 0, 18);
    const bool Practice = Hidden.Keys.IsEmpty() && Hidden.Target.IsEmpty() && Hidden.Actual.IsEmpty();
    L.Add(TEXT("qa_speed"), TEXT("Тест"), 5, TEXT("Учебный лимит"), TEXT("Было 18.0 · лимит 15 км/ч"));
    const bool Snapshot = L.Errors.Num() == 1 && L.Errors[0].Measurement.Contains(TEXT("18.0"));

    const bool Pass = Connect && Pad && Keyboard && NoSteal && Analog && Disconnect && Generic && Belt &&
                      Lights && Start && Manual && Direction && Handbrake && Pedals && Speed && Practice &&
                      Snapshot;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"connect_not_input\":%d,\"pad_button\":%d,\"keyboard\":%d,\"held_axis_no_steal\":%d,\"axis_change\":%d,\"disconnect\":%d,\"generic_pad\":%d,\"belt\":%d,\"lights\":%d,\"ignition\":%d,\"manual_shift\":%d,\"gear_direction\":%d,\"parking_brake\":%d,\"pedal_mode\":%d,\"speed_target\":%d,\"practice_hidden\":%d,\"error_measurement\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Connect, Pad, Keyboard, NoSteal, Analog, Disconnect, Generic,
        Belt, Lights, Start, Manual, Direction, Handbrake, Pedals, Speed, Practice, Snapshot);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/HintUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_HINT_UNIT %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
