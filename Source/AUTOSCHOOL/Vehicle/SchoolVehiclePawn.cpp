// создание и запуск автомобиля

#include "Vehicle/SchoolVehiclePawn.h"
#include "SchoolDevelopment.h"
#include "Effects/SchoolEffectsComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/Engine.h"

namespace
{
const TCHAR* LampNames[] = {
    TEXT("SM_Lamp_Head_L"),          TEXT("SM_Lamp_Head_R"),          TEXT("SM_Lamp_Tail_L"),
    TEXT("SM_Lamp_Tail_R"),          TEXT("SM_Lamp_CenterBrake"),     TEXT("SM_Lamp_IndicatorFront_L"),
    TEXT("SM_Lamp_IndicatorRear_L"), TEXT("SM_Lamp_IndicatorSide_L"), TEXT("SM_Lamp_IndicatorFront_R"),
    TEXT("SM_Lamp_IndicatorRear_R"), TEXT("SM_Lamp_IndicatorSide_R"), TEXT("SM_Lamp_Reverse_L"),
    TEXT("SM_Lamp_Reverse_R")};

UStaticMesh* FindM5Mesh(const TCHAR* Name)
{
    return LoadObject<UStaticMesh>(
        nullptr, *FString::Printf(TEXT("/Game/AUTOSCHOOL/Vehicle/Meshes/M5F90/%s.%s"), Name, Name));
}
}

ASchoolVehiclePawn::ASchoolVehiclePawn()
{
    // обновление машины перед шагом физики
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;

    // кузов и столкновения
    Chassis = CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));
    SetRootComponent(Chassis);
    Chassis->InitBoxExtent(SchoolCarGeometry::CollisionExtent());
    Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
    Chassis->BodyInstance.bUseCCD = true; // непрерывная проверка столкновений
    Chassis->SetSimulatePhysics(true);
    Chassis->SetLinearDamping(0.f);
    Chassis->SetAngularDamping(0.6f);

    // положение модели кузова
    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    Body->SetupAttachment(Chassis);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CreateDefaultSubobject<USchoolEffectsComponent>(TEXT("VehicleEffects"))->SetupAttachment(Body);
    using namespace SchoolCarGeometry;
    const float MountZ = WheelRadiusCm - TireRadiusCm;
    // чуть опускаем зад кузова вокруг передней оси
    constexpr float RearBodyDropCm = 1.f;
    const FVector FrontPivot(FrontAxleCm, 0.f, 0.f);
    const FRotator BodyTilt(FMath::RadiansToDegrees(FMath::Asin(RearBodyDropCm / WheelbaseCm)), 0.f, 0.f);
    Body->SetRelativeLocationAndRotation(FrontPivot - BodyTilt.RotateVector(FrontPivot), BodyTilt);

    // точки крепления колёс от передней оси к задней
    WheelMountsCm = {FVector(FrontAxleCm, -HalfTrackCm, MountZ), FVector(FrontAxleCm, HalfTrackCm, MountZ),
                     FVector(RearAxleCm, -HalfTrackCm, MountZ), FVector(RearAxleCm, HalfTrackCm, MountZ)};

    // передаточные числа коробки
    ForwardRatios = {3.636f, 1.952f, 1.357f, 0.941f, 0.784f};

    // положение колёс под весом машины
    const float StaticSagCm = MassKg * 9.81f * 100.f / (4.f * SpringStiffnessNm);
    const float LoadedLengthCm = RestLengthCm - StaticSagCm;
    const TCHAR* Suffix[] = {TEXT("FL"), TEXT("FR"), TEXT("RL"), TEXT("RR")};
    for (int32 I = 0; I < 4; ++I)
    {
        auto* W = CreateDefaultSubobject<UStaticMeshComponent>(
            FName(*FString::Printf(TEXT("Wheel_%s"), Suffix[I])));
        W->SetupAttachment(Chassis);
        W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        W->SetRelativeLocation(WheelMountsCm[I] - FVector(0, 0, LoadedLengthCm));
        WheelVisuals.Add(W);
    }

    // крепления старых фонарей для совместимости с картами
    for (const TCHAR* Name : LampNames)
    {
        auto* L = CreateDefaultSubobject<UStaticMeshComponent>(FName(Name));
        L->SetupAttachment(Chassis);
        L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Lamps.Add(L);
    }
    // камера за машиной
    SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraArm"));
    SpringArm->SetupAttachment(Chassis);
    ConfigureCameraArm();
    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);

    WheelStates.SetNum(4);
    WheelSpin.Init(0, 4);
}

void RunSchoolRouteTests();
void RunSchoolHintUnits();
void RunSchoolTheoryUnits();
void RunSchoolStudentUnits();
void RunSchoolOnlineUnits();

void ASchoolVehiclePawn::BeginPlay()
{
    Super::BeginPlay();
    // удаляем прожекторы сохранённые в старых шаблонах машины
    TInlineComponentArray<USpotLightComponent*> SpotLights(this);
    for (USpotLightComponent* SpotLight : SpotLights)
        SpotLight->DestroyComponent();

    // сохраняем длину штанги из blueprint для старта и сброса камеры
    DefaultCameraDistance = FMath::Max(0.f, SpringArm->TargetArmLength);
    CameraDistance = DefaultCameraDistance;
    ConfigureCameraArm();

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolChaseCameraTest")))
    {
        RunChaseCameraTest();
        return;
    }
#endif

    // параметры машины из профиля уровня
    ApplyLevelProfile();
    Chassis->SetMassOverrideInKg(NAME_None, FMath::Max(MassKg, 500.f), true);
    Chassis->SetCenterOfMass(CenterOfMassOffsetCm);
    Chassis->SetLinearDamping(0.f);

    // модели кузова и колёс
    Body->EmptyOverrideMaterials();
    Body->SetStaticMesh(FindM5Mesh(TEXT("SM_M5F90_Body")));
    UStaticMesh* LeftWheel = FindM5Mesh(TEXT("SM_M5F90_Wheel_L"));
    UStaticMesh* RightWheel = FindM5Mesh(TEXT("SM_M5F90_Wheel_R"));
    for (int32 I = 0; I < 4; ++I)
    {
        WheelVisuals[I]->EmptyOverrideMaterials();
        WheelVisuals[I]->SetStaticMesh(I % 2 ? RightWheel : LeftWheel);
    }

    // старые карты могут хранить прежние фонари в шаблоне машины
    for (auto& Lamp : Lamps)
        if (Lamp)
            Lamp->SetStaticMesh(nullptr);
    InitM5Lights();
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolM5LightsTest")))
    {
        RunM5LightsTest();
        return;
    }

    // режимы проверок движения автомобиля
    TestResetPose = GetActorTransform();
    bHandlingTest = FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolHandlingTest="), HandlingKind);
    if (bHandlingTest)
        bShowDebug = false;
    bSafetyTest = FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolSafetyTest="), SafetyTestKind);
    if (bSafetyTest)
        bShowDebug = false;
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolSafetyUnits")))
        RunSafetyUnitTests();
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTireFeedbackUnits")))
    {
        RunTireFeedbackTests();
        return;
    }
    bAccelTest = FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolAccelTest"));
    if (bAccelTest)
        bShowDebug = false;
    bMechanicsTest = FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolMechanicsTest"));
    if (bMechanicsTest)
        bShowDebug = false;
    bSelfTest = FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolVehicleSelfTest"));
    if (bSelfTest)
    {
        bShowDebug = false;
        SetActorLocation(GetActorLocation() + FVector(0, 600, 0), false, nullptr,
                         ETeleportType::TeleportPhysics);
        SelfStartX = GetActorLocation().X;
        SelfCsv = TEXT("time_s,speed_kmh,rpm,gas,brake,contacts,total_load_N,FL_N,FR_N,RL_N,RR_N\n");
    }

    // включаем реакцию на столкновения
    Chassis->WakeAllRigidBodies();
    Chassis->SetNotifyRigidBodyCollision(true);
    Chassis->OnComponentHit.AddDynamic(this, &ASchoolVehiclePawn::OnChassisImpact);
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolStage05Tests")))
        RunStage05Tests();
    else if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolInputRoutingTest")))
        RunInputRoutingTest();

    // привод и звук перед началом заезда
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolRWD")))
        DriveMode = ESchoolDriveMode::RWD;
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolAWD")))
        DriveMode = ESchoolDriveMode::AWD;
    InitVehicleAudio();

    // отдельные проверки игры
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolAudioUnits")))
    {
        RunAudioUnitTests();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolEmergencyUnits")))
    {
        RunEmergencyUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolLessonUnits")))
    {
        RunLessonUnitTests();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolStudentUnits")))
    {
        RunSchoolStudentUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolBrakeTransitionTest")))
    {
        RunBrakeTransitionTest();
        return;
    }
#if WITH_EDITOR
    if (FParse::Param(SchoolDevelopmentCommandLine(),TEXT("SchoolCourseRecoveryUnits")))
    {
        RunCourseRecoveryUnits();
        return;
    }
#endif
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolCourseContextUnits")))
    {
        RunCourseContextUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolOnlineProbe")))
    {
        RunOnlineProbe();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolOnlineUnits")))
    {
        RunSchoolOnlineUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryUnits")))
    {
        RunSchoolTheoryUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHintUnits")))
    {
        RunSchoolHintUnits();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolRouteUnits")))
    {
        RunSchoolRouteTests();
        return;
    }

    // подготовка учебных площадок
    FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolEmergencyDrive="), EmergencyDriveZone);
    bEmergencyTestOff = FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolEmergencyOff"));
    FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolRouteDrive="), RouteDriveZone);
    InitTrainingCourse();

    // проверки после запуска учебного режима
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryUpgradeTest")))
    {
        RunTheoryUpgradeTest();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolVehicleSettingsTest")))
    {
        RunVehicleSettingsTest();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolStudentIntegration")))
    {
        RunStudentIntegrationTest();
        return;
    }
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryIntegration")))
    {
        RunTheoryIntegrationTest();
        return;
    }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // предпросмотр меню и теории
    int32 MenuPreview = 0;
    if (bLessonSelectorOpen && FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShot")) &&
        FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolMenuPreview="), MenuPreview) && MenuPreview >= 1 &&
        MenuPreview <= 7)
        MenuPage = ESchoolMenuPage(MenuPreview);
    int32 Preview = 0;
    if (Theory.bOpen && FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShot")) &&
        FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryPreview="), Preview))
    {
        const auto* Module = FindSchoolTheory(Theory.Zone);
        if (Module)
        {
            for (int32 I = 0; I < Module->Pages.Num(); ++I)
                Theory.Confirm();
            if (Preview == 2)
            {
                Theory.Selected = (Module->Questions[0].Correct + 1) % Module->Questions[0].Choices.Num();
                Theory.Confirm();
            }
            else if (Preview == 3 && IsDriverAssistLesson(Theory.Zone) && !Theory.bServerMode)
            {
                for (const auto& Question : Module->Questions)
                {
                    Theory.Selected = Question.Correct;
                    Theory.Confirm();
                    Theory.Confirm();
                }
                Theory.bSaved = Theory.Passed();
                Theory.OpenDriverAssistBriefing();
            }
        }
    }
#endif
}
