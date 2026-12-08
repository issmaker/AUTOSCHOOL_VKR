// проверки физики и управления

#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/Physics/SchoolAxleLock.h"
#include "HAL/FileManager.h"
#include "Vehicle/SchoolTireFeedback.h"
#include "Vehicle/SchoolSonyHaptics.h"
#include "Components/BoxComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

// проверка покоя разгона и торможения
void ASchoolVehiclePawn::UpdateSelfTest(float Dt)
{
    SelfTime += Dt;
    if (SelfTime < 3.f)
    {
        GasTarget = 0;
        BrakeTarget = 0;
    }
    else if (SelfTime < 8.f)
    {
        GasTarget = 0.65f;
        BrakeTarget = 0;
    }
    else
    {
        GasTarget = 0;
        BrakeTarget = 1.f;
    }
    SteeringTarget = 0;
    Gear = 1;
    bIgnition = true;
    bAutomaticClutch = true;
    float Sum = 0;
    int32 Contacts = 0;
    for (const auto& W : WheelStates)
    {
        Sum += W.LoadN;
        Contacts += W.bGrounded ? 1 : 0;
    }
    if (SelfTime >= SelfNextSample)
    {
        SelfCsv += FString::Printf(TEXT("%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.3f,%.3f,%.3f\n"), SelfTime,
                                   SpeedKmh, EngineRPM, Throttle, Brake, Contacts, Sum, WheelStates[0].LoadN,
                                   WheelStates[1].LoadN, WheelStates[2].LoadN, WheelStates[3].LoadN);
        SelfNextSample += 0.1f;
    }
    if (!bSelfStaticSample && SelfTime >= 3.f)
    {
        bSelfStaticSample = true;
        SelfRestLoad = Sum;
        SelfRestContacts = Contacts;
        SelfRestSpeed = SpeedKmh;
        SelfRestZ = GetActorLocation().Z;
    }
    if (!bSelfDriveSample && SelfTime >= 8.f)
    {
        bSelfDriveSample = true;
        SelfDriveSpeed = SpeedKmh;
        SelfDriveX = GetActorLocation().X - SelfStartX;
    }
    if (SelfTime >= 12.f && !bSelfFinished)
    {
        bSelfFinished = true;
        const bool bStatic = SelfRestContacts == 4 && SelfRestSpeed < 1.8f &&
                             SelfRestLoad > MassKg * 9.81f * 0.7f && SelfRestLoad < MassKg * 9.81f * 1.3f;
        const bool bDrive = SelfDriveSpeed > 10.f && SelfDriveX > 300.f;
        const bool bStop = SpeedKmh < 3.f;
        const FString Report = FString::Printf(
            TEXT(
                "{\n \"status\":\"%s\",\n \"static_ok\":%s,\n \"drive_ok\":%s,\n \"brake_ok\":%s,\n \"rest_contacts\":%d,\n \"rest_load_N\":%.3f,\n \"rest_speed_kmh\":%.3f,\n \"rest_chassis_z_cm\":%.3f,\n \"drive_speed_kmh\":%.3f,\n \"drive_displacement_cm\":%.3f,\n \"final_speed_kmh\":%.3f,\n \"elapsed_sim_seconds\":%.3f\n}\n"),
            bStatic && bDrive && bStop ? TEXT("PASS") : TEXT("FAIL"), bStatic ? TEXT("true") : TEXT("false"),
            bDrive ? TEXT("true") : TEXT("false"), bStop ? TEXT("true") : TEXT("false"), SelfRestContacts,
            SelfRestLoad, SelfRestSpeed, SelfRestZ, SelfDriveSpeed, SelfDriveX, SpeedKmh, SelfTime);
        const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle");
        FFileHelper::SaveStringToFile(SelfCsv, *(Dir / TEXT("RuntimeTelemetry.csv")),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("RuntimeReport.json")),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_VEHICLE_TEST %s"), *Report);
        FPlatformMisc::RequestExit(false);
    }
}

// сброс автомобиля перед заездом
void ASchoolVehiclePawn::ResetCar(const FTransform& Pose)
{
    ResetVehicleDynamics();
    AudioState.Reseed();
    Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
    SetActorLocationAndRotation(Pose.GetLocation(), Pose.GetRotation(), false, nullptr,
                                ETeleportType::TeleportPhysics);
    Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
    Chassis->WakeAllRigidBodies();
    // сброс контактов колес
    WheelStates.Init(FSchoolWheelState(), 4);
    WheelSpin.Init(0, 4);
    GasTarget = BrakeTarget = SteeringTarget = Throttle = Brake = Steering = 0;
    bKeyboardGasPressed = bKeyboardBrakePressed = false;
    Gear = 1;
    EngineRPM = IdleRPM;
    Feedback.Reset();
    PendingImpact = 0;
    bLaunchShift = false;
    ESCConfirm = ESCRelease = 0;
    bESCIntervening = false;
    for (auto& A : ABSChannels)
        A.Reset();
    bStartGasLatch = false;
    bWaitPadPedals = false;
    bIgnition = true;
    bEngineRunning = true;
    StallTime = 0;
    ClutchEngagement = 0;
    GearShiftRemaining = 0;
    FilteredShaftOmega = 0;
    bParkingBrakeLatched = false;
    ParkingBrakeAmount = 0;
    Handbrake = NativeHandbrake = 0;
    ResetView();
}

// проверка двигателя и сцепления
void ASchoolVehiclePawn::UpdateMechanicsTest(float Dt)
{
    MechanicsTime += Dt;
    const float T = MechanicsTime;
    if (MechanicsPhase == 0)
    {
        Gear = 0;
        BrakeTarget = 1;
        GasTarget = 0;
        SteeringTarget = 0;
        MechanicsPhase = 1;
        MechanicsStart = GetActorLocation();
    }
    if (T >= 2.f && T < 4.f)
        GasTarget = 0.65f;
    if (T >= 3.8f && MechanicsPhase == 1)
    {
        bTestNeutral = EngineRPM > 2500.f && SpeedKmh < 1.5f && FMath::Abs(ClutchTorqueNm) < 1.f;
        TestNeutralRPM = EngineRPM;
        GasTarget = 0;
        MechanicsPhase = 2;
    }
    if (T >= 4.f && MechanicsPhase == 2)
    {
        GasTarget = 0;
        bAutomaticClutch = false;
        Clutch = 0;
        RequestGear(1);
        bTestShiftBlocked = Gear == 0;
        Clutch = 1;
        RequestGear(1);
        bTestShiftAllowed = Gear == 1;
        MechanicsPhase = 3;
    }
    if (T >= 5.f && MechanicsPhase == 3)
    {
        Clutch = 0;
        MechanicsPhase = 4;
    }
    if (T >= 7.8f && MechanicsPhase == 4)
    {
        bTestStall = !bEngineRunning;
        TestStallRPM = EngineRPM;
        Clutch = 1;
        ToggleIgnition();
        bTestRestart = bEngineRunning;
        MechanicsPhase = 5;
    }
    if (T >= 8.2f && MechanicsPhase == 5)
    {
        ResetCar(FTransform(FRotator(8, 0, 0), FVector(-8900, 2400, 145)));
        Gear = 0;
        bAutomaticClutch = true;
        Clutch = 0;
        BrakeTarget = 0;
        GasTarget = 0;
        bParkingBrakeLatched = true;
        MechanicsPhase = 6;
    }
    if (T >= 10.8f && MechanicsPhase == 6)
    {
        MechanicsSlopeStart = GetActorLocation();
        MechanicsPhase = 7;
    }
    if (T >= 14.f && MechanicsPhase == 7)
    {
        const float MoveM = FVector::Dist2D(MechanicsSlopeStart, GetActorLocation()) * 0.01f;
        const bool bHill =
            MoveM < 0.6f && SpeedKmh < 2.f && WheelStates[2].bGrounded && WheelStates[3].bGrounded;
        const bool bHapticPacket = FSchoolSonyHaptics::PacketSelfTest();
        const bool bPass = bHapticPacket && bTestNeutral && bTestShiftBlocked && bTestShiftAllowed &&
                           bTestStall && bTestRestart && bHill;
        const FString Text = FString::Printf(
            TEXT(
                "{\n \"status\":\"%s\",\n \"neutral_rev\":%s,\n \"neutral_rpm\":%.2f,\n \"shift_blocked_without_clutch\":%s,\n \"shift_allowed_with_clutch\":%s,\n \"stall\":%s,\n \"stall_rpm\":%.2f,\n \"restart\":%s,\n \"parking_brake_slope\":%s,\n \"slope_displacement_m\":%.4f,\n \"final_speed_kmh\":%.4f\n}\n"),
            bPass ? TEXT("PASS") : TEXT("FAIL"), bTestNeutral ? TEXT("true") : TEXT("false"), TestNeutralRPM,
            bTestShiftBlocked ? TEXT("true") : TEXT("false"),
            bTestShiftAllowed ? TEXT("true") : TEXT("false"), bTestStall ? TEXT("true") : TEXT("false"),
            TestStallRPM, bTestRestart ? TEXT("true") : TEXT("false"), bHill ? TEXT("true") : TEXT("false"),
            MoveM, SpeedKmh);
        UE_LOG(LogTemp, Display, TEXT("HAPTIC_PACKET_SELFTEST %s"),
               bHapticPacket ? TEXT("PASS") : TEXT("FAIL"));
        FFileHelper::SaveStringToFile(
            Text, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/MechanicsReport.json")));
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_MECHANICS_TEST %s"), *Text);
        MechanicsPhase = 8;
        FPlatformMisc::RequestExit(false);
    }
}

// замер времени разгона
void ASchoolVehiclePawn::UpdateAccelerationTest(float Dt)
{
    AccelTime += Dt;
    if (AccelTime < 3.f)
    {
        Gear = 1;
        bAutomaticClutch = true;
        GasTarget = 0;
        BrakeTarget = 1;
        SteeringTarget = 0;
        if (AccelTime < 0.05f)
            AccelCsv = TEXT("time_s,speed_kmh,rpm,gear,gas,clutch,engine_nm,clutch_nm,distance_m\n");
        AccelStart = GetActorLocation();
        return;
    }
    const float Time = AccelTime - 3.f;
    GasTarget = 1;
    BrakeTarget = 0;
    SteeringTarget = 0;
    const float Dist = (GetActorLocation().X - AccelStart.X) * 0.01f;
    if (AccelNextSample <= Time)
    {
        AccelCsv +=
            FString::Printf(TEXT("%.3f,%.3f,%.2f,%d,%.4f,%.4f,%.3f,%.3f,%.3f\n"), Time, SpeedKmh, EngineRPM,
                            Gear, Throttle, ClutchEngagement, EngineTorqueNm, ClutchTorqueNm, Dist);
        AccelNextSample += 0.1f;
    }
    if (Time60 < 0 && SpeedKmh >= 60.f)
        Time60 = Time;
    if (Time80 < 0 && SpeedKmh >= 80.f)
        Time80 = Time;
    if (SpeedKmh >= 100.f || Time >= 24.f || Dist >= 240.f)
    {
        const bool Reach = SpeedKmh >= 100.f;
        const float Error = Reach ? FMath::Abs(Time - 11.3f) / 11.3f * 100.f : -1.f;
        const FString Report = FString::Printf(
            TEXT(
                "{\n \"status\":\"%s\",\n \"reference_s\":11.3,\n \"reached_100\":%s,\n \"t_100_s\":%.3f,\n \"t_60_s\":%.3f,\n \"t_80_s\":%.3f,\n \"error_pct\":%.3f,\n \"final_speed_kmh\":%.3f,\n \"distance_m\":%.3f,\n \"gear\":%d,\n \"rpm\":%.3f,\n \"shift_count\":%d,\n \"mass_kg\":%.1f,\n \"peak_torque_nm\":%.1f,\n \"final_drive\":%.3f\n}\n"),
            Reach && Error <= 10.f ? TEXT("PASS") : TEXT("FAIL"), Reach ? TEXT("true") : TEXT("false"),
            Reach ? Time : -1.f, Time60, Time80, Error, SpeedKmh, Dist, Gear, EngineRPM, AccelShifts, MassKg,
            PeakTorqueNm, FinalDrive);
        const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
        FFileHelper::SaveStringToFile(AccelCsv, *(Dir / TEXT("AccelTelemetry.csv")),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("AccelReport.json")),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_ACCEL_TEST %s"), *Report);
        FPlatformMisc::RequestExit(false);
        return;
    }
    // переключение передач в автотесте
    const float ShiftSpeed = 6100.f * 2.f * PI * (WheelRadiusCm * 0.01f) * 3.6f /
                             (60.f * FMath::Max(0.1f, FMath::Abs(GearRatio() * FinalDrive)));
    if (Gear > 0 && Gear < ForwardRatios.Num() && GearShiftRemaining <= 0.f && ClutchEngagement > 0.85f &&
        EngineRPM >= 6100.f && Time - LastAccelShift > 0.9f && SpeedKmh >= ShiftSpeed * 0.80f)
    {
        const int32 Old = Gear;
        RequestGear(Gear + 1);
        if (Gear != Old)
        {
            LastAccelShift = Time;
            ++AccelShifts;
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_SHIFT %.3f s %.3f km/h %.1f rpm %d -> %d"), Time, SpeedKmh,
                   EngineRPM, Old, Gear);
        }
    }
}

void ASchoolVehiclePawn::RunInputRoutingTest()
{
    SpeedKmh = 0;
    Gear = 0;
    Clutch = 0;
    bAutomaticClutch = true;
    bWaitPadPedals = false;
    RoutePadPedals(0.67f, true);
    const bool Auto = FMath::IsNearlyEqual(NativeBrake, 0.67f) && NativeClutch == 1.f;
    ToggleClutchAssist();
    RoutePadPedals(0.67f, true);
    const bool Guard = !bAutomaticClutch && FMath::IsNearlyEqual(NativeBrake, 0.67f) && NativeClutch == 1.f &&
                       bWaitPadPedals;
    RoutePadPedals(0, false);
    RoutePadPedals(0.67f, true);
    const bool Manual = NativeBrake == 1.f && FMath::IsNearlyEqual(NativeClutch, 0.67f);
    RoutePadPedals(0, false);
    Gear = 0;
    bIgnition = false;
    bEngineRunning = false;
    bStartGasLatch = false;
    HandlePadL3(0.6f);
    const bool Start = bEngineRunning && bStartGasLatch;
    const int32 Old = CameraMode;
    HandlePadL3(0.f);
    const bool View = CameraMode == (Old + 1) % 3 && bEngineRunning;
    Gear = 1;
    bIgnition = false;
    bEngineRunning = false;
    Clutch = NativeClutch = 0;
    HandlePadL3(0.6f);
    const bool Interlock = !bEngineRunning;
    const bool Pass = Auto && Guard && Manual && Start && View && Interlock;
    const FString R = FString::Printf(
        TEXT(
            "{\n \"status\":\"%s\",\n \"auto_pedals\":%s,\n \"release_guard\":%s,\n \"manual_pedals\":%s,\n \"start_chord\":%s,\n \"camera_without_gas\":%s,\n \"manual_start_interlock\":%s\n}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Auto ? TEXT("true") : TEXT("false"),
        Guard ? TEXT("true") : TEXT("false"), Manual ? TEXT("true") : TEXT("false"),
        Start ? TEXT("true") : TEXT("false"), View ? TEXT("true") : TEXT("false"),
        Interlock ? TEXT("true") : TEXT("false"));
    FFileHelper::SaveStringToFile(
        R, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/InputRoutingReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_INPUT_ROUTING_TEST %s"), *R);
    FPlatformMisc::RequestExit(false);
}

void ASchoolVehiclePawn::RunStage05Tests()
{
    // проверка распределения момента
    WheelStates[0].AngularSpeedRadS = 10;
    WheelStates[1].AngularSpeedRadS = 14;
    WheelStates[2].AngularSpeedRadS = 20;
    WheelStates[3].AngularSpeedRadS = 24;
    AWDFrontShare = 0.4f;
    DriveMode = ESchoolDriveMode::FWD;
    const bool Fwd = WheelDriveShare(0) == 0.5f && WheelDriveShare(1) == 0.5f && WheelDriveShare(2) == 0 &&
                     WheelDriveShare(3) == 0 && FMath::IsNearlyEqual(DrivenWheelOmega(), 12.f);
    DriveMode = ESchoolDriveMode::RWD;
    const bool Rwd = WheelDriveShare(0) == 0 && WheelDriveShare(1) == 0 && WheelDriveShare(2) == 0.5f &&
                     WheelDriveShare(3) == 0.5f && FMath::IsNearlyEqual(DrivenWheelOmega(), 22.f);
    DriveMode = ESchoolDriveMode::AWD;
    const float Sum = WheelDriveShare(0) + WheelDriveShare(1) + WheelDriveShare(2) + WheelDriveShare(3);
    const bool Awd = FMath::IsNearlyEqual(Sum, 1.f) && FMath::IsNearlyEqual(WheelDriveShare(0), 0.2f) &&
                     FMath::IsNearlyEqual(WheelDriveShare(3), 0.3f) &&
                     FMath::IsNearlyEqual(DrivenWheelOmega(), 18.f);
    // когда одно колесо разгружено, тяга идёт на второе колесо оси
    auto TestLockedPair = [&](bool bGroundRight, float LeftMS, float RightMS, float Drive, float BrakeNm)
    {
        FSchoolTireContact Contacts[2];
        FSchoolWheelState Initial[2];
        for (int I = 0; I < 2; ++I)
        {
            Contacts[I].LongMS = I ? RightMS : LeftMS;
            Contacts[I].Forward = FVector::ForwardVector;
            Contacts[I].Side = FVector::RightVector;
            Contacts[I].DriveNm = Drive;
            Contacts[I].BrakeNm = I ? 0.f : BrakeNm;
            Initial[I].LoadN = !I || bGroundRight ? 3000.f : 0.f;
            Initial[I].bGrounded = !I || bGroundRight;
            Initial[I].AngularSpeedRadS = 31.25f;
        }
        auto Response = [&](int32 I, float Torque)
        {
            auto W = Initial[I];
            FSchoolABSChannel Abs;
            SolveTire(I, Contacts[I], .32f, Torque, 1.f / 60.f, W, Abs);
            return W;
        };
        auto Difference = [&](float Torque)
        {
            return Response(0, Torque).AngularSpeedRadS - Response(1, -Torque).AngularSpeedRadS;
        };
        const float Transfer = SchoolAxleLock::TransferNm(Difference, 5000.f);
        const auto L = Response(0, Transfer), R = Response(1, -Transfer);
        return FMath::Abs(L.AngularSpeedRadS - R.AngularSpeedRadS) < .003f &&
               FMath::IsNearlyEqual(L.DriveTorqueNm + R.DriveTorqueNm, Drive * 2.f, .01f) &&
               FMath::Abs(Transfer) > 1.f && (bGroundRight || (L.LongitudinalN > 1.f && Transfer > 0.f));
    };
    const bool LockedAir = TestLockedPair(false, 10.f, 0.f, 200.f, 0.f);
    const bool LockedTurn = TestLockedPair(true, 9.5f, 10.5f, 0.f, 0.f);
    const bool LockedBrake = TestLockedPair(true, 10.f, 10.f, 0.f, 200.f);
    SpeedKmh = 30;
    CycleDriveMode();
    const bool DriveGuard = DriveMode == ESchoolDriveMode::AWD;
    SpeedKmh = 0;
    CycleDriveMode();
    const bool DriveCycle = DriveMode == ESchoolDriveMode::FWD;

    // проверка переназначения педалей
    SpeedKmh = 35;
    bAutomaticClutch = true;
    bWaitPadPedals = false;
    RoutePadPedals(0.7f, false);
    ToggleClutchAssist();
    RoutePadPedals(0.7f, false);
    const bool SwitchMoving =
        !bAutomaticClutch && bWaitPadPedals && FMath::IsNearlyEqual(NativeBrake, 0.7f) && NativeClutch == 1.f;
    RoutePadPedals(0, false);
    RoutePadPedals(0.4f, true);
    const bool Manual = !bWaitPadPedals && NativeBrake == 1.f && FMath::IsNearlyEqual(NativeClutch, 0.4f);
    ToggleClutchAssist();
    RoutePadPedals(0.4f, true);
    const bool OldBrake = bAutomaticClutch && NativeBrake == 1.f && NativeClutch == 1.f;
    RoutePadPedals(0, false);
    RoutePadPedals(0.6f, true);
    const bool Auto = bAutomaticClutch && FMath::IsNearlyEqual(NativeBrake, 0.6f) && NativeClutch == 1.f;

    // синтетические события для теста
    FSchoolFeedback F;
    FSchoolFeedbackSample S;
    for (int i = 0; i < 4; ++i)
        S.Loads[i] = 3065.f;
    F.Advance(0.016f, S);
    S.bRunning = true;
    F.Advance(0.016f, S);
    float L = 0, H = 0;
    F.GetOutput(L, H);
    const bool Start = F.Event == ESchoolPulse::Ignition && L > 0;
    for (int i = 0; i < 120; ++i)
        F.Advance(1.f / 60.f, S);
    F.GetOutput(L, H);
    const bool Idle = L == 0 && H == 0 && F.Event == ESchoolPulse::None;
    S.Speed = 5;
    S.Gas = 0.5f;
    F.Advance(0.016f, S);
    const bool Launch = F.Event == ESchoolPulse::Launch;
    S.Speed = 40;
    for (int i = 0; i < 120; ++i)
        F.Advance(1.f / 60.f, S);
    F.GetOutput(L, H);
    const bool Cruise = L == 0 && H == 0;
    S.Brake = 0.8f;
    F.Advance(0.016f, S);
    const bool BrakePulse = F.Event == ESchoolPulse::Brake;
    for (int i = 0; i < 120; ++i)
        F.Advance(1.f / 60.f, S);
    F.GetOutput(L, H);
    const bool HeldBrakeSilent = L == 0 && H == 0;
    S.Brake = 0;
    S.Loads[0] += 1700.f;
    F.Advance(0.016f, S);
    const bool Shock = F.Event == ESchoolPulse::Suspension;
    for (int i = 0; i < 60; ++i)
        F.Advance(1.f / 60.f, S);
    F.GetOutput(L, H);
    const bool HeldLoadSilent = L == 0 && H == 0;
    S.Impact = 0.9f;
    F.Advance(0.016f, S);
    const bool Hit = F.Event == ESchoolPulse::Collision;
    S.Impact = 0;
    S.bRunning = false;
    for (int i = 0; i < 60; ++i)
        F.Advance(1.f / 60.f, S);
    F.GetOutput(L, H);
    const bool StoppedSilent = L == 0 && H == 0;
    F.Reset();
    F.Advance(0.016f, S);
    S.bRunning = true;
    F.Advance(0.016f, S);
    for (int i = 0; i < 30; ++i)
        F.Advance(1.f / 60.f, S);
    S.bRunning = false;
    F.Advance(0.016f, S);
    const bool Stop = F.Event == ESchoolPulse::EngineStop;
    const bool Crc = FSchoolSonyHaptics::PacketSelfTest();
    DriveMode = ESchoolDriveMode::FWD;
    bTCSEnabled = bESCEnabled = bEngineRunning = true;
    Gear = 1;
    SpeedKmh = 45.f;
    Throttle = .6f;
    Brake = ParkingBrakeAmount = GearShiftRemaining = TCSBlend = TCSConfirm = 0.f;
    // в повороте внешнее колесо катится быстрее внутреннего
    for (int32 I = 0; I < 2; ++I)
    {
        auto& W = WheelStates[I];
        W.bGrounded = true;
        W.bWet = false;
        W.LoadN = 3000.f;
        W.ContactLongMS = I ? 10.f : 14.f;
        W.ContactSlipMS = I ? 2.f : -2.f;
    }
    for (int32 Frame = 0; Frame < 15; ++Frame)
        UpdateTraction(1.f / 60.f);
    const bool TcsCorner = !bTCSActive && TCSTorqueScale == 1.f;
    for (int32 I = 0; I < 2; ++I)
        WheelStates[I].ContactSlipMS += 5.f;
    for (int32 Frame = 0; Frame < 15; ++Frame)
        UpdateTraction(1.f / 60.f);
    const bool TcsSlip = bTCSActive && TCSTorqueScale < .9f &&
                         WheelStates[0].TCSBrakeNm == 0.f && WheelStates[1].TCSBrakeNm == 0.f;
    const bool Pass = TcsCorner && TcsSlip && Fwd && Rwd && Awd && LockedAir && LockedTurn && LockedBrake && DriveGuard && DriveCycle && SwitchMoving && Manual && OldBrake &&
                      Auto && Start && Idle && Launch && Cruise && BrakePulse && HeldBrakeSilent && Shock &&
                      HeldLoadSilent && Hit && StoppedSilent && Stop && Crc;
    auto B = [](bool b) { return b ? TEXT("true") : TEXT("false"); };
    const FString Report = FString::Printf(
        TEXT(
            "{\n \"status\":\"%s\",\n \"fwd\":%s,\"rwd\":%s,\"awd\":%s,\"locked_airborne\":%s,\"locked_turn\":%s,\"locked_brake\":%s,\"tcs_corner_quiet\":%s,\"tcs_shaft_slip\":%s,\"drive_guard\":%s,\"drive_cycle\":%s,\n \"triangle_switch_at_speed\":%s,\"manual_pedals\":%s,\"old_brake_preserved\":%s,\"assist_pedals\":%s,\n \"start_pulse\":%s,\"idle_silent\":%s,\"launch_pulse\":%s,\"cruise_silent\":%s,\"brake_pulse\":%s,\"held_brake_silent\":%s,\n \"suspension_pulse\":%s,\"held_load_silent\":%s,\"collision_pulse\":%s,\"stopped_silent\":%s,\"engine_stop_pulse\":%s,\"packet_crc\":%s\n}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), B(Fwd), B(Rwd), B(Awd), B(LockedAir), B(LockedTurn), B(LockedBrake), B(TcsCorner), B(TcsSlip), B(DriveGuard), B(DriveCycle),
        B(SwitchMoving), B(Manual), B(OldBrake), B(Auto), B(Start), B(Idle), B(Launch), B(Cruise),
        B(BrakePulse), B(HeldBrakeSilent), B(Shock), B(HeldLoadSilent), B(Hit), B(StoppedSilent), B(Stop),
        B(Crc));
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/UnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_STAGE05 %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

// проверка абс эск и вибрации
void ASchoolVehiclePawn::RunSafetyUnitTests()
{
    bool Ground[4] = {true, true, true, true};
    const auto RU = FSchoolESC::Solve(15, 0, 0.1f, 0.10f, 2.54f, 1.58f, 0.95f, 1250, Ground);
    const auto LU = FSchoolESC::Solve(15, 0, -0.1f, -0.10f, 2.54f, 1.58f, 0.95f, 1250, Ground);
    const auto RO = FSchoolESC::Solve(15, 0, 1.0f, 0.10f, 2.54f, 1.58f, 0.95f, 1250, Ground);
    const auto LO = FSchoolESC::Solve(15, 0, -1.0f, -0.10f, 2.54f, 1.58f, 0.95f, 1250, Ground);
    bool WheelChoice = RU.Wheel == 3 && LU.Wheel == 2 && RO.Wheel == 0 && LO.Wheel == 1;
    auto CheckLockedAxle = [&](bool FrontLocked, bool RearLocked, float Yaw, float Angle) {
        return FSchoolESC::Solve(15, 0, Yaw, Angle, 2.54f, 1.58f, .95f, 1250, Ground,
                                 FrontLocked, RearLocked).Wheel;
    };
    const bool FreeAxle = CheckLockedAxle(true, false, 1.f, .1f) == 2 &&
                          CheckLockedAxle(true, false, -1.f, -.1f) == 3 &&
                          CheckLockedAxle(false, true, .1f, .1f) == 1 &&
                          CheckLockedAxle(false, true, -.1f, -.1f) == 0;
    const bool BothLocked = CheckLockedAxle(true, true, 1.f, .1f) == INDEX_NONE;
    const float MatchedYaw = 15.f * FMath::Tan(.05f) / 2.54f;
    const auto Steady = FSchoolESC::Solve(15, MatchedYaw * 1.27f, MatchedYaw, .05f, 2.54f, 1.58f,
                                          .95f, 1250, Ground, true, false);
    const bool StableCorner = Steady.Wheel == INDEX_NONE && FMath::Abs(Steady.Error) < 0.001f;
    Ground[0] = false;
    const bool NoFreeContact = CheckLockedAxle(false, true, 1.f, .1f) == INDEX_NONE;
    const auto Fall = FSchoolESC::Solve(15, 0, 1.f, 0.10f, 2.54f, 1.58f, 0.95f, 1250, Ground);
    const bool Fallback = Fall.Wheel == 2;
    const bool Slow =
        FSchoolESC::Solve(2, 0, 1.f, 0.1f, 2.54f, 1.58f, .95f, 1250, Ground).Wheel == INDEX_NONE;
    FSchoolABSChannel A, B;
    const float Reg = A.Modulate(1.f / 60, true, true, 15, .32f, 42, 1.15f, 1200, 42);
    const float Raw = B.Modulate(1.f / 60, false, true, 15, .32f, 42, 1.15f, 1200, 42);
    const bool ABS = Reg < Raw && A.bActive && !B.bActive && Reg >= 0;
    const float Low = A.Modulate(1.f / 60, true, true, 1, .32f, 3, 1.15f, 1200, 3);
    const bool ABSLow = Low == 1200 && !A.bActive;
    FSchoolFeedback F;
    FSchoolFeedbackSample S;
    S.bRunning = true;
    S.Speed = 40;
    F.Advance(.016f, S);
    S.ABS = 1;
    S.ESC = .5f;
    S.Skid = .8f;
    float MinH = 1, MaxH = 0, L = 0, H = 0;
    for (int i = 0; i < 120; ++i)
    {
        F.Advance(1.f / 60, S);
        F.GetOutput(L, H);
        if (i > 60)
        {
            MinH = FMath::Min(MinH, H);
            MaxH = FMath::Max(MaxH, H);
        }
    }
    const bool Sustained = MaxH > 0.1f && MaxH - MinH > 0.03f && MaxH <= .25f;
    S.ABS = S.ESC = S.Skid = 0;
    for (int i = 0; i < 60; ++i)
        F.Advance(1.f / 60, S);
    F.GetOutput(L, H);
    const bool Silent = L == 0 && H == 0;
    const bool Pass = WheelChoice && FreeAxle && BothLocked && StableCorner && NoFreeContact &&
                      Fallback && Slow && ABS && ABSLow && Sustained && Silent &&
                      FSchoolSonyHaptics::PacketSelfTest();
    const FString R = FString::Printf(
        TEXT(
            "{\n \"status\":\"%s\",\"free_axle_correct_side\":%d,\"both_axles_locked\":%d,\"steady_corner\":%d,\"no_free_contact\":%d,\"right_under_wheel\":%d,\"left_under_wheel\":%d,\"right_over_wheel\":%d,\"left_over_wheel\":%d,\"airborne_fallback\":%d,\"low_speed_guard\":%d,\"abs_reduces_torque\":%d,\"abs_low_speed_pass_through\":%d,\"haptic_sustained_modulated\":%d,\"haptic_silent_after_release\":%d,\"abs_requested_nm\":%.2f,\"abs_applied_nm\":%.2f\n}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), FreeAxle, BothLocked, StableCorner, NoFreeContact,
        RU.Wheel, LU.Wheel, RO.Wheel, LO.Wheel, Fall.Wheel, Slow, ABS,
        ABSLow, Sustained, Silent, Raw, Reg);
    FFileHelper::SaveStringToFile(
        R, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/SafetyUnit.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_SAFETY_UNIT %s"), *R);
    FPlatformMisc::RequestExit(false);
}

// торможение и рыскание на разном покрытии
void ASchoolVehiclePawn::UpdateSafetyTest(float Dt)
{
    SafetyTime += Dt;
    const bool bYaw = SafetyTestKind == 2;
    const bool Wet = SafetyTestKind == 1 || bYaw;
    if (SafetyPhase == 0)
    {
        ResetCar(FTransform(FRotator(0, 0, 0), FVector(Wet ? 20500 : -10200, Wet ? -900 : -7200, 85)));
        Gear = 0;
        bAutomaticClutch = true;
        bParkingBrakeLatched = false;
        GasTarget = 0;
        BrakeTarget = 0;
        SteeringTarget = 0;
        SafetyCsv = TEXT(
            "time_s,speed_kmh,dist_m,yaw_rad_s,beta_deg,abs,esc,esc_wheel,esc_nm,mu_fl,mu_fr,mu_rl,mu_rr,slip_fl,slip_fr,slip_rl,slip_rr\n");
        SafetyPhase = 1;
        return;
    }
    if (SafetyPhase == 1 && SafetyTime >= 3.f)
    {
        const float V = 60.f / 3.6f;
        Chassis->SetPhysicsLinearVelocity(FVector(V * 100.f, bYaw ? 180.f : 0.f, 0));
        Chassis->SetPhysicsAngularVelocityInRadians(FVector(0, 0, bYaw ? 0.8f : 0.f));
        for (auto& W : WheelStates)
            W.AngularSpeedRadS = V / (WheelRadiusCm * 0.01f);
        SafetyStart = GetActorLocation();
        SafetyStartTime = SafetyTime;
        SafetyPhase = 2;
        BrakeTarget = bYaw ? 0.f : 1.f;
        return;
    }
    if (SafetyPhase != 2)
        return;
    const float T = SafetyTime - SafetyStartTime;
    const float Dist = FVector::Dist2D(SafetyStart, GetActorLocation()) * 0.01f;
    int WetCount = 0, Locked = 0;
    for (auto& W : WheelStates)
    {
        WetCount += W.bWet ? 1 : 0;
        if (W.bGrounded && FMath::Abs(W.Slip) > 0.8f && SpeedKmh > 8.f)
            ++Locked;
    }
    if (bABSActive)
        SafetyABSSeconds += Dt;
    if (bESCActive)
    {
        SafetyESCSeconds += Dt;
        if (ESCWheel >= 0 && ESCWheel < 4)
            SafetyWheelCounts[ESCWheel]++;
    }
    SafetyLockWheelSeconds += Locked * Dt;
    SafetyYawIntegral += FMath::Abs(ActualYawRate) * Dt;
    SafetyPeakYaw = FMath::Max(SafetyPeakYaw, FMath::Abs(ActualYawRate));
    SafetyMaxWet = FMath::Max(SafetyMaxWet, WetCount);
    if (T >= SafetyNextSample)
    {
        SafetyCsv += FString::Printf(
            TEXT("%.3f,%.3f,%.3f,%.5f,%.3f,%d,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f\n"), T,
            SpeedKmh, Dist, ActualYawRate, SideSlipDeg, bABSActive, bESCActive, ESCWheel, ESCBrakeNm,
            WheelStates[0].SurfaceMu, WheelStates[1].SurfaceMu, WheelStates[2].SurfaceMu,
            WheelStates[3].SurfaceMu, WheelStates[0].Slip, WheelStates[1].Slip, WheelStates[2].Slip,
            WheelStates[3].Slip);
        SafetyNextSample += .05f;
    }
    if ((!bYaw && T > 0.4f && SpeedKmh < 0.75f) || (bYaw && T >= 3.f) || T >= 12.f)
    {
        const bool Pass = (bYaw || SpeedKmh < 0.75f) && (!Wet || SafetyMaxWet == 4);
        const FString R = FString::Printf(
            TEXT(
                "{\n \"status\":\"%s\",\"kind\":%d,\"abs_enabled\":%d,\"esc_enabled\":%d,\"wet_contacts\":%d,\"duration_s\":%.3f,\"distance_m\":%.3f,\"final_kmh\":%.3f,\"abs_active_s\":%.3f,\"esc_active_s\":%.3f,\"locked_wheel_s\":%.3f,\"yaw_integral_rad\":%.4f,\"peak_yaw_rad_s\":%.4f,\"final_yaw_rad_s\":%.4f,\"wheel_counts\":[%d,%d,%d,%d]\n}\n"),
            Pass ? TEXT("PASS") : TEXT("FAIL"), SafetyTestKind, bABSEnabled, bESCEnabled, SafetyMaxWet, T,
            Dist, SpeedKmh, SafetyABSSeconds, SafetyESCSeconds, SafetyLockWheelSeconds, SafetyYawIntegral,
            SafetyPeakYaw, ActualYawRate, SafetyWheelCounts[0], SafetyWheelCounts[1], SafetyWheelCounts[2],
            SafetyWheelCounts[3]);
        const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
        const FString N =
            FString::Printf(TEXT("Safety_%d_ABS%d_ESC%d"), SafetyTestKind, bABSEnabled, bESCEnabled);
        FFileHelper::SaveStringToFile(R, *(Dir / (N + TEXT(".json"))),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FFileHelper::SaveStringToFile(SafetyCsv, *(Dir / (N + TEXT(".csv"))),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_SAFETY_TEST %s"), *R);
        SafetyPhase = 3;
        FPlatformMisc::RequestExit(false);
    }
}

// проверка управляемости
void ASchoolVehiclePawn::UpdateHandlingTest(float Dt)
{
    if (HandlingKind >= 5 && HandlingKind <= 10)
    {
        UpdateParkingFeedbackTest(Dt);
        return;
    }
    HandlingTime += Dt;
    const bool Launch = HandlingKind == 0;
    const bool HandbrakeTest = HandlingKind == 1 || HandlingKind == 2;
    const bool Turning = HandlingKind == 1 || HandlingKind == 3 || HandlingKind == 4;
    if (HandlingPhase == 0)
    {
        ResetCar(
            FTransform(FRotator::ZeroRotator, FVector(Launch ? -10500 : 20500, Launch ? -7200 : -900, 85)));
        Gear = 0;
        bAutomaticClutch = true;
        GasTarget = BrakeTarget = SteeringTarget = Handbrake = 0;
        HandlingCsv = TEXT(
            "time_s,speed_kmh,rpm,gear,gas,clutch,clutch_nm,yaw_rad_s,beta_deg,heading_deg,abs,esc,esc_wheel,hb,slip_fl,slip_fr,slip_rl,slip_rr,omega_fl,omega_fr,omega_rl,omega_rr,fx_fl,fx_fr,fx_rl,fx_rr,fy_fl,fy_fr,fy_rl,fy_rr\n");
        HandlingPhase = 1;
        return;
    }
    if (HandlingPhase == 1)
    {
        if (Launch && HandlingTime > 3.f)
            GasTarget = 1;
        const bool Start = Launch ? (HandlingTime >= 4.f && EngineRPM >= 6100.f) : HandlingTime >= 3.f;
        if (!Start && HandlingTime < 8.f)
            return;
        HandlingStartTime = HandlingTime;
        HandlingStart = GetActorLocation();
        HandlingStartYaw = GetActorRotation().Yaw;
        HandlingStartRPM = EngineRPM;
        HandlingMinRPM = EngineRPM;
        HandlingPhase = 2;
        if (Launch)
        {
            RequestGear(1);
            GasTarget = 1;
        }
        else
        {
            const float V = (HandlingKind == 4 ? 38.f : 45.f) / 3.6f;
            Chassis->SetPhysicsLinearVelocity(FVector(V * 100.f, 0, 0));
            for (auto& W : WheelStates)
                W.AngularSpeedRadS = V / (WheelRadiusCm * 0.01f);
            Gear = 0;
            GasTarget = 0;
            SteeringTarget = Turning ? (HandlingKind == 4 ? .14f : .65f) : 0;
        }
        return;
    }
    if (HandlingPhase != 2)
        return;
    const float T = HandlingTime - HandlingStartTime;
    if (!Launch)
    {
        if (HandbrakeTest && T > .45f && T < 1.65f)
            Handbrake = 1.f;
        else
            Handbrake = 0.f;
        if (T > 1.65f)
            SteeringTarget = 0.f;
    }
    float Slip = 0;
    int Locked = 0;
    int Wet = 0;
    for (int I = 0; I < 4; ++I)
    {
        const auto& W = WheelStates[I];
        Wet += W.bWet ? 1 : 0;
        if (WheelDriveShare(I) > 0)
            Slip = FMath::Max(Slip, FMath::Abs(W.Slip));
        if (I >= 2 && W.bWheelLocked)
            ++Locked;
        const float Limit = W.SurfaceMu * W.LoadN;
        const float Mag = FMath::Sqrt(W.LongitudinalN * W.LongitudinalN + W.LateralN * W.LateralN);
        if (Limit > 1.f)
            HandlingMaxGrip = FMath::Max(HandlingMaxGrip, Mag / Limit);
    }
    HandlingWet = FMath::Max(HandlingWet, Wet);
    HandlingPeakSlip = FMath::Max(HandlingPeakSlip, Slip);
    HandlingMinRPM = FMath::Min(HandlingMinRPM, EngineRPM);
    HandlingRearLock += Locked * Dt;
    HandlingPeakBeta = FMath::Max(HandlingPeakBeta, FMath::Abs(SideSlipDeg));
    HandlingPeakHeading =
        FMath::Max(HandlingPeakHeading,
                   FMath::Abs(FMath::FindDeltaAngleDegrees(HandlingStartYaw, GetActorRotation().Yaw)));
    HandlingPeakYaw = FMath::Max(HandlingPeakYaw, FMath::Abs(ActualYawRate));
    if (bESCActive)
        HandlingESCSecs += Dt;
    if (bABSActive)
        HandlingABSSecs += Dt;
    if (T >= HandlingNext)
    {
        HandlingCsv += FString::Printf(TEXT("%.3f,%.3f,%.1f,%d,%.3f,%.3f,%.1f,%.4f,%.3f,%.3f,%d,%d,%d,%.3f"),
                                       T, SpeedKmh, EngineRPM, Gear, Throttle, ClutchEngagement,
                                       ClutchTorqueNm, ActualYawRate, SideSlipDeg,
                                       FMath::FindDeltaAngleDegrees(HandlingStartYaw, GetActorRotation().Yaw),
                                       bABSActive, bESCActive, ESCWheel, ParkingBrakeAmount);
        for (auto& W : WheelStates)
            HandlingCsv += FString::Printf(TEXT(",%.4f"), W.Slip);
        for (auto& W : WheelStates)
            HandlingCsv += FString::Printf(TEXT(",%.3f"), W.AngularSpeedRadS);
        for (auto& W : WheelStates)
            HandlingCsv += FString::Printf(TEXT(",%.2f"), W.LongitudinalN);
        for (auto& W : WheelStates)
            HandlingCsv += FString::Printf(TEXT(",%.2f"), W.LateralN);
        HandlingCsv += TEXT("\n");
        HandlingNext += .05f;
    }
    if (T >= 3.f)
    {
        const bool GoodGrip = HandlingMaxGrip <= 1.002f;
        const bool Good =
            GoodGrip && (Launch ? (HandlingStartRPM >= 6100.f && HandlingPeakSlip > .3f && SpeedKmh > 5.f &&
                                   bEngineRunning)
                                : (HandlingWet == 4 && (!HandbrakeTest || HandlingRearLock > .1f) &&
                                   (HandlingKind != 2 || HandlingPeakHeading < 3.f)));
        const FString R = FString::Printf(
            TEXT(
                "{\n \"status\":\"%s\",\"kind\":%d,\"esc_enabled\":%d,\"start_rpm\":%.1f,\"minimum_rpm\":%.1f,\"final_rpm\":%.1f,\"final_speed_kmh\":%.3f,\"peak_driven_slip\":%.4f,\"max_friction_usage\":%.5f,\"rear_locked_wheel_s\":%.3f,\"peak_beta_deg\":%.3f,\"peak_heading_deg\":%.3f,\"peak_yaw_rad_s\":%.4f,\"esc_active_s\":%.3f,\"abs_active_s\":%.3f,\"wet_contacts\":%d,\"engine_running\":%d\n}\n"),
            Good ? TEXT("PASS") : TEXT("FAIL"), HandlingKind, bESCEnabled, HandlingStartRPM, HandlingMinRPM,
            EngineRPM, SpeedKmh, HandlingPeakSlip, HandlingMaxGrip, HandlingRearLock, HandlingPeakBeta,
            HandlingPeakHeading, HandlingPeakYaw, HandlingESCSecs, HandlingABSSecs, HandlingWet,
            bEngineRunning);
        const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
        const FString N = FString::Printf(TEXT("Handling_%d_ESC%d"), HandlingKind, bESCEnabled);
        FFileHelper::SaveStringToFile(R, *(Dir / (N + TEXT(".json"))),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FFileHelper::SaveStringToFile(HandlingCsv, *(Dir / (N + TEXT(".csv"))),
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_HANDLING_TEST %s"), *R);
        HandlingPhase = 3;
        FPlatformMisc::RequestExit(false);
    }
}

// проверка признаков скольжения
void ASchoolVehiclePawn::RunTireFeedbackTests()
{
    FSchoolTireFeedback S;
    S.bGrounded = true;
    S.LoadN = 3000;
    S.SpeedKmh = 9;
    S.LongMS = 2.3f;
    S.SideMS = 0.15f;
    S.SlipMS = -0.08f;
    S.SlipRatio = -0.035f;
    S.SlipAngleDeg = 3.7f;
    S.Grip = 0.25f;
    const bool Parking = ClassifySchoolTire(S).Skid == 0;
    S.SpeedKmh = 24;
    S.LongMS = 6.0f;
    S.SideMS = 1.38f;
    S.SlipMS = -0.65f;
    S.SlipRatio = -0.108f;
    S.SlipAngleDeg = 13.f;
    S.Grip = 1.f;
    const bool FullLockScrub = ClassifySchoolTire(S).Skid == 0;
    S.SpeedKmh = 10;
    S.LongMS = 2.5f;
    S.SideMS = 0.25f;
    S.SlipMS = 0.15f;
    S.SlipRatio = 0.06f;
    S.SlipAngleDeg = 5.7f;
    S.Grip = .7f;
    S.bWet = true;
    const bool WetParking = ClassifySchoolTire(S).Skid == 0;
    S.SpeedKmh = 20;
    S.LongMS = 4.2f;
    S.SideMS = -2.4f;
    S.SlipMS = .08f;
    S.SlipRatio = .019f;
    S.SlipAngleDeg = -29.7f;
    S.Grip = 1.f;
    const float WetSlide = ClassifySchoolTire(S).Skid;
    S.bWet = false;
    S.SpeedKmh = 5;
    S.LongMS = 1.3f;
    S.SideMS = .1f;
    S.SlipMS = 3.f;
    S.SlipRatio = 2.3f;
    S.SlipAngleDeg = 4.f;
    S.bSpin = true;
    S.bDriven = true;
    const float Spin = ClassifySchoolTire(S).DriveSlip;
    S.bSpin = false;
    S.bDriven = false;
    S.bLocked = true;
    S.bWet = true;
    S.SpeedKmh = 10;
    S.LongMS = 2.5f;
    S.SlipMS = -2.5f;
    S.SlipRatio = -1;
    const float Lock = ClassifySchoolTire(S).Skid;
    S.bGrounded = false;
    const bool Air = ClassifySchoolTire(S).Skid == 0;
    S.bGrounded = true;
    S.LoadN = 100;
    const bool Unloaded = ClassifySchoolTire(S).Skid == 0;
    FSchoolFeedback F;
    FSchoolFeedbackSample P;
    P.bRunning = true;
    P.Speed = 25;
    for (int I = 0; I < 4; ++I)
        P.Loads[I] = 3065.f;
    F.Advance(1.f / 60.f, P);
    P.Skid = WetSlide;
    for (int I = 0; I < 60; ++I)
        F.Advance(1.f / 60.f, P);
    float L = 0, H = 0;
    F.GetOutput(L, H);
    const bool RealCue = H > 0.01f;
    P.Skid = 0;
    P.Speed = 10;
    for (int I = 0; I < 20; ++I)
        F.Advance(1.f / 60.f, P);
    F.GetOutput(L, H);
    const bool Release = H == 0 && F.SkidLevel == 0;
    P.ABS = 1.f;
    for (int I = 0; I < 30; ++I)
        F.Advance(1.f / 60.f, P);
    F.GetOutput(L, H);
    const bool ABSCue = H > 0.01f;
    const bool Pass = Parking && FullLockScrub && WetParking && WetSlide > 0.2f && Spin > 0.2f &&
                      Lock > 0.2f && Air && Unloaded && RealCue && Release && ABSCue;
    const FString R = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"dry_parking_silent\":%d,\"dry_full_lock_scrub_silent\":%d,\"wet_parking_silent\":%d,\"wet_slide_cue\":%.5f,\"launch_spin_cue\":%.5f,\"locked_wheel_cue\":%.5f,\"airborne_silent\":%d,\"unloaded_silent\":%d,\"actual_slide_feedback\":%d,\"release_to_zero\":%d,\"abs_preserved\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Parking, FullLockScrub, WetParking, WetSlide, Spin, Lock, Air,
        Unloaded, RealCue, Release, ABSCue);
    FFileHelper::SaveStringToFile(
        R, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/TireFeedbackUnit.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_TIRE_FEEDBACK_UNIT %s"), *R);
    FPlatformMisc::RequestExit(false);
}

// проверка обратной связи при парковке
void ASchoolVehiclePawn::UpdateParkingFeedbackTest(float Dt)
{
    HandlingTime += Dt;
    const bool Wet = HandlingKind >= 8;
    const float Target = HandlingKind == 5 || HandlingKind == 8   ? 7.f
                         : HandlingKind == 6 || HandlingKind == 9 ? 11.f
                                                                  : 15.f;
    const float Direction = HandlingKind % 2 == 0 ? 1.f : -1.f;
    if (HandlingPhase == 0)
    {
        ResetCar(FTransform(FRotator::ZeroRotator, FVector(Wet ? 23500 : -10500, Wet ? -900 : -7200, 85)));
        Gear = 1;
        bAutomaticClutch = true;
        GasTarget = BrakeTarget = SteeringTarget = Handbrake = 0;
        HandlingPhase = 1;
        return;
    }
    if (HandlingTime < 2.f)
        return;
    const float T = HandlingTime - 2.f;
    Gear = 1;
    SteeringTarget = Direction;
    BrakeTarget = 0;
    Handbrake = 0;
    GasTarget = FMath::Clamp(.14f + .065f * (Target - SpeedKmh), 0.f, .40f);
    if (T >= 3.f && SpeedKmh > Target - 3.f && SpeedKmh < Target + 3.f)
    {
        ++ParkingSampleCount;
        if (Feedback.SkidLevel > .012f)
            ParkingSkidSeconds += Dt;
        ParkingPeakSkid = FMath::Max(ParkingPeakSkid, Feedback.SkidLevel);
        ParkingPeakAngle = FMath::Max(
            ParkingPeakAngle, FMath::Max(FMath::Abs(WheelSteeringDeg(0)), FMath::Abs(WheelSteeringDeg(1))));
        bool AllWet = true;
        for (const auto& W : WheelStates)
        {
            AllWet &= W.bWet;
            if (W.bWheelSpin || W.bWheelLocked)
                ParkingTrueSlipFrames++;
        }
        if (AllWet)
            ++ParkingWetFrames;
    }
    if (T >= 10.f)
    {
        const bool Pass = ParkingSampleCount >= 60 && ParkingSkidSeconds < 0.1f &&
                          ParkingTrueSlipFrames == 0 && ParkingPeakAngle > 25.f &&
                          (!Wet || ParkingWetFrames == ParkingSampleCount);
        const FString R = FString::Printf(
            TEXT(
                "{\"status\":\"%s\",\"kind\":%d,\"target_kmh\":%.1f,\"wet\":%d,\"evaluated_frames\":%d,\"skid_s\":%.4f,\"peak_skid\":%.5f,\"peak_wheel_angle_deg\":%.3f,\"spin_lock_wheel_frames\":%d,\"all_wet_frames\":%d,\"final_speed_kmh\":%.3f}\n"),
            Pass ? TEXT("PASS") : TEXT("FAIL"), HandlingKind, Target, Wet, ParkingSampleCount,
            ParkingSkidSeconds, ParkingPeakSkid, ParkingPeakAngle, ParkingTrueSlipFrames, ParkingWetFrames,
            SpeedKmh);
        const FString Name = FString::Printf(TEXT("Parking_%d.json"), HandlingKind);
        FFileHelper::SaveStringToFile(R,
                                      *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29") / Name));
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_PARKING_FEEDBACK %s"), *R);
        FPlatformMisc::RequestExit(false);
    }
}

// проверка удержания тормоза в меню и теории
void ASchoolVehiclePawn::RunBrakeTransitionTest()
{
    int32 Tests=0, Failures=0;
    auto Check=[&](bool Ok,const TCHAR* Name)
    {
        ++Tests;
        if(!Ok) ++Failures;
        UE_LOG(LogTemp,Display,TEXT("SCHOOL_BRAKE_TRANSITION %s %s"),Name,Ok?TEXT("PASS"):TEXT("FAIL"));
    };
    bLessonSelectorOpen=true;
    ApplyMenuControlHold(NeedsMenuControlHold());
    Check(BrakeTarget==1.f && NativeBrake==0.f,TEXT("menu_holds_vehicle"));
    bLessonSelectorOpen=false;
    Theory.bOpen=true;
    ApplyMenuControlHold(NeedsMenuControlHold());
    Check(BrakeTarget==1.f,TEXT("theory_holds_vehicle"));
    ResetCar(GetActorTransform());
    Theory.bOpen=false;
    bParkingBrakeLatched=true;
    ParkingBrakeAmount=1.f;
    ApplyMenuControlHold(NeedsMenuControlHold());
    Check(BrakeTarget==0.f && Brake==0.f,TEXT("theory_to_attempt_no_service_brake"));
    Check(bParkingBrakeLatched && ParkingBrakeAmount==1.f,TEXT("parking_brake_preserved"));
    ToggleParkingBrake();
    for(int32 I=0;I<12;++I) UpdateBrakes(1.f/60.f);
    Check(!bParkingBrakeLatched && ParkingBrakeAmount==0.f,TEXT("parking_brake_toggle_releases"));
    bAutomaticClutch=true;
    bWaitPadPedals=false;
    RoutePadPedals(.75f,false);
    Check(FMath::IsNearlyEqual(FMath::Max(BrakeTarget,NativeBrake),.75f),TEXT("automatic_pad_brake"));
    RoutePadPedals(0.f,false);
    Check(FMath::Max(BrakeTarget,NativeBrake)==0.f,TEXT("automatic_pad_release"));
    bAutomaticClutch=false;
    RoutePadPedals(.8f,true);
    Check(NativeBrake==1.f && FMath::IsNearlyEqual(NativeClutch,.8f),TEXT("manual_pad_brake_clutch"));
    RoutePadPedals(0.f,false);
    Check(FMath::Max(BrakeTarget,NativeBrake)==0.f,TEXT("manual_pad_release"));
    SampleKeyboardBrake(true);
    Check(BrakeTarget==1.f,TEXT("keyboard_press"));
    SampleKeyboardBrake(false);
    Check(BrakeTarget==0.f,TEXT("keyboard_release"));
    bLessonSelectorOpen=true;
    ApplyMenuControlHold(NeedsMenuControlHold());
    bLessonSelectorOpen=false;
    ApplyMenuControlHold(NeedsMenuControlHold(),true);
    Check(BrakeTarget==1.f,TEXT("held_keyboard_brake_preserved_on_resume"));
    SampleKeyboardBrake(false);
    Check(FMath::Max(BrakeTarget,NativeBrake)==0.f,TEXT("resume_releases_when_key_up"));
    ApplyMenuControlHold(true);
    SampleKeyboardBrake(false);
    Check(BrakeTarget==0.f,TEXT("manual_frame_clears_stale_menu_brake"));
    GasTarget=1.f; Clutch=1.f; Handbrake=1.f; NativeHandbrake=1.f;
    ApplyMenuControlHold(false);
    Check(GasTarget==0.f && Clutch==0.f && Handbrake==0.f && NativeHandbrake==0.f,
          TEXT("attempt_resets_transient_controls"));

    // проверяем первый шаг нажатия удержание и отпускание педалей
    constexpr float PedalStep = 1.f / 60.f;
    Throttle = Brake = 0.f;
    GasInput(FInputActionValue(1.f));
    SampleKeyboardBrake(true);
    UpdatePedalInputs(PedalStep);
    Check(Throttle > 0.f && Throttle < .035f && Brake > 0.f && Brake < .06f,
          TEXT("keyboard_pedals_start_gradually"));
    for (int32 I = 0; I < 35; ++I)
        UpdatePedalInputs(PedalStep);
    Check(Throttle == 1.f && Brake == 1.f, TEXT("held_keyboard_pedals_reach_full_force"));
    GasInput(FInputActionValue(0.f));
    SampleKeyboardBrake(false);
    for (int32 I = 0; I < 18; ++I)
        UpdatePedalInputs(PedalStep);
    Check(Throttle == 0.f && Brake == 0.f, TEXT("released_keyboard_pedals_reach_zero"));

    // геймпад может подать усилие даже когда зажаты клавиши
    GasInput(FInputActionValue(1.f));
    SampleKeyboardBrake(true);
    NativeGas = NativeBrake = .5f;
    UpdatePedalInputs(PedalStep);
    Check(FMath::IsNearlyEqual(Throttle, 3.5f * PedalStep) && FMath::IsNearlyEqual(Brake, 6.f * PedalStep),
          TEXT("pad_pedals_keep_response_with_keyboard_held"));
    Brake = 0.f;
    ApplyMenuControlHold(true, true);
    UpdatePedalInputs(PedalStep);
    Check(FMath::IsNearlyEqual(Brake, 6.f * PedalStep), TEXT("menu_brake_keeps_response"));

    // повторяем нагрузку и моменты колёс из свободного заезда
    DriveMode = ESchoolDriveMode::RWD;
    Gear = 1;
    Throttle = .5843f;
    Brake = .07059f;
    ParkingBrakeAmount = 0.f;
    auto SolveContact = [&](int32 Wheel, float Drive, float Braking, float Speed, float Spin, float Load)
    {
        FSchoolTireContact Contact;
        Contact.Forward = FVector::ForwardVector;
        Contact.Side = FVector::RightVector;
        Contact.LongMS = Speed;
        Contact.DriveNm = Drive;
        Contact.BrakeNm = Braking;
        FSchoolWheelState State;
        State.bGrounded = true;
        State.SurfaceMu = .95f;
        State.LoadN = Load;
        State.AngularSpeedRadS = Spin;
        FSchoolABSChannel Channel;
        SolveTire(Wheel, Contact, .32f, 0.f, 1.f / 60.f, State, Channel);
        return State;
    };
    const auto Forward = SolveContact(2, 584.16f, 84.71f, 0.f, 0.f, 3087.68f);
    const auto Reverse = SolveContact(2, -584.16f, 84.71f, 0.f, 0.f, 3087.68f);
    const auto Held = SolveContact(2, 584.16f, 1200.f, 0.f, 0.f, 3087.68f);
    const auto Coasting = SolveContact(0, 0.f, 211.76f, 1.0994f, 36.8716f, 3604.91f);
    Check(Forward.AngularSpeedRadS > 0.f && Forward.LongitudinalN > 100.f, TEXT("light_brake_allows_drive"));
    Check(Reverse.AngularSpeedRadS < 0.f && Reverse.LongitudinalN < -100.f, TEXT("light_brake_allows_reverse"));
    Check(FMath::IsNearlyZero(Held.AngularSpeedRadS), TEXT("strong_brake_holds_drive"));
    Check(Coasting.AngularSpeedRadS >= 0.f && Coasting.AngularSpeedRadS < 36.8716f,
          TEXT("braked_free_wheel_slows"));

    // проверяем автосцепление при двух нажатых педалях
    bAutomaticClutch = bEngineRunning = true;
    Clutch = NativeClutch = FilteredShaftOmega = GearShiftRemaining = 0.f;
    EngineRPM = 1400.f;
    auto Coupling = [&](float Gas, float FootBrake)
    {
        Throttle = Gas;
        Brake = FootBrake;
        ClutchEngagement = 0.f;
        return UpdateClutch(1.f / 60.f, GearRatio() * FinalDrive);
    };
    Check(Coupling(.47f, .18f) > 0.f, TEXT("auto_clutch_pulls_with_light_brake"));
    Check(Coupling(.47f, 1.f) == 0.f, TEXT("auto_clutch_opens_with_full_brake"));
    Check(Coupling(0.f, .18f) == 0.f, TEXT("auto_clutch_opens_on_stop"));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_PEDAL_CONTACT front_rad_s=%.4f rear_rad_s=%.4f rear_n=%.2f reverse_n=%.2f held_rad_s=%.4f"),
           Coasting.AngularSpeedRadS, Forward.AngularSpeedRadS, Forward.LongitudinalN,
           Reverse.LongitudinalN, Held.AngularSpeedRadS);
    const FString Dir=FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage31");
    IFileManager::Get().MakeDirectory(*Dir,true);
    const FString Report=FString::Printf(TEXT("{\"status\":\"%s\",\"tests\":%d,\"failed\":%d}\n"),
        Failures?TEXT("FAIL"):TEXT("PASS"),Tests,Failures);
    FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("BrakeTransitionReport.json")));
    UE_LOG(LogTemp,Display,TEXT("SCHOOL_BRAKE_TRANSITION_REPORT %s"),*Report);
    FPlatformMisc::RequestExit(false);
}
