// ввод с клавиатуры и геймпада

#include "Vehicle/SchoolVehiclePawn.h"
#include "UI/SchoolMainMenu.h"
#include "SchoolDevelopment.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Vehicle/SchoolSonyPad.h"
#include "EngineUtils.h"
#include "Engine/TargetPoint.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"

// создаём действия и назначаем клавиши
void ASchoolVehiclePawn::MakeInput()
{
    if (InputMapping)
        return;

    InputMapping = NewObject<UInputMappingContext>(this);
    auto Axis = [this](const TCHAR* Name)
    {
        UInputAction* A = NewObject<UInputAction>(this, FName(Name));
        A->ValueType = EInputActionValueType::Axis1D;
        return A;
    };
    auto Button = [this](const TCHAR* Name)
    {
        UInputAction* A = NewObject<UInputAction>(this, FName(Name));
        A->ValueType = EInputActionValueType::Boolean;
        return A;
    };

    GasAction = Axis(TEXT("Gas"));
    BrakeAction = Axis(TEXT("Brake"));
    SteerAction = Axis(TEXT("Steer"));
    ClutchAction = Axis(TEXT("Clutch"));
    HandbrakeAction = Axis(TEXT("Handbrake"));
    UpAction = Button(TEXT("ShiftUp"));
    DownAction = Button(TEXT("ShiftDown"));
    IgnitionAction = Button(TEXT("Ignition"));
    BeltAction = Button(TEXT("Belt"));
    HeadlightsAction = Button(TEXT("Lights"));
    LeftAction = Button(TEXT("LeftSignal"));
    RightAction = Button(TEXT("RightSignal"));

    auto Map = [this](UInputAction* A, FKey K) { InputMapping->MapKey(A, K); };
    Map(GasAction, EKeys::W);
    Map(BrakeAction, EKeys::S);
    Map(SteerAction, EKeys::D);
    auto& Neg = InputMapping->MapKey(SteerAction, EKeys::A);
    Neg.Modifiers.Add(NewObject<UInputModifierNegate>(InputMapping));
    Map(ClutchAction, EKeys::LeftShift);
    Map(HandbrakeAction, EKeys::SpaceBar);
    Map(UpAction, EKeys::E);
    Map(DownAction, EKeys::Q);
    Map(IgnitionAction, EKeys::I);
    Map(BeltAction, EKeys::B);
    Map(HeadlightsAction, EKeys::L);
    Map(LeftAction, EKeys::Z);
    Map(RightAction, EKeys::C);
}

void ASchoolVehiclePawn::PawnClientRestart()
{
    Super::PawnClientRestart();
    MakeInput();
    if (auto* PC = Cast<APlayerController>(Controller))
        if (auto* LP = PC->GetLocalPlayer())
            if (auto* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LP))
            {
                Sub->RemoveMappingContext(InputMapping);
                Sub->AddMappingContext(InputMapping, 0);
            }
}

void ASchoolVehiclePawn::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    MakeInput();
    auto* E = Cast<UEnhancedInputComponent>(Input);
    if (!E)
        return;
#define AXIS(A, F)                                                                                           \
    E->BindAction(A, ETriggerEvent::Triggered, this, &ASchoolVehiclePawn::F);                                \
    E->BindAction(A, ETriggerEvent::Completed, this, &ASchoolVehiclePawn::F);                                \
    E->BindAction(A, ETriggerEvent::Canceled, this, &ASchoolVehiclePawn::F)
    AXIS(GasAction, GasInput);
    AXIS(BrakeAction, BrakeInput);
    AXIS(SteerAction, SteeringInput);
    AXIS(ClutchAction, ClutchInput);
    AXIS(HandbrakeAction, HandbrakeInput);
#undef AXIS
#define BUTTON(A, F) E->BindAction(A, ETriggerEvent::Started, this, &ASchoolVehiclePawn::F)
    BUTTON(UpAction, ShiftUp);
    BUTTON(DownAction, ShiftDown);
    BUTTON(IgnitionAction, ToggleIgnition);
    BUTTON(BeltAction, ToggleBelt);
    BUTTON(HeadlightsAction, ToggleHeadlights);
    BUTTON(LeftAction, ToggleLeftSignal);
    BUTTON(RightAction, ToggleRightSignal);
#undef BUTTON
}

// приводим входные значения к диапазону педалей и руля
void ASchoolVehiclePawn::GasInput(const FInputActionValue& V)
{
    GasTarget = FMath::Clamp(V.Get<float>(), 0.f, 1.f);
    bKeyboardGasPressed = GasTarget > 0.f;
}

void ASchoolVehiclePawn::BrakeInput(const FInputActionValue& V)
{
    SampleKeyboardBrake(V.Get<float>() > 0.f);
}

void ASchoolVehiclePawn::SteeringInput(const FInputActionValue& V)
{
    SteeringTarget = FMath::Clamp(V.Get<float>(), -1.f, 1.f);
}

void ASchoolVehiclePawn::ClutchInput(const FInputActionValue& V)
{
    Clutch = FMath::Clamp(V.Get<float>(), 0.f, 1.f);
}

void ASchoolVehiclePawn::HandbrakeInput(const FInputActionValue& V)
{
    Handbrake = FMath::Clamp(V.Get<float>(), 0.f, 1.f);
}

// удержание машины при открытом меню
bool ASchoolVehiclePawn::NeedsMenuControlHold() const
{
    return bLessonSelectorOpen || Theory.bOpen ||
           (OnlineMode() && (OnlineLoginWidget.IsValid() || !Student.bServerAccount || bOnlineTopicPending));
}

void ASchoolVehiclePawn::SampleKeyboardBrake(bool bPressed)
{
    // считываем положение клавиши тормоза даже при пропуске события
    bKeyboardBrakePressed = bPressed;
    BrakeTarget = bPressed ? 1.f : 0.f;
}

void ASchoolVehiclePawn::UpdatePedalInputs(float Step)
{
    // клавиши набирают усилие плавнее а геймпад сохраняет прежний отклик
    constexpr float KeyboardGasRate = 1.75f;
    constexpr float KeyboardBrakeRate = 3.f;
    const float Gas = bKeyboardGasPressed ? FMath::Min(GasTarget, Throttle + KeyboardGasRate * Step) : GasTarget;
    const float ServiceBrake = bKeyboardBrakePressed ? FMath::Min(BrakeTarget, Brake + KeyboardBrakeRate * Step)
                                                    : BrakeTarget;

    Throttle = FMath::FInterpConstantTo(Throttle, bStartGasLatch ? 0.f : FMath::Max(Gas, NativeGas), Step, 3.5f);
    Brake = FMath::FInterpConstantTo(Brake, FMath::Max(ServiceBrake, NativeBrake), Step, 6.f);
}

void ASchoolVehiclePawn::ApplyMenuControlHold(bool bHold, bool bKeyboardBrake)
{
    // в меню сбрасываем педали и руль и сохраняем положение ручника
    GasTarget = SteeringTarget = Clutch = Handbrake = 0.f;
    bKeyboardGasPressed = false;
    NativeGas = NativeSteer = NativeBrake = NativeClutch = NativeHandbrake = 0.f;
    SampleKeyboardBrake(!bHold && bKeyboardBrake);
    if (bHold)
        BrakeTarget = 1.f;
}

void ASchoolVehiclePawn::UpdateTestControls(float Dt)
{
    NativeGas = NativeBrake = NativeSteer = NativeClutch = NativeHandbrake = 0;
    if (bSelfTest)
        return;
    auto* PC = Cast<APlayerController>(Controller);
    if (!PC || !PC->IsLocalController())
        return;

    // синхронизация результатов и вход в аккаунт
    if (OnlineMode())
    {
        if (auto* N = Network())
        {
            N->Pump();
            if (bFullCourse && bFullCourseFinished)
                N->GetCourseGrade(CourseRunId, CourseGrade, CoursePenalty);
            if (Student.bServerAccount)
            {
                LoadTheoryProgress();
                if (SeenHistoryRevision != N->HistoryRevision())
                {
                    SeenHistoryRevision = N->HistoryRevision();
                    RefreshStudent();
                    if (Theory.bOpen && Theory.bServerMode && Theory.Screen == ESchoolTheoryScreen::Result &&
                        Theory.ServerScore < 0 && !Theory.bSubmitting)
                    {
                        TSharedPtr<FJsonObject> Receipt;
                        if (N->ReadTheoryReceipt(Theory.AttemptId, Receipt))
                            SubmitOnlineTheory();
                    }
                }
            }
        }
        if (!Student.bServerAccount && !OnlineLoginWidget.IsValid())
            OpenOnlineLogin();
        if (OnlineLoginWidget.IsValid() || !Student.bServerAccount || bOnlineTopicPending)
        {
            ApplyMenuControlHold(true);
            return;
        }
        if (bLessonSelectorOpen && !Theory.bOpen && !bOnlineTopicPending &&
            PC->WasInputKeyJustPressed(EKeys::F8))
        {
            OnlineLogout();
            return;
        }
    }

    // чтение и проверка геймпада
    const bool bPadProbe = FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolPadProbe"));
    const auto Pad = FSchoolSonyPad::Poll();
    if (bPadProbe)
    {
        static const double ProbeStart = FPlatformTime::Seconds();
        if (Pad.bConnected || FPlatformTime::Seconds() - ProbeStart > 4.0)
        {
            const FString Report = FString::Printf(
                TEXT(
                    "{\n \"status\":\"%s\",\n \"native_connected\":%s,\n \"steer\":%.4f,\n \"look_x\":%.4f,\n \"look_y\":%.4f,\n \"gas\":%.4f,\n \"brake\":%.4f,\n \"hat\":%d\n}"),
                Pad.bConnected ? TEXT("PASS") : TEXT("FAIL"), Pad.bConnected ? TEXT("true") : TEXT("false"),
                Pad.Steer, Pad.LookX, Pad.LookY, Pad.Gas, Pad.Brake, int32(Pad.Hat));
            FFileHelper::SaveStringToFile(
                Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage02/PadProbe.json")));
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_PAD_PROBE %s"), *Report);
            FPlatformMisc::RequestExit(false);
        }
        return;
    }

    // ввод в активном окне и команды учебного меню
    if (!FSchoolSonyPad::IsForeground())
    {
        PadLightHold = 0.f;
        ApplyMenuControlHold(NeedsMenuControlHold());
        bNativeWasConnected = false;
        bNativeSonyConnected = false;
        return;
    }
    bNativeSonyConnected = Pad.bConnected;
    UpdateHintDevice(PC, Pad);
    if (HandleLessonSelector(PC, Pad, Dt))
    {
        PadLightHold = 0.f;
        return;
    }

    if (PC->WasInputKeyJustPressed(EKeys::Up))
        CaptureParkingPose();

    // тормоз на клавиатуре работает и при подключённом геймпаде
    SampleKeyboardBrake(PC->IsInputKeyDown(EKeys::S));

    // переход к следующему упражнению после остановки
    if (CourseRules && bFullCourse && !bFullCourseFinished && Lesson.IsFinished() && Lesson.Saved &&
        PracticeDelay >= 3.f && SpeedKmh < .7f)
    {
        AdvanceFullCourse();
        return;
    }

    if (CourseRules && !bFullCourse && Lesson.IsFinished() && Lesson.Saved && Lesson.WantsComparison() &&
        PracticeDelay >= 3.f && SpeedKmh < .7f)
    {
        SelectTrainingZone(Lesson.Zone, Lesson.Variant, true, true);
        return;
    }

    if (CourseRules && Lesson.IsFinished() && !Lesson.bPractice && Lesson.Saved && PracticeDelay >= 3.f &&
        SpeedKmh < .7f)
    {
        SelectTrainingZone(Lesson.Zone, Lesson.Variant, true);
        return;
    }

    // управление камерой
    const float LookX = Pad.bConnected ? Pad.LookX : PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
    const float LookY = Pad.bConnected ? Pad.LookY : -PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
    // сброс ракурса ниже имеет приоритет над движением мыши в том же кадре
    UpdateCamera(PC, LookX, LookY, GetWorld()->GetDeltaSeconds());

    // педали и кнопки геймпада
    if (Pad.bConnected)
    {
        NativeGas = Pad.Gas;
        NativeSteer = Pad.Steer;
        NativeHandbrake = (Pad.Face & 0x10) ? 1.f : 0.f;
        RoutePadPedals(Pad.Brake, (Pad.Face & 0x20) != 0);
        const uint8 FacePressed = Pad.PressedFace | (Pad.Face & ~PrevFace),
                    ShoulderPressed = Pad.PressedShoulders | (Pad.Shoulders & ~PrevShoulders);
        if (bNativeWasConnected)
        {
            if (ShoulderPressed & 2)
                ShiftUp();
            if (ShoulderPressed & 1)
                ShiftDown();
            if (FacePressed & 0x80)
            {
                UE_LOG(LogTemp, Display, TEXT("SCHOOL_PAD_TRIANGLE native"));
                ToggleClutchAssist();
                RoutePadPedals(Pad.Brake, (Pad.Face & 0x20) != 0);
            }
            if (FacePressed & 0x40)
                ToggleBelt();
            if (Pad.Hat != PrevHat)
            {
                if (Pad.Hat == 6)
                    ToggleLeftSignal();
                if (Pad.Hat == 2)
                    ToggleRightSignal();
                if (Pad.Hat == 4)
                    ToggleParkingBrake();
            }
            if (ShoulderPressed & 0x80)
                ResetView();
            if (ShoulderPressed & 0x40)
                HandlePadL3(Pad.Gas);
            if (ShoulderPressed & 0x20)
                RestartTrainingAttempt();
        }
        PrevFace = Pad.Face;
        PrevShoulders = Pad.Shoulders;
        PrevHat = Pad.Hat;
    }
    else
    {
        NativeGas = FMath::Clamp(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis), 0.f, 1.f);
        const float L2 = FMath::Clamp(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis), 0.f, 1.f);
        const bool Cross = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
        NativeSteer = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
        NativeHandbrake = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Left) ? 1.f : 0.f;
        RoutePadPedals(L2, Cross);
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder))
            ShiftUp();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder))
            ShiftDown();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right))
            ToggleBelt();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left))
            ToggleLeftSignal();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right))
            ToggleRightSignal();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down))
            ToggleParkingBrake();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_RightThumbstick))
            ResetView();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right))
            RestartTrainingAttempt();
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))
        {
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_PAD_TRIANGLE fallback"));
            ToggleClutchAssist();
            RoutePadPedals(L2, Cross);
        }
        if (PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftThumbstick))
            HandlePadL3(NativeGas);
    }
    UpdatePadLightButton(Pad.bConnected ? Pad.Hat == 0 : PC->IsInputKeyDown(EKeys::Gamepad_DPad_Up), Dt);
    if (PC->WasInputKeyJustPressed(EKeys::K))
        ToggleHighBeam();
    if (bStartGasLatch && NativeGas < 0.05f)
        bStartGasLatch = false;
    bNativeWasConnected = Pad.bConnected;

    // дополнительные команды клавиатуры
    if (PC->WasInputKeyJustPressed(EKeys::H))
        ToggleParkingBrake();
    if (PC->WasInputKeyJustPressed(EKeys::M))
        ToggleClutchAssist();
    if (PC->WasInputKeyJustPressed(EKeys::V))
    {
        CameraMode = (CameraMode + 1) % 2;
        ResetView();
    }
    if (PC->WasInputKeyJustPressed(EKeys::F) || PC->WasInputKeyJustPressed(EKeys::MiddleMouseButton))
        ResetView();
    if (PC->WasInputKeyJustPressed(EKeys::R))
        RestartTrainingAttempt();
    const FKey Keys[] = {EKeys::One, EKeys::Two,   EKeys::Three, EKeys::Four, EKeys::Five,
                         EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
    for (int32 I = 0; I < 9; ++I)
        if (!CourseRules && PC->WasInputKeyJustPressed(Keys[I]))
        {
            if (SelectTrainingZone(I + 1))
                break;
            const FName Tag(*FString::Printf(TEXT("VehicleTestZone%d"), I + 1));
            for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
                if (It->ActorHasTag(Tag))
                {
                    TestResetPose = It->GetActorTransform();
                    ResetCar(TestResetPose);
                    break;
                }
        }
}

// назначаем тормоз и сцепление по выбранному режиму
void ASchoolVehiclePawn::RoutePadPedals(float LeftTrigger, bool bCross)
{
    LeftTrigger = FMath::Clamp(LeftTrigger, 0.f, 1.f);
    if (bWaitPadPedals)
    {
        if (LeftTrigger < 0.05f && !bCross)
        {
            bWaitPadPedals = false;
        }
        else
        {
            // до отпускания обеих педалей оставляем прежний тормоз и размыкаем сцепление
            NativeBrake = bAutomaticClutch ? (bCross ? 1.f : 0.f) : LeftTrigger;
            NativeClutch = 1.f;
            return;
        }
    }
    NativeBrake = bAutomaticClutch ? LeftTrigger : (bCross ? 1.f : 0.f);
    NativeClutch = bAutomaticClutch ? (bCross ? 1.f : 0.f) : LeftTrigger;
}

void ASchoolVehiclePawn::HandlePadL3(float Gas)
{
    if (Gas < 0.25f)
    {
        CameraMode = (CameraMode + 1) % 2;
        ResetView();
        return;
    }
    if (SpeedKmh > 2.f)
        return;

    // комбинация запуска не передаёт газ на колёса, пока R2 не отпущена
    bStartGasLatch = true;
    Throttle = 0;
    ToggleIgnition();
}

// выбираем упражнение и стартовую точку

bool ASchoolVehiclePawn::HandleLessonSelector(APlayerController* PC, const FSchoolSonyFrame& Pad, float Dt)
{
    if (!CourseRules)
        return false;

    SelectorNoticeTime = FMath::Max(0.f, SelectorNoticeTime - Dt);

    const uint8 Pressed = Pad.PressedShoulders | (Pad.Shoulders & ~PrevShoulders);
    const uint8 Face = Pad.PressedFace | (Pad.Face & ~PrevFace);
    const bool NativeEdge = Pad.bConnected && bNativeWasConnected;
    const bool Toggle = PC->WasInputKeyJustPressed(EKeys::F5) ||
                        (NativeEdge && (Pressed & 0x10)) // кнопка создания на геймпаде
                        || (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left));

    const FKey Numbers[] = {EKeys::One, EKeys::Two,   EKeys::Three, EKeys::Four, EKeys::Five,
                            EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
    const FKey Numpad[] = {EKeys::NumPadOne,   EKeys::NumPadTwo,   EKeys::NumPadThree,
                           EKeys::NumPadFour,  EKeys::NumPadFive,  EKeys::NumPadSix,
                           EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine};
    int32 Direct = 0;
    for (int32 I = 0; I < 9; ++I)
    {
        if (PC->WasInputKeyJustPressed(Numbers[I]) || PC->WasInputKeyJustPressed(Numpad[I]))
            Direct = I + 1;
    }

    auto RememberPad = [&]()
    {
        PrevFace = Pad.Face;
        PrevShoulders = Pad.Shoulders;
        PrevHat = Pad.Hat;
        bNativeWasConnected = Pad.bConnected;
    };
    auto Hold = [&]()
    {
        // подтверждение может закрыть меню и начать новую попытку
        // после начала попытки отпускаем тормоз меню
        ApplyMenuControlHold(NeedsMenuControlHold(), PC->IsInputKeyDown(EKeys::S));
        RememberPad();
    };

    if (Theory.bOpen)
    {
        const bool Up = PC->WasInputKeyJustPressed(EKeys::Up) || PC->WasInputKeyJustPressed(EKeys::Left) ||
                        (NativeEdge && Pad.Hat != PrevHat && (Pad.Hat == 0 || Pad.Hat == 6)) ||
                        (!Pad.bConnected && (PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up) ||
                                             PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left)));
        const bool Down = PC->WasInputKeyJustPressed(EKeys::Down) ||
                          PC->WasInputKeyJustPressed(EKeys::Right) ||
                          (NativeEdge && Pad.Hat != PrevHat && (Pad.Hat == 4 || Pad.Hat == 2)) ||
                          (!Pad.bConnected && (PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down) ||
                                               PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)));
        const bool Confirm =
            PC->WasInputKeyJustPressed(EKeys::Enter) || (NativeEdge && (Face & 0x20)) ||
            (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom));
        const bool Cancel = Toggle || PC->WasInputKeyJustPressed(EKeys::Escape) ||
                            (NativeEdge && (Face & 0x40)) ||
                            (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right));

        if (Cancel && !Theory.bSubmitting)
        {
            Theory.bOpen = false;
            bLessonSelectorOpen = true;
            MenuPage = ESchoolMenuPage::Lessons;
            MenuNotice.Reset();
        }
        else if (Confirm)
            ConfirmTheory();
        else if (Up != Down)
            Theory.Move(Up ? -1 : 1);

        // кнопки выбора не передаются машине (крестик/круг, крестовина)
        Hold();
        return true;
    }

    if (bLessonSelectorOpen && MenuPage != ESchoolMenuPage::Lessons)
    {
        const bool HatEdge = NativeEdge && Pad.Hat != PrevHat;
        const bool Up = PC->WasInputKeyJustPressed(EKeys::Up) || (HatEdge && Pad.Hat == 0) ||
                        (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up));
        const bool Down = PC->WasInputKeyJustPressed(EKeys::Down) || (HatEdge && Pad.Hat == 4) ||
                          (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down));
        const bool Left = PC->WasInputKeyJustPressed(EKeys::Left) || (HatEdge && Pad.Hat == 6) ||
                          (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left));
        const bool Right = PC->WasInputKeyJustPressed(EKeys::Right) || (HatEdge && Pad.Hat == 2) ||
                           (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right));
        const bool Confirm =
            PC->WasInputKeyJustPressed(EKeys::Enter) || (NativeEdge && (Face & 0x20)) ||
            (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom));
        const bool Cancel = PC->WasInputKeyJustPressed(EKeys::Escape) || (NativeEdge && (Face & 0x40)) ||
                            (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right));

        if (MenuPage == ESchoolMenuPage::Main && Direct)
            RequestLessonStart(Direct, 1);
        else if (Cancel || Toggle)
        {
            if (MenuPage == ESchoolMenuPage::Vehicle)
            {
                MenuPage = ESchoolMenuPage::Settings;
                MenuNotice.Reset();
            }
            else if (MenuPage != ESchoolMenuPage::Main)
                OpenMainMenu();
            else if (bHasDrivingSession)
                bLessonSelectorOpen = false;
        }
        else if (MenuPage == ESchoolMenuPage::Main)
        {
            MainMenuSelection = SchoolMainMenu::Move(MainMenuSelection, Up, Down, Left, Right);
            if (Up || Down || Left || Right)
                MenuNotice.Reset();
            if (Confirm)
                ActivateMainMenuItem();
        }
        else if (MenuPage == ESchoolMenuPage::History)
        {
            const int32 Count = Student.History.Num();
            if (Count > 0)
            {
                if (Up || Down)
                {
                    HistorySelection = FMath::Clamp(HistorySelection + (Down ? 1 : -1), 0, Count - 1);
                    HistoryErrorPage = 0;
                }
                const int32 LastPage =
                    FMath::Max(0, (Student.History[HistorySelection].Errors.Num() - 1) / 3);
                if (Left || Right)
                    HistoryErrorPage = FMath::Clamp(HistoryErrorPage + (Right ? 1 : -1), 0, LastPage);
            }
        }
        else if (MenuPage == ESchoolMenuPage::Settings)
        {
            if (Up || Down)
            {
                SettingsSelection ^= 1;
                MenuNotice.Reset();
            }
            if (SettingsSelection == 1 && Confirm)
            {
                VehicleSettingsSelection = 0;
                MenuPage = ESchoolMenuPage::Vehicle;
                MenuNotice.Reset();
            }
            else if (SettingsSelection == 0 && (Left != Right))
            {
                const float Old = Student.Volume;
                Student.Volume = FMath::Clamp(Old + (Right ? .05f : -.05f), 0.f, 1.f);
                if (Student.SavePreferences(StudentStorageRoot()))
                {
                    VehicleAudioVolume = Student.Volume;
                    MenuNotice.Reset();
                }
                else
                {
                    Student.Volume = Old;
                    MenuNotice = TEXT("Не удалось сохранить настройку");
                }
            }
        }
        else if (MenuPage == ESchoolMenuPage::Vehicle)
        {
            if (Up != Down)
            {
                constexpr int32 Count = FSchoolVehiclePreferences::RowCount;
                VehicleSettingsSelection = (VehicleSettingsSelection + (Down ? 1 : Count - 1)) % Count;
                MenuNotice.Reset();
            }
            if (VehicleSettingsSelection == FSchoolVehiclePreferences::ResetRow)
            {
                if (Confirm)
                    ChangeVehicleSetting(FSchoolVehiclePreferences::ResetRow, 1);
            }
            else if (Left != Right || Confirm)
                ChangeVehicleSetting(VehicleSettingsSelection, Left && !Right ? -1 : 1);
        }
        Hold();
        return true;
    }

    if (Toggle || Direct)
    {
        if (SpeedKmh >= .7f && !bLessonSelectorOpen)
        {
            SelectorNoticeTime = 3.f;
            return false;
        }
        if (Direct)
        {
            RequestLessonStart(Direct, 1);
            Hold();
            return true;
        }

        OpenMainMenu();
        RememberPad();
        if (bLessonSelectorOpen)
            Hold();
        return true;
    }

    if (!bLessonSelectorOpen)
        return false;

    const bool Up = PC->WasInputKeyJustPressed(EKeys::Up) ||
                    (NativeEdge && Pad.Hat != PrevHat && Pad.Hat == 0) ||
                    (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up));
    const bool Down = PC->WasInputKeyJustPressed(EKeys::Down) ||
                      (NativeEdge && Pad.Hat != PrevHat && Pad.Hat == 4) ||
                      (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down));
    if (Up)
        SelectedLessonZone = (SelectedLessonZone + 12) % 14 + 1;
    if (Down)
        SelectedLessonZone = SelectedLessonZone % 14 + 1;
    if (Up || Down)
    {
        SelectedLessonVariant = 1;
        MenuNotice.Reset();
    }

    const bool Left = PC->WasInputKeyJustPressed(EKeys::Left) ||
                      (NativeEdge && Pad.Hat != PrevHat && Pad.Hat == 6) ||
                      (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left));
    const bool Right = PC->WasInputKeyJustPressed(EKeys::Right) ||
                       (NativeEdge && Pad.Hat != PrevHat && Pad.Hat == 2) ||
                       (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right));
    const int32 Count = CourseRules->LessonVariantCount(SelectedLessonZone);
    if (Left)
        SelectedLessonVariant = (SelectedLessonVariant + Count - 2) % Count + 1;
    if (Right)
        SelectedLessonVariant = SelectedLessonVariant % Count + 1;

    const bool Confirm = PC->WasInputKeyJustPressed(EKeys::Enter) || (NativeEdge && (Face & 0x20)) ||
                         (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom));
    const bool Cancel = PC->WasInputKeyJustPressed(EKeys::Escape) || (NativeEdge && (Face & 0x40)) ||
                        (!Pad.bConnected && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right));

    if (Confirm)
    {
        RequestLessonStart(SelectedLessonZone, SelectedLessonVariant);
        Hold();
        return true;
    }
    if (Cancel)
    {
        OpenMainMenu();
        Hold();
        return true;
    }

    Hold();
    return true;
}

// отслеживаем только ввод игрового окна и только для оформления подсказок
// само управление, назначение кнопок и выбор источника физики не меняются
void ASchoolVehiclePawn::UpdateHintDevice(APlayerController* PC, const FSchoolSonyFrame& Pad)
{
    const FKey KeyboardKeys[] = {EKeys::W,
                                 EKeys::S,
                                 EKeys::A,
                                 EKeys::D,
                                 EKeys::LeftShift,
                                 EKeys::SpaceBar,
                                 EKeys::Q,
                                 EKeys::E,
                                 EKeys::I,
                                 EKeys::B,
                                 EKeys::L,
                                 EKeys::Z,
                                 EKeys::C,
                                 EKeys::H,
                                 EKeys::M,
                                 EKeys::V,
                                 EKeys::F,
                                 EKeys::R,
                                 EKeys::F5,
                                 EKeys::F6,
                                 EKeys::F7,
                                 EKeys::Up,
                                 EKeys::Down,
                                 EKeys::Left,
                                 EKeys::Right,
                                 EKeys::Enter,
                                 EKeys::Escape,
                                 EKeys::One,
                                 EKeys::Two,
                                 EKeys::Three,
                                 EKeys::Four,
                                 EKeys::Five,
                                 EKeys::Six,
                                 EKeys::Seven,
                                 EKeys::Eight,
                                 EKeys::Nine,
                                 EKeys::NumPadOne,
                                 EKeys::NumPadTwo,
                                 EKeys::NumPadThree,
                                 EKeys::NumPadFour,
                                 EKeys::NumPadFive,
                                 EKeys::NumPadSix,
                                 EKeys::NumPadSeven,
                                 EKeys::NumPadEight,
                                 EKeys::NumPadNine,
                                 EKeys::MiddleMouseButton};

    bool Keyboard = false;
    for (const FKey& Key : KeyboardKeys)
        Keyboard |= PC->WasInputKeyJustPressed(Key);

    bool PadButton = false;
    float Axes[5] = {};
    if (Pad.bConnected)
    {
        const uint8 Face = Pad.PressedFace | (Pad.Face & ~PrevFace);
        const uint8 Shoulders = Pad.PressedShoulders | (Pad.Shoulders & ~PrevShoulders);
        PadButton =
            (Face & 0xF0) || (Shoulders & 0xF3) || (bNativeWasConnected && Pad.Hat != PrevHat && Pad.Hat < 8);
        Axes[0] = Pad.Gas;
        Axes[1] = Pad.Brake;
        Axes[2] = Pad.Steer;
        Axes[3] = Pad.LookX;
        Axes[4] = Pad.LookY;
    }
    else
    {
        const FKey PadKeys[] = {
            EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left,
            EKeys::Gamepad_FaceButton_Top,    EKeys::Gamepad_LeftShoulder,     EKeys::Gamepad_RightShoulder,
            EKeys::Gamepad_DPad_Up,           EKeys::Gamepad_DPad_Down,        EKeys::Gamepad_DPad_Left,
            EKeys::Gamepad_DPad_Right,        EKeys::Gamepad_LeftThumbstick,   EKeys::Gamepad_RightThumbstick,
            EKeys::Gamepad_Special_Left,      EKeys::Gamepad_Special_Right};
        for (const FKey& Key : PadKeys)
            PadButton |= PC->WasInputKeyJustPressed(Key);
        Axes[0] = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis);
        Axes[1] = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis);
        Axes[2] = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
        Axes[3] = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
        Axes[4] = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
    }

    HintInput.Observe(Keyboard, PadButton, Pad.bConnected, Axes);
}

// завершение заезда и освобождение ресурсов
void ASchoolVehiclePawn::EndPlay(const EEndPlayReason::Type Reason)
{
    SaveLessonResult();
    CloseOnlineLogin();
    ResetRoadVisuals();
    ResetEmergencyVisuals();
    StopVehicleAudio();
    FSchoolSonyPad::Close();
    Super::EndPlay(Reason);
}
