// состояние последнего устройства и обозначения управляющих действий
// эта информация нужна только интерфейсу, а не физической модели

#pragma once

#include "CoreMinimal.h"

enum class ESchoolHintDevice : uint8
{
    Keyboard,
    DualSense,
    Gamepad
};

struct FSchoolHintInput
{
    ESchoolHintDevice Device = ESchoolHintDevice::Keyboard;
    float LastAxes[5] = {};
    bool bReady = false, bNative = false;

    bool Observe(bool Keyboard, bool PadButton, bool Native, const float (&Axes)[5]);
};

enum class ESchoolHintKey : uint8
{
    B,
    L,
    I,
    H,
    Q,
    E,
    Z,
    C,
    W,
    S,
    A,
    D,
    Shift,
    Circle,
    Cross,
    Square,
    Triangle,
    DUp,
    DDown,
    DLeft,
    DRight,
    L1,
    R1,
    L2,
    R2,
    L3,
    StickLeft,
    StickRight,
    PadB,
    PadA,
    LB,
    RB,
    LT,
    RT,
    LS,
    Enter,
    Escape,
    UpArrow,
    DownArrow
};

struct FSchoolLessonHint
{
    TArray<ESchoolHintKey> Keys;
    FString Explanation;
    FString Target;
    FString Actual;
    bool bOverTarget = false;
};

struct FSchoolLesson;
struct FSchoolRouteArea;

FSchoolLessonHint BuildSchoolHint(const FSchoolLesson& Lesson, ESchoolHintDevice Device, bool bAssist,
                                  int32 Gear, int32 Signal, float Speed, const FSchoolRouteArea* Route);
const TCHAR* SchoolHintKeyLabel(ESchoolHintKey Key);
