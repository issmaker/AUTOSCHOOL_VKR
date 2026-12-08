// параметры и состояние автомобиля

#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "Vehicle/SchoolFeedback.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"
#include "Vehicle/Physics/SchoolSafety.h"
#include "Vehicle/SchoolAudioModel.h"
#include "Training/SchoolLesson.h"
#include "Training/SchoolLessonHints.h"
#include "Training/SchoolTheory.h"
#include "Online/SchoolStudentProfile.h"
#include "SchoolVehiclePawn.generated.h"

class APlayerController;
class USchoolNetworkSubsystem;
class SWidget;
struct FSchoolSonyFrame;
struct FSchoolTireContact;
class UBoxComponent;
class UMaterialInterface;
class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UMaterialInstanceDynamic;
class UAudioComponent;
class USoundWave;

// привод и состояние колеса
UENUM(BlueprintType)
enum class ESchoolDriveMode : uint8
{
    FWD,
    RWD,
    AWD
};

// данные одного колеса
USTRUCT(BlueprintType)

struct FSchoolWheelState
{
    GENERATED_BODY()
    // контакт и силы колеса
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) bool bGrounded = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float CompressionCm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float LoadN = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float LongitudinalN = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float LateralN = 0;
    // вращение и сцепление
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float AngularSpeedRadS = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float Slip = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float SurfaceMu = 0.95f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) bool bWet = false;
    // состояние помощников
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) bool bABSActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ABSPressure = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ESCBrakeNm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float TCSBrakeNm = 0;
    // угол увода и скорости контакта
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float SlipAngleDeg = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ContactLongMS = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ContactSideMS = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ContactSlipMS = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float GripUsage = 0;
    // блокировка пробуксовка и моменты
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) bool bWheelLocked = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) bool bWheelSpin = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float DriveTorqueNm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float AppliedBrakeNm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ParkingTorqueNm = 0;
};

UCLASS(Blueprintable)

class AUTOSCHOOL_API ASchoolVehiclePawn : public APawn
{
    GENERATED_BODY()
  public:
    ASchoolVehiclePawn();
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void PawnClientRestart() override;
    virtual FRotator GetViewRotation() const override;

    // физическое тело и визуальные компоненты
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TObjectPtr<UBoxComponent> Chassis;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TArray<TObjectPtr<UStaticMeshComponent>> WheelVisuals;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TArray<TObjectPtr<UStaticMeshComponent>> Lamps;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TObjectPtr<USpringArmComponent> SpringArm;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Components")
    TObjectPtr<UCameraComponent> Camera;

    // масса и положение центра тяжести
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Chassis",
              meta = (ClampMin = "500", ClampMax = "3000"))
    float MassKg = 1250;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Chassis")
    FVector CenterOfMassOffsetCm = FVector(10.f, 0, -8);

    // высота и жёсткость подвески
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Suspension", meta = (ClampMin = "1000"))
    float SpringStiffnessNm = 26000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Suspension", meta = (ClampMin = "0"))
    float DampingNsM = 3000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Suspension", meta = (ClampMin = "10"))
    float RestLengthCm = 31.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Suspension", meta = (ClampMin = "0"))
    float BumpTravelCm = 24;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Suspension", meta = (ClampMin = "0"))
    float DroopTravelCm = 10;

    // параметры колес
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "10"))
    float WheelRadiusCm = 32;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "0.1"))
    float WheelInertiaKgM2 = 1.15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "0.1"))
    float GripMu = 0.95f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "0"))
    float LongitudinalStiffnessN = 9000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "0"))
    float LateralStiffnessN = 5400;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels") TArray<FVector> WheelMountsCm;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Wheels", meta = (ClampMin = "1000"))
    float DriveLongitudinalStiffnessN = 22000.f;

    // качение и сопротивление воздуха
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|RoadLoad", meta = (ClampMin = "0"))
    float RollingResistanceCoefficient = 0.013f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|RoadLoad", meta = (ClampMin = "0"))
    float DragAreaM2 = 0.72f;

    // параметры рулевого управления
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Steering",
              meta = (ClampMin = "0", ClampMax = "55"))
    float MaxSteeringDeg = 34;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Steering") float WheelbaseM = SchoolCarGeometry::WheelbaseCm * .01f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Steering") float TrackM = SchoolCarGeometry::HalfTrackCm * .02f;

    // настройки двигателя
    static constexpr float DefaultPeakTorqueNm = 229.78f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Engine") float PeakTorqueNm = DefaultPeakTorqueNm;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Engine") float IdleRPM = 850;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Engine") float RedlineRPM = 6300;

    // передаточные числа и потери коробки
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission")
    TArray<float> ForwardRatios;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission") float ReverseRatio = 3.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission") float FinalDrive = 3.944f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission")
    float TransmissionEfficiency = 0.88f;

    // тип привода и распределение тяги
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Drivetrain")
    ESchoolDriveMode DriveMode = ESchoolDriveMode::RWD;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Drivetrain",
              meta = (ClampMin = "0", ClampMax = "1"))
    float AWDFrontShare = 0.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission")
    bool bAutomaticClutch = true;

    // тормозные моменты на колесо
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Brakes") float BrakeTorqueNm = 1200;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Brakes") float HandbrakeTorqueNm = 2400;

    // инерция двигателя и параметры сцепления
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Engine", meta = (ClampMin = "0.1"))
    float EngineInertiaKgM2 = 0.15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Engine") float StallRPM = 500.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission")
    float ClutchCapacityNm = 316.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Transmission")
    float ClutchCouplingNmPerRadS = 10.f;

    // текущее состояние двигателя
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Engine") bool bEngineRunning = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Engine") bool bRevLimiter = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Engine") float EngineTorqueNm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Transmission") float ClutchTorqueNm = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Transmission")
    float ClutchEngagement = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Transmission")
    float GearShiftRemaining = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Brakes") float ParkingBrakeAmount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Brakes")
    bool bParkingBrakeLatched = false;

    // электронные помощники
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bABSEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bESCEnabled = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bABSActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bESCActive = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bTCSEnabled = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") bool bTCSActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") int32 ESCWheel = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") float ESCBrakeNm = 0;
    // скорость рыскания в рад/с
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") float DesiredYawRate = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") float ActualYawRate = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Safety") float SideSlipDeg = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle|Wheels") float WetGripMu = 0.48f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Debug") bool bShowDebug = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Audio",
              meta = (ClampMin = "0", ClampMax = "1"))
    float VehicleAudioVolume = .60f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle|Audio") bool bVehicleAudioEnabled = true;

    // текущая скорость и положение органов управления
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") float SpeedKmh = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") float EngineRPM = 850;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") int32 Gear = 1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") float Throttle = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") float Brake = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry") float Steering = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Telemetry")
    TArray<FSchoolWheelState> WheelStates;

    // зажигание ремень и свет
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Electrics") bool bIgnition = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Electrics") bool bBeltFastened = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Electrics") bool bHeadlights = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Electrics") int32 TurnSignal = 0;

    // команды управления
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleParkingBrake();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleClutchAssist();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ShiftUp();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ShiftDown();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleIgnition();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleBelt();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleHeadlights();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleLeftSignal();
    UFUNCTION(BlueprintCallable, Category = "Vehicle|Controls") void ToggleRightSignal();

    void CycleDriveMode(); // старый тестовый метод без привязки к управлению

  protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vehicle|Input")
    bool bNativeSonyConnected = false;

  private:
    friend class ASchoolVehicleHUD;

    // учебный сценарий
    UPROPERTY() TObjectPtr<ASchoolCourseRules> CourseRules;
    FSchoolLesson Lesson;
    UPROPERTY() TObjectPtr<AActor> EmergencyObstacle;
    bool bObstacleWasHidden = false;
    int32 EmergencyDriveZone = 0;
    bool bEmergencyTestOff = false;
    float EmergencyDriveTime = 0.f;

    // теория и профиль курсанта
    FSchoolTheorySession Theory;
    FSchoolStudentProfile Student;
    bool bOnlineTopicPending = false;
    int32 SeenHistoryRevision = -1;
    TSharedPtr<SWidget> OnlineLoginWidget;

    // выбор в меню и текущий экран
    int32 SettingsSelection = 0, VehicleSettingsSelection = 0;
    ESchoolMenuPage MenuPage = ESchoolMenuPage::Main;
    int32 MainMenuSelection = 0, HistorySelection = 0, HistoryErrorPage = 0;
    bool bHasDrivingSession = false;
    TMap<int32, FString> PassedTheory;
    FString MenuNotice;

    // подсказки и состояние упражнения
    FSchoolHintInput HintInput;
    int32 LessonSignal = 0;
    float LessonSignalAge = 0, LessonSettleTime = 0, LastCollisionTime = -100;
    TMap<int32, float> LastSolidError;
    int32 ActiveJunction = -1, JunctionSignal = 0;
    float JunctionTurn = 0, JunctionSignalAge = 0;
    bool JunctionTurnCaptured = false;
    FVector JunctionEntry = FVector::ZeroVector;
    bool bLessonSelectorOpen = false;
    int32 SelectedLessonZone = 4, SelectedLessonVariant = 1;
    float PracticeDelay = 0.f;
    FString ParkingCaptureAttemptId;
    double ParkingCaptureNoticeUntil = 0.;
    bool bParkingCaptureWritten = false;

    // комплексный зачёт
    bool bFullCourse = false, bFullCourseFinished = false;
    int32 CourseIndex = 0, CourseGrade = 0, CoursePenalty = 0;
    FString CourseRunId;
    TArray<int32> CourseGrades;
    TArray<FString> CourseAttempts;
    double NextCourseAdvanceAt = 0;

    // светофоры и препятствия
    UPROPERTY() TObjectPtr<AActor> RoadHazard;
    FTransform RoadHazardOriginal;

    struct FSchoolSignalBinding
    {
        TWeakObjectPtr<UStaticMeshComponent> Component;
        TWeakObjectPtr<UMaterialInterface> Original;
        TWeakObjectPtr<UMaterialInstanceDynamic> Dynamic;
        int32 Slot = 0, Group = 0, Color = 0;
    };

    TArray<FSchoolSignalBinding> RoadSignals;
    int32 LastSignalState = -1;
    float SelectorNoticeTime = 0.f;
    int32 RouteDriveZone = 0;
    float RouteDriveTime = 0, RouteHillLaunchTime = 0;
    bool RouteHillReleased = false;
    // проверка столкновений для тестов
    UPROPERTY() TObjectPtr<ASchoolCourseRules> CollisionProbeRules;
    TWeakObjectPtr<UBoxComponent> CollisionProbeBox;
    FVector CollisionProbeDirection = FVector::ZeroVector;
    int32 CollisionProbeCase = 0;
    float CollisionProbeTime = 0, CollisionProbeMax = 0;
    bool bCollisionProbeHit = false;
    FString CollisionProbeReport;

    // звук и настройки обратной связи
    FSchoolAudioState AudioState;
    UPROPERTY() TArray<TObjectPtr<USoundWave>> AudioWaves;
    UPROPERTY() TArray<TObjectPtr<UAudioComponent>> VehicleAudioLoops;
    bool bVehicleAudioPlayback = false;
    TArray<TWeakObjectPtr<UAudioComponent>> VehicleOneShots;

    int32 AudioAssetCount = 0;
    uint32 AudioShiftVariant = 0, AudioBumpVariant = 0;
    bool bRumbleEnabled = true;
    bool bAdaptiveTriggersEnabled = true;
    // состояния регуляторов на колесах
    FSchoolABSChannel ABSChannels[4];
    float ESCTorqueScale = 1.f;
    float TCSTorqueScale = 1.f, TCSConfirm = 0, TCSBlend = 0;

    // суммарные силы и моменты
    FVector ModelForce = FVector::ZeroVector, ModelTorque = FVector::ZeroVector;
    // время вмешательства эск
    float ESCConfirm = 0, ESCRelease = 0;
    bool bESCIntervening = false;
    bool bLaunchShift = false;

    // удары и вибрация
    FSchoolFeedback Feedback;
    float PendingImpact = 0;
    float HapticTestTime = 0;
    double LastHapticTime = 0;

    // сигналы геймпада и положение камеры
    float NativeGas = 0, NativeBrake = 0, NativeSteer = 0, NativeClutch = 0, NativeHandbrake = 0;
    static constexpr float ChaseDistanceCm = 510.f;
    float CameraYaw = 0, CameraPitch = -13, CameraDistance = ChaseDistanceCm;
    float DefaultCameraDistance = ChaseDistanceCm;
    int32 CameraMode = 0;
    uint8 PrevFace = 0, PrevShoulders = 0, PrevHat = 8;
    bool bNativeWasConnected = false;
    FTransform TestResetPose;

    // запуск двигателя с геймпада
    bool bStartGasLatch = false, bWaitPadPedals = false;

    // параметры проверок устойчивости
    int32 ParkingSampleCount = 0, ParkingTrueSlipFrames = 0, ParkingWetFrames = 0;
    float ParkingSkidSeconds = 0, ParkingPeakSkid = 0, ParkingPeakAngle = 0;
    bool bHandlingTest = false;
    int32 HandlingKind = 0, HandlingPhase = 0, HandlingWet = 0;
    float HandlingTime = 0, HandlingStartTime = 0, HandlingStartYaw = 0, HandlingStartRPM = 0,
          HandlingMinRPM = 0, HandlingPeakSlip = 0, HandlingMaxGrip = 0, HandlingRearLock = 0,
          HandlingPeakBeta = 0, HandlingPeakHeading = 0, HandlingPeakYaw = 0, HandlingESCSecs = 0,
          HandlingABSSecs = 0, HandlingNext = 0;
    FVector HandlingStart = FVector::ZeroVector;
    FString HandlingCsv;
    bool bSafetyTest = false;
    int32 SafetyTestKind = 0, SafetyPhase = 0, SafetyMaxWet = 0;
    int32 SafetyWheelCounts[4] = {0, 0, 0, 0};
    float SafetyTime = 0, SafetyStartTime = 0, SafetyNextSample = 0, SafetyABSSeconds = 0,
          SafetyESCSeconds = 0, SafetyLockWheelSeconds = 0, SafetyYawIntegral = 0, SafetyPeakYaw = 0;
    FVector SafetyStart = FVector::ZeroVector;
    FString SafetyCsv;
    // время низких оборотов двигателя
    float StallTime = 0;

    // действия клавиатуры и геймпада
    UPROPERTY() TObjectPtr<UInputMappingContext> InputMapping;
    UPROPERTY() TObjectPtr<UInputAction> GasAction;
    UPROPERTY() TObjectPtr<UInputAction> BrakeAction;
    UPROPERTY() TObjectPtr<UInputAction> SteerAction;
    UPROPERTY() TObjectPtr<UInputAction> ClutchAction;
    UPROPERTY() TObjectPtr<UInputAction> HandbrakeAction;
    UPROPERTY() TObjectPtr<UInputAction> UpAction;
    UPROPERTY() TObjectPtr<UInputAction> DownAction;
    UPROPERTY() TObjectPtr<UInputAction> IgnitionAction;
    UPROPERTY() TObjectPtr<UInputAction> BeltAction;
    UPROPERTY() TObjectPtr<UInputAction> HeadlightsAction;
    UPROPERTY() TObjectPtr<UInputAction> LeftAction;
    UPROPERTY() TObjectPtr<UInputAction> RightAction;

    // материалы фонарей и состояние света
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LampMaterials;
    bool bHighBeam = false;
    float PadLightHold = 0.f;
    int32 LastLampState = INDEX_NONE;
    TArray<float> WheelSpin;
    float GasTarget = 0, BrakeTarget = 0, SteeringTarget = 0, Clutch = 0, Handbrake = 0, BlinkTime = 0;
    bool bKeyboardGasPressed = false, bKeyboardBrakePressed = false;

    // состояние автоматических проверок движения
    bool bSelfTest = false, bSelfStaticSample = false, bSelfDriveSample = false, bSelfFinished = false;
    float SelfTime = 0, SelfNextSample = 0, SelfRestLoad = 0, SelfRestSpeed = 0, SelfRestZ = 0,
          SelfDriveSpeed = 0, SelfDriveX = 0, SelfStartX = 0;
    int32 SelfRestContacts = 0;
    FString SelfCsv;
    bool bMechanicsTest = false, bTestNeutral = false, bTestShiftBlocked = false, bTestShiftAllowed = false,
         bTestStall = false, bTestRestart = false;
    float MechanicsTime = 0, TestNeutralRPM = 0, TestStallRPM = 0;
    int32 MechanicsPhase = 0;
    FVector MechanicsStart = FVector::ZeroVector, MechanicsSlopeStart = FVector::ZeroVector;
    bool bAccelTest = false;
    float AccelTime = 0, AccelNextSample = 0, Time60 = -1, Time80 = -1;
    int32 AccelShifts = 0;
    float LastAccelShift = -100.f, FilteredShaftOmega = 0;
    FVector AccelStart = FVector::ZeroVector;
    FString AccelCsv;
    bool bSpeedSteeringAssist = true;

    // настройка машины и ввод
    void ApplyLevelProfile();
    void ResetCar(const FTransform& Pose);
    void MakeInput();
    void UpdateTestControls(float Dt);
    void GasInput(const FInputActionValue& Value);
    void BrakeInput(const FInputActionValue& Value);
    void SteeringInput(const FInputActionValue& Value);
    void ClutchInput(const FInputActionValue& Value);
    void HandbrakeInput(const FInputActionValue& Value);
    void SampleKeyboardBrake(bool bPressed);
    void UpdatePedalInputs(float Step);
    void RoutePadPedals(float LeftTrigger, bool bCross);
    void HandlePadL3(float Gas);
    bool NeedsMenuControlHold() const;
    void ApplyMenuControlHold(bool bHold, bool bKeyboardBrake = false);

    // подвеска колёса и силы
    void ResetVehicleDynamics();
    void EvaluateVehicle(float Step, bool bVisualize);
    void AccumulateForceAt(const FVector& Force, const FVector& Point);
    void AccumulateForce(const FVector& Force);
    void UpdateWheelSurface(int32 Index, const FHitResult& Hit, bool bHit);
    bool TraceSuspension(int32 I, const FTransform& T, const FVector& Up, const FCollisionQueryParams& Params,
                         FHitResult& Hit, FVector& Mount, FVector& End, float& Length);
    void ApplySuspension(int32 I, const FVector& V, const FVector& Up, const FVector& Mount);
    FVector SolveTire(int32 I, const FSchoolTireContact& Contact, float R, float TransferNm, float Step,
                      FSchoolWheelState& W, FSchoolABSChannel& Channel) const;
    void ApplyRoadResistance();
    float WheelSteeringDeg(int32 Index) const;
    float SteeringReferenceDeg() const;
    float SteeringLimitDeg() const;

    // двигатель коробка передач и привод
    float UpdatePowertrain(float Step);
    float FullLoadTorque(float RPM) const;
    float GearRatio() const;
    void RequestGear(int32 Requested);
    float UpdateClutch(float Dt, float Ratio);
    float WheelDriveShare(int32 I) const;
    float DrivenWheelOmega() const;
    const TCHAR* DriveModeName() const;

    // торможение и электронные помощники
    void UpdateBrakes(float Dt);
    float GetHoldingForce(int32 I, float LongV, const FVector& Forward, float Braking, float R, float Step,
                          float ExistingFx) const;
    float GetWheelBrakeTorque(int32 I) const;
    void UpdateTraction(float Dt);
    void UpdateStability(float Dt);

    // камера свет звук и вибрация
    void ConfigureCameraArm();
    void UpdateCameraFraming();
    void ResetView();
    void UpdateCamera(APlayerController* PC, float LookX, float LookY, float Dt);
    void InitM5Lights();
    void UpdateLamps(float Dt);
    void ToggleHighBeam();
    void UpdatePadLightButton(bool bPressed, float Dt);
    bool IsVehicleAudioMuted() const
    {
        return bLessonSelectorOpen || Theory.bOpen;
    }
    void InitVehicleAudio();
    void UpdateVehicleAudio(float Dt);
    void StopVehicleAudio();
    UFUNCTION()
    void OnChassisImpact(UPrimitiveComponent* HitComp, AActor* Other, UPrimitiveComponent* OtherComp,
                         FVector Impulse, const FHitResult& Hit);
    void UpdateHaptics(float Dt);

    // учебные упражнения и зачёт
    void InitTrainingCourse();
    bool SelectTrainingZone(int32 Zone, int32 Variant = 1, bool bPractice = false, bool bSystemsOff = false);
    void RestartTrainingAttempt();
    FSchoolLessonSample MakeLessonSample() const;
    void CaptureParkingPose();
    void UpdateTrainingLesson(float Dt);
    void CheckRoadRules(const FSchoolLessonSample& S);
    void SaveLessonResult();
    bool BeginFullCourse();
    bool RecordFullCourseStep();
    void AdvanceFullCourse();
    void InitRoadVisuals();
    void UpdateRoadVisuals();
    void ResetRoadVisuals();
    void InitEmergencyVisuals();
    void UpdateEmergencyVisuals();
    void ResetEmergencyVisuals();
    void ApplyEmergencyKick();

    // меню настройки курсанта и теория
    void OpenMainMenu();
    bool ActivateMainMenuItem();
    bool HandleLessonSelector(APlayerController* PC, const FSchoolSonyFrame& Pad, float Dt);
    void UpdateHintDevice(APlayerController* PC, const FSchoolSonyFrame& Pad);
    FString StudentStorageRoot() const;
    void RefreshStudent();
    bool VehicleSettingsLocked() const;
    FSchoolVehiclePreferences CurrentVehicleSettings() const;
    void ApplyStudentVehicleSettings(bool Graded);
    bool ChangeVehicleSetting(int32 Row, int32 Direction);
    bool ApplyVehiclePaint(int32 PaintIndex);
    void LoadTheoryProgress();
    bool SaveTheoryResult();
    bool RequestLessonStart(int32 Zone, int32 Variant);
    void ConfirmTheory();

    // вход и работа с сервером
    USchoolNetworkSubsystem* Network() const;
    bool OnlineMode() const;
    void OpenOnlineLogin();
    void CloseOnlineLogin();
    void OnlineLoginAccepted();
    void OnlineLogout();
    bool OpenOnlineTopic(int32 Zone, int32 Variant);
    bool SubmitOnlineTheory();
    FString OnlineStatus() const;

    // автоматические проверки
    void RunEmergencyUnits();
    void CheckEmergencyMap();
    void UpdateEmergencyDriveTest(float Dt);
    void RunTheoryUpgradeTest();
    void RunOnlineProbe();
    void RunVehicleSettingsTest();
    void RunStudentIntegrationTest();
    void RunTheoryIntegrationTest();
    void RunCourseContextUnits();
    void RunCourseRecoveryUnits();
    void RunBrakeTransitionTest();
    void UpdateRouteDriveTest(float Dt);
    void RunLessonUnitTests();
    void CheckLessonMap();
    void CheckCollisionLayout();
    void UpdateCollisionDriveProbe(float Dt);
    void RunAudioUnitTests();
    void CheckAutodromContacts();
    void RunChaseCameraTest();
    void RunInputRoutingTest();
    void RunStage05Tests();
    void RunSafetyUnitTests();
    void RunTireFeedbackTests();
    void UpdateParkingFeedbackTest(float Dt);
    void UpdateSafetyTest(float Dt);
    void UpdateHandlingTest(float Dt);
    void UpdateSelfTest(float Dt);
    void UpdateMechanicsTest(float Dt);
    void UpdateAccelerationTest(float Dt);
    void RunM5LightsTest();
};
