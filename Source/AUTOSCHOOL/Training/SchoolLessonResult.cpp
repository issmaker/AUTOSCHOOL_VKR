// сохраняем оценку и передаём её в очередь отправки

#include "Vehicle/SchoolVehiclePawn.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Serialization/JsonSerializer.h"

namespace
{
struct FLessonResultVehicle
{
    const TCHAR* Drive;
    bool bABS;
    bool bESC;
    bool bTCS;
    bool bSteeringAssist;
    float MassKg;
};

// показатели контраварийного упражнения
void AddEmergencyResultFields(FJsonObject& Result, const FSchoolLesson& Lesson, float MassKg)
{
    const auto& Metrics = Lesson.Emergency;
    Result.SetBoolField(TEXT("systems_off"), Lesson.bSystemsOff);
    Result.SetStringField(TEXT("assisted_attempt_id"), Lesson.AssistedAttemptId);
    Result.SetNumberField(TEXT("entry_speed_kmh"), Metrics.EntrySpeed);
    Result.SetNumberField(TEXT("peak_beta_deg"), Metrics.PeakBeta);
    Result.SetNumberField(TEXT("peak_yaw_rad_s"), Metrics.PeakYaw);
    Result.SetNumberField(TEXT("max_deviation_cm"), Metrics.MaxDeviationCm);
    Result.SetNumberField(TEXT("peak_steering_input"), Metrics.PeakSteering);
    Result.SetNumberField(TEXT("esc_seconds"), Metrics.ESCSeconds);
    Result.SetNumberField(TEXT("abs_seconds"), Metrics.ABSSeconds);
    Result.SetNumberField(TEXT("tcs_seconds"), Metrics.TCSSeconds);
    Result.SetNumberField(TEXT("wet_seconds"), Metrics.WetSeconds);
    Result.SetBoolField(TEXT("rear_impulse_applied"), Metrics.Kicked);
    Result.SetNumberField(TEXT("impulse_ns"), Metrics.Kicked ? MassKg * SchoolEmergency::KickMS : 0.f);
    Result.SetBoolField(TEXT("recovered"), Metrics.Recovered);
    Result.SetNumberField(TEXT("recovery_seconds"), Metrics.RecoveryTime);
    Result.SetNumberField(TEXT("lap_degrees"), Metrics.LapDegrees);
    Result.SetBoolField(TEXT("gate_passed"), Metrics.PassedGate);
    if (Lesson.bSystemsOff && !Lesson.AssistedAttemptId.IsEmpty())
    {
        const auto& Assisted = Lesson.AssistedMetrics;
        Result.SetNumberField(TEXT("assisted_entry_speed_kmh"), Assisted.EntrySpeed);
        Result.SetNumberField(TEXT("assisted_peak_beta_deg"), Assisted.PeakBeta);
        Result.SetNumberField(TEXT("assisted_max_deviation_cm"), Assisted.MaxDeviationCm);
        Result.SetNumberField(TEXT("assisted_recovery_seconds"), Assisted.RecoveryTime);
        Result.SetBoolField(TEXT("entry_speed_comparable"), FMath::Abs(Assisted.EntrySpeed - Metrics.EntrySpeed) <= 3.f);
    }
}

TSharedRef<FJsonObject> BuildLessonResult(const FSchoolLesson& Lesson, const FString& StudentId,
                                         const FLessonResultVehicle& Vehicle, bool bOnline)
{
    const auto Result = MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("attempt_id"), Lesson.AttemptId);
    Result->SetStringField(TEXT("student_id"), StudentId);
    Result->SetStringField(TEXT("profile_scope"), bOnline ? TEXT("server") : TEXT("local"));

    // параметры автомобиля
    Result->SetStringField(TEXT("drive"), Vehicle.Drive);
    Result->SetBoolField(TEXT("abs"), Vehicle.bABS);
    Result->SetBoolField(TEXT("esc"), Vehicle.bESC);
    Result->SetBoolField(TEXT("tcs"), Vehicle.bTCS);
    Result->SetBoolField(TEXT("speed_steering_assist"), Vehicle.bSteeringAssist);

    // упражнение и связанные попытки
    Result->SetNumberField(TEXT("lesson_id"), Lesson.Zone);
    Result->SetNumberField(TEXT("variant"), Lesson.Variant);
    Result->SetStringField(TEXT("mode"), Lesson.bPractice ? TEXT("practice") : TEXT("training"));
    Result->SetStringField(TEXT("training_attempt_id"), Lesson.TrainingAttemptId);
    Result->SetStringField(TEXT("theory_attempt_id"), Lesson.TheoryAttemptId);
    if (!Lesson.CourseRunId.IsEmpty())
    {
        Result->SetStringField(TEXT("course_id"), Lesson.CourseRunId);
        Result->SetNumberField(TEXT("course_step"), Lesson.CourseStep);
    }
    if (bOnline && (Lesson.IsEmergency() || !Lesson.CourseRunId.IsEmpty()))
        Result->SetNumberField(TEXT("practice_context_version"), 1);

    // итог упражнения и измеренные показатели
    Result->SetStringField(TEXT("lesson"), Lesson.Title());
    Result->SetStringField(TEXT("finished_utc"), FDateTime::UtcNow().ToIso8601());
    Result->SetBoolField(TEXT("completed"), true);
    Result->SetNumberField(TEXT("grade"), Lesson.Grade());
    Result->SetNumberField(TEXT("penalty"), Lesson.Penalty);
    Result->SetNumberField(TEXT("duration_s"), Lesson.Time);
    Result->SetNumberField(TEXT("reverse_engagements"), Lesson.ReverseEngagements);
    Result->SetNumberField(TEXT("reverse_distance_m"), Lesson.ReverseDistance);
    Result->SetNumberField(TEXT("route_progress"), Lesson.RouteIndex);
    if (Lesson.Zone == 10 || Lesson.Zone == 11)
    {
        Result->SetBoolField(TEXT("waited_before_line"), Lesson.RoadWaited);
        Result->SetBoolField(TEXT("passed_conflict"), Lesson.RoadPassed);
    }
    Result->SetNumberField(TEXT("max_rollback_cm"), Lesson.MaxRollbackCm);
    if (Lesson.Zone == 4)
        Result->SetNumberField(TEXT("stop_line_gap_cm"), Lesson.HillAcceptedGapCm);
    Result->SetNumberField(TEXT("max_bump_speed_kmh"), Lesson.MaxBumpSpeed);
    Result->SetNumberField(TEXT("cones_touched"), Lesson.TouchedCones.Num());
    if (Lesson.IsEmergency())
        AddEmergencyResultFields(*Result, Lesson, Vehicle.MassKg);

    // нарушения с отметками времени
    TArray<TSharedPtr<FJsonValue>> Errors;
    for (const auto& Error : Lesson.Errors)
    {
        const auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("code"), Error.Code.ToString());
        Item->SetStringField(TEXT("message"), Error.Message);
        Item->SetStringField(TEXT("reference"), Error.Reference);
        Item->SetStringField(TEXT("measurement"), Error.Measurement);
        Item->SetNumberField(TEXT("points"), Error.Points);
        Item->SetNumberField(TEXT("time_s"), Error.Time);
        Errors.Add(MakeShared<FJsonValueObject>(Item));
    }
    Result->SetArrayField(TEXT("errors"), Errors);
    return Result;
}

// сохранение или чтение уже записанного результата
TSharedPtr<FJsonObject> StoreLessonResult(const FString& Dir, const FString& AttemptId, const FString& StudentId,
                                         const TSharedRef<FJsonObject>& Result, bool bOnline)
{
    auto& Files = IFileManager::Get();
    Files.MakeDirectory(*Dir, true);
    const FString Path = Dir / (AttemptId + TEXT(".json"));
    if (bOnline && Files.FileExists(*Path))
    {
        // при повторной отправке читаем проверенную попытку с диска
        FString Previous, RecordOwner, RecordedAttemptId;
        TSharedPtr<FJsonObject> Existing;
        bool Completed = false;
        if (!FFileHelper::LoadFileToString(Previous, *Path) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Previous), Existing) || !Existing.IsValid() ||
            !Existing->TryGetStringField(TEXT("student_id"), RecordOwner) || RecordOwner != StudentId ||
            !Existing->TryGetStringField(TEXT("attempt_id"), RecordedAttemptId) || RecordedAttemptId != AttemptId ||
            !Existing->TryGetBoolField(TEXT("completed"), Completed))
            return nullptr;
        if (Completed)
            return Existing;
    }

    FString Json;
    const auto Writer = TJsonWriterFactory<>::Create(&Json);
    FJsonSerializer::Serialize(Result, Writer);
    const FString Temp = Path + TEXT(".tmp");
    if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
        !Files.Move(*Path, *Temp, true, true))
        return nullptr;
    return Result;
}
}

void ASchoolVehiclePawn::SaveLessonResult()
{
    if (!Lesson.IsFinished() || Lesson.Saved || Lesson.AttemptId.IsEmpty())
        return;

    const bool bOnline = OnlineMode();
    const FLessonResultVehicle Vehicle{DriveModeName(), bABSEnabled, bESCEnabled, bTCSEnabled, bSpeedSteeringAssist,
                                       MassKg};
    const auto Result = BuildLessonResult(Lesson, Student.Id, Vehicle, bOnline);
    const FString Dir =
        EmergencyDriveZone ? FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/EmergencyDriveResults")
        : RouteDriveZone   ? FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/RouteDriveResults")
                           : StudentStorageRoot() / TEXT("LessonResults");

    const auto Stored = StoreLessonResult(Dir, Lesson.AttemptId, Student.Id, Result, bOnline);
    Lesson.Saved = Stored.IsValid();

    if (bOnline && Lesson.Saved)
    {
        auto* Server = Network();
        Lesson.Saved = Server && Server->QueuePractice(Stored.ToSharedRef());
        if (!Lesson.Saved)
            UE_LOG(LogTemp, Error, TEXT("SCHOOL_ONLINE_QUEUE_WRITE_FAILED"));
    }
}
