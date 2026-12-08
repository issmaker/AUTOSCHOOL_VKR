// контраварийные сценарии: размеры согласованы с учебной картой
// скорость и импульс заданы в единицах СИ, положение на карте в сантиметрах
#pragma once
#include "CoreMinimal.h"

namespace SchoolEmergency
{
constexpr float StraightStartX = 33300.f, StraightFinishX = 19000.f, StraightY = 200.f;
constexpr float CircleX = 20200.f, CircleY = 9700.f, CircleRadius = 3400.f;
constexpr float AvoidY = 17200.f, ObstacleX = 1500.f, GateX = 3400.f, ReturnX = 5800.f, AvoidFinishX = 9100.f;
constexpr float KickMS = 1.65f; // поперечное изменение скорости центра масс при свободном теле
constexpr float StraightMin = 40.f, StraightMax = 55.f, CircleMax = 48.f, AvoidMax = 55.f;
}

struct FSchoolEmergencyMetrics
{
    bool Kicked = false, Recovered = false, HazardShown = false, PassedGate = false, Returned = false;
    bool SeenDry = false, LossReported = false;
    float EntrySpeed = 0, PeakBeta = 0, PeakYaw = 0, MaxDeviationCm = 0, PeakSteering = 0;
    float ESCSeconds = 0, ABSSeconds = 0, TCSSeconds = 0, WetSeconds = 0;
    float SinceKick = 0, RecoveryTime = 0, Stable = 0, LapDegrees = 0, LastCircleAngle = 0;
    bool CircleStarted = false, CircleComplete = false;
    float StopRadius = 0.f;
    float ExitSpeed = 0;
};
