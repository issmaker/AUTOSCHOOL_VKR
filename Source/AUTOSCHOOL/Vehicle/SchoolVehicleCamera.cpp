// камера следует за кузовом после того, как физика обновила его положение

#include "Vehicle/SchoolVehiclePawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#endif

void ASchoolVehiclePawn::ConfigureCameraArm()
{
    SpringArm->PrimaryComponentTick.TickGroup = TG_PostPhysics;
    SpringArm->PrimaryComponentTick.EndTickGroup = TG_PostPhysics;
    SpringArm->bUsePawnControlRotation = true;
    SpringArm->bInheritPitch = true;
    SpringArm->bInheritYaw = true;
    SpringArm->bInheritRoll = true;
    SpringArm->bEnableCameraLag = false;
    SpringArm->bEnableCameraRotationLag = false;
    SpringArm->bDoCollisionTest = true;
    SpringArm->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    UpdateCameraFraming();
}

FRotator ASchoolVehiclePawn::GetViewRotation() const
{
    // направление кузова задаёт поворот камеры, горизонт сохраняется на уклоне
    const double Heading = GetActorForwardVector().Rotation().Yaw;
    return FRotator(CameraMode == 0 ? CameraPitch : -80.f, Heading + CameraYaw, 0.f).GetNormalized();
}

void ASchoolVehiclePawn::UpdateCameraFraming()
{
    const bool bChase = CameraMode == 0;
    SpringArm->TargetArmLength = bChase ? CameraDistance : FMath::Max(850.f, CameraDistance);
    // эта высота считается по вертикали мира и не смещает камеру вбок при крене
    SpringArm->TargetOffset = FVector(0, 0, bChase ? 78.f : 40.f);
}

void ASchoolVehiclePawn::ResetView()
{
    CameraYaw = 0;
    CameraPitch = -13;
    CameraDistance = DefaultCameraDistance;
    UpdateCameraFraming();
}

void ASchoolVehiclePawn::UpdateCamera(APlayerController* PC, float LookX, float LookY, float Dt)
{
    if (!bNativeSonyConnected)
    {
        // родной драйвер sony уже убрал дрейф стика
        auto Stick = [](float Value)
        {
            constexpr float DeadZone = .12f;
            return FMath::Sign(Value) * FMath::Max(0.f, FMath::Abs(Value) - DeadZone) / (1.f - DeadZone);
        };
        LookX = Stick(LookX);
        LookY = Stick(LookY);
    }
    float MX = 0, MY = 0;
    PC->GetInputMouseDelta(MX, MY);
    CameraYaw = FMath::UnwindDegrees(CameraYaw + MX * .20f + LookX * 110.f * Dt);
    CameraPitch = FMath::Clamp(CameraPitch + MY * .15f - LookY * 75.f * Dt, -80.f, 4.f);
    if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
        CameraDistance = FMath::Max(FMath::Min(325.f, DefaultCameraDistance), CameraDistance - 70.f);
    if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
        CameraDistance = FMath::Min(FMath::Max(1250.f, DefaultCameraDistance), CameraDistance + 70.f);
    UpdateCameraFraming();
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
void ASchoolVehiclePawn::RunChaseCameraTest()
{
    // проверяем фактическую камеру и сокет пружинной штанги в свободном пространстве
    FString Report;
    int32 Failed = 0;
    const FVector Origin(0, 0, 100000.f);
    auto CheckPose = [&](const TCHAR* Name, FVector Position, FRotator Rotation, float SpeedCmS,
                         float ExpectedYaw, float ExpectedPitch, float Distance, float Height)
    {
        SetActorLocationAndRotation(Position, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
        Chassis->SetPhysicsLinearVelocity(GetActorForwardVector() * SpeedCmS);
        SpringArm->TickComponent(1.f / 60.f, LEVELTICK_All, &SpringArm->PrimaryComponentTick);
        const FRotator ExpectedRotation(ExpectedPitch, ExpectedYaw, 0);
        const FVector Expected = Position + FVector(0, 0, Height) - ExpectedRotation.Vector() * Distance;
        const double Error = FVector::Dist(Expected, Camera->GetComponentLocation());
        const bool bPassed = Error < .1 && Camera->GetComponentRotation().Equals(ExpectedRotation, .01);
        Failed += !bPassed;
        Report += FString::Printf(TEXT("%s %s position_error_cm=%.4f\n"), bPassed ? TEXT("PASS") : TEXT("FAIL"), Name, Error);
    };
    ResetView();
    CheckPose(TEXT("parked"), Origin, FRotator::ZeroRotator, 0, 0, -13, DefaultCameraDistance, 78);
    CheckPose(TEXT("forward 100 km/h"), Origin + FVector(46, 0, 0), FRotator(3, 0, 1),
              2778, 0, -13, DefaultCameraDistance, 78);
    CheckPose(TEXT("reverse"), Origin - FVector(400, 0, 0), FRotator(-3, 15, -2),
              -600, 15, -13, DefaultCameraDistance, 78);
    CameraYaw = 135;
    CameraPitch = -25;
    CheckPose(TEXT("banked orbit across 180 degrees"), Origin, FRotator(12, 95, 14),
              1300, -130, -25, DefaultCameraDistance, 78);
    CameraDistance = 650;
    UpdateCameraFraming();
    CheckPose(TEXT("manual zoom"), Origin, FRotator(0, -29, 0), 0, 106, -25, 650, 78);
    ResetView();
    CheckPose(TEXT("reset"), Origin, FRotator(0, -29, 0), 0, -29, -13, DefaultCameraDistance, 78);
    CameraMode = 1;
    ResetView();
    CheckPose(TEXT("overhead"), Origin, FRotator(11, 45, 16), 0, 45, -80,
              FMath::Max(850.f, DefaultCameraDistance), 40);
    Report += FString::Printf(TEXT("checks=7 failed=%d\n"), Failed);
    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/M5F90");
    IFileManager::Get().MakeDirectory(*Dir, true);
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("ChaseCameraTest.txt")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_CHASE_CAMERA %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
#endif
