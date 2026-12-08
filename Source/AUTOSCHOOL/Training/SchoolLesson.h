// универсальный учебный сценарий: входные данные, этапы, ошибки и результат

#pragma once

#include "CoreMinimal.h"
#include "Training/SchoolCourseRules.h"
#include "Training/SchoolEmergency.h"

// одни и те же учебные нормы используем для оценки и подсказок
// они не заменяют установленные дорожными знаками ограничения
namespace SchoolLessonLimits
{
constexpr float ParkingSpeed = 15.f;
constexpr float RoadSpeed = 25.f;
constexpr float HillMinGapCm = 10.f;
constexpr float HillMaxGapCm = 100.f;
constexpr float HillRollbackCm = 30.f;
constexpr float HillHoldSeconds = 1.f;
constexpr float BumpToleranceKmh = .5f;
}

enum class ESchoolLessonPhase : uint8
{
    Preparation,
    Approach,
    Parking,
    Secure,
    Finished
};

struct FSchoolLessonSample
{
    FVector Position = FVector::ZeroVector;
    float Yaw = 0, Pitch = 0, Speed = 0, ForwardMS = 0, Brake = 0, Steering = 0;
    float ParkingRadiusCm = 0.f;
    int32 Gear = 0, Signal = 0;
    float SignalAge = 0, ParkingBrake = 0;
    bool Belt = false, Lights = false, Engine = false, BrakeLatched = false;
    bool OnGrass = false, Ignition = false;
    FVector Corners[4] = {};
    FVector Wheels[4] = {};
    bool Grounded[4] = {}, Wet[4] = {};
    float BetaDeg = 0.f, YawRate = 0.f;
    bool ABS = false, ESC = false, TCS = false;
};

struct FSchoolLessonError
{
    FName Code;
    FString Message;
    FString Reference;
    FString Measurement; // значение в момент нарушения и учебная норма
    int32 Points = 0;
    float Time = 0;
};

struct FSchoolLesson
{
    int32 Zone = 1, Variant = 1;
    bool bPractice = false, bSystemsOff = false;
    FSchoolEmergencyMetrics Emergency, AssistedMetrics;
    FString AssistedAttemptId;
    float PendingKickMS = 0.f;

    bool IsEmergency() const
    {
        return Zone >= 7 && Zone <= 9;
    }

    bool WantsComparison() const;
    void AdvanceEmergency(float Dt, const FSchoolLessonSample& S);
    FVector EmergencyGoal() const;
    FString TrainingAttemptId, TheoryAttemptId;
    FString CourseRunId;
    int32 CourseStep = 0;
    ESchoolLessonPhase Phase = ESchoolLessonPhase::Preparation;
    FString AttemptId;
    FString Hint, Detail;
    TArray<FSchoolLessonError> Errors;
    TSet<FName> ActiveConditions;

    float Time = 0, SignalAge = 0, StableTime = 0, GrassTime = 0, OverspeedTime = 0;
    float ReverseDistance = 0, DepartureTime = 0;
    int32 Penalty = 0, ReverseEngagements = 0, LastGear = 0;
    bool ReverseChecked = false, Saved = false, DepartureChecked = false;
    bool HasPrevious = false, WasInside = false;
    FSchoolLessonSample Previous;

    // ориентиры только помогают водителю, но не изменяют критерии оценки
    bool RoadActivated = false, RoadBlocked = true, RoadPassed = false, RoadWaited = false;
    float RoadClock = 0, RoadGapCm = 0, RoadHazardAlpha = 0;
    int32 RoadSignal = 0;
    void AdvanceRoad(float Dt, const FSchoolLessonSample& S, const FSchoolRoadArea& R);
    int32 GuideStage = 0;
    float GuideAngle = 0.f, GuideLateralCm = 0.f, GuideAxleCm = 0.f;
    bool bGuideInside = false;
    void UpdateParkingGuide(const FSchoolLessonSample& S, const FSchoolParkingArea& Area);

    bool IsParking() const
    {
        return Zone == 2 || Zone == 3;
    }

    bool IsGraded() const
    {
        return Zone >= 2 && Zone <= 11;
    }

    int32 RouteIndex = 0;
    float HillHoldTime = 0, HillMaxX = 0, MaxRollbackCm = 0, MaxBumpSpeed = 0;
    bool HillHeld = false, RollbackReported = false, GateEntered = false, GateError = false,
         BumpBrakeReported = false;
    TSet<int32> TouchedCones;
    float HillStopGapCm = 0.f, HillAcceptedGapCm = -1.f;

    // расстояние от переднего габарита кузова до ближнего края разметки
    static float DistanceToHillLine(const FSchoolLessonSample& S, const FSchoolRouteArea& Route);

    void UpdatePreparation(const FSchoolLessonSample& S);
    void UpdateSecure(const FSchoolLessonSample& S);
    void AdvanceRoute(float Dt, const FSchoolLessonSample& S, const FSchoolRouteArea& Route);
    FVector RouteGoal(const FSchoolRouteArea& Route) const;

    bool IsFinished() const
    {
        return IsGraded() && Phase == ESchoolLessonPhase::Finished;
    }

    FString Title() const;
    FString PhaseName() const;
    int32 Grade() const;

    void Begin(int32 NewZone);
    void Add(FName Code, const FString& Message, int32 Points, const FString& Reference,
             const FString& Measurement = FString());
    void Condition(FName Code, bool Active, const FString& Message, int32 Points, const FString& Reference,
                   const FString& Measurement = FString());
    bool IsParked(const FSchoolLessonSample& S, const FSchoolParkingArea& Area) const;
    void Advance(float Dt, const FSchoolLessonSample& S, const FSchoolParkingArea* Area,
                 const FSchoolRouteArea* Route = nullptr, const FSchoolRoadArea* Road = nullptr);
};
