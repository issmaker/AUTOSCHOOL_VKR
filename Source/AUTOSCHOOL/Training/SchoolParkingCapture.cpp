// сохраняем положение машины для настройки парковочной метки

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

void ASchoolVehiclePawn::CaptureParkingPose()
{
    const UWorld* World = GetWorld();
    if (!World || !Chassis || WheelMountsCm.Num() != 4 || !CourseRules || !bHasDrivingSession ||
        NeedsMenuControlHold() || !Lesson.IsParking() || Lesson.IsFinished() || Lesson.AttemptId.IsEmpty())
        return;

    const auto* Area = CourseRules->FindParking(Lesson.Zone, Lesson.Variant);
    if (!Area)
        return;

    const auto Sample = MakeLessonSample();
    const auto Setup = Area->ResolveApproach(Sample.ParkingRadiusCm);
    const FTransform ChassisPose = Chassis->GetComponentTransform();
    const FRotator Rotation = ChassisPose.Rotator();
    const FVector Velocity = Chassis->GetPhysicsLinearVelocity();
    const FVector Rear = (Sample.Wheels[2] + Sample.Wheels[3]) * .5;
    const FVector Front = (Sample.Wheels[0] + Sample.Wheels[1]) * .5;

    const auto VectorJson = [](const FVector& Position)
    {
        const auto Object = MakeShared<FJsonObject>();
        Object->SetNumberField(TEXT("x"), Position.X);
        Object->SetNumberField(TEXT("y"), Position.Y);
        Object->SetNumberField(TEXT("z"), Position.Z);
        return Object;
    };

    const auto Capture = MakeShared<FJsonObject>();
    Capture->SetNumberField(TEXT("schema_version"), 1);
    Capture->SetStringField(TEXT("captured_utc"), FDateTime::UtcNow().ToIso8601());
    Capture->SetStringField(TEXT("map"), World->GetMapName());
    Capture->SetNumberField(TEXT("zone"), Lesson.Zone);
    Capture->SetNumberField(TEXT("variant"), Lesson.Variant);
    Capture->SetStringField(TEXT("attempt_id"), Lesson.AttemptId);
    Capture->SetBoolField(TEXT("practice"), Lesson.bPractice);
    Capture->SetStringField(TEXT("phase"), Lesson.PhaseName());
    Capture->SetNumberField(TEXT("gear"), Gear);
    Capture->SetObjectField(TEXT("body_location_cm"), VectorJson(ChassisPose.GetLocation()));
    Capture->SetObjectField(TEXT("rear_axle_location_cm"), VectorJson(Rear));
    Capture->SetObjectField(TEXT("front_axle_location_cm"), VectorJson(Front));
    Capture->SetObjectField(TEXT("velocity_cm_s"), VectorJson(Velocity));
    Capture->SetNumberField(TEXT("body_yaw_deg"), Rotation.Yaw);
    Capture->SetNumberField(TEXT("body_pitch_deg"), Rotation.Pitch);
    Capture->SetNumberField(TEXT("body_roll_deg"), Rotation.Roll);
    Capture->SetNumberField(TEXT("speed_kmh"), Velocity.Size() * .036);
    Capture->SetNumberField(TEXT("steering"), Steering);
    Capture->SetNumberField(TEXT("wheelbase_cm"), WheelbaseM * 100.f);
    Capture->SetNumberField(TEXT("track_cm"), TrackM * 100.f);

    const auto Geometry = MakeShared<FJsonObject>();
    Geometry->SetObjectField(TEXT("bay_center_cm"), VectorJson(Area->Center));
    Geometry->SetNumberField(TEXT("bay_half_size_x_cm"), Area->HalfSize.X);
    Geometry->SetNumberField(TEXT("bay_half_size_y_cm"), Area->HalfSize.Y);
    Geometry->SetNumberField(TEXT("entrance_side"), Area->EntranceSide);
    Geometry->SetNumberField(TEXT("final_yaw_deg"), Area->FinalYaw);
    Geometry->SetObjectField(TEXT("map_approach_body_cm"), VectorJson(Area->Approach));
    Geometry->SetNumberField(TEXT("map_approach_yaw_deg"), Area->ApproachYaw);
    Geometry->SetObjectField(TEXT("guide_start_rear_axle_cm"), VectorJson(Setup.RearAxle));
    Geometry->SetObjectField(TEXT("guide_turn_rear_axle_cm"), VectorJson(Setup.TurnRearAxle));
    Geometry->SetNumberField(TEXT("guide_start_yaw_deg"), Setup.Yaw);
    Geometry->SetNumberField(TEXT("guide_straight_reverse_cm"), Setup.StraightReverseCm);
    Geometry->SetNumberField(TEXT("parking_radius_cm"), Sample.ParkingRadiusCm);
    Capture->SetObjectField(TEXT("geometry"), Geometry);

    FString Line;
    const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
    const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Parking"));
    const FString File = Dir / TEXT("ParkingPoses.jsonl");
    bParkingCaptureWritten = false;
    if (FJsonSerializer::Serialize(Capture, Writer) && IFileManager::Get().MakeDirectory(*Dir, true))
    {
        Line.AppendChar(TEXT('\n'));
        bParkingCaptureWritten = FFileHelper::SaveStringToFile(
            Line, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
    }

    ParkingCaptureAttemptId = Lesson.AttemptId;
    ParkingCaptureNoticeUntil = FPlatformTime::Seconds() + 2.5;
    if (!bParkingCaptureWritten)
        UE_LOG(LogTemp, Warning, TEXT("SCHOOL_PARKING_POSE_WRITE_FAILED %s"), *File);
}
