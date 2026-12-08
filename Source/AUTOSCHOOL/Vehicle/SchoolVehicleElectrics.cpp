// свет, поворотники, ремень и состояния оборудования

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
enum ELightSlot { Low, High, FrontLeft, FrontRight, TurnLeft, TurnRight, TailBrake, Reverse, SlotCount };
const TCHAR* const MaterialSlots[SlotCount] = {
    TEXT("M5LinzSvetBlizniy"), TEXT("M5LinzSvetDalniy_DO_IT"),
    TEXT("M5LinzSvetBlizniy_but_its_also_a_turn_signal_left"),
    TEXT("M5LinzSvetBlizniy_but_its_also_a_turn_signal_right"), TEXT("left_povorotnik"),
    TEXT("right_povorotnik"), TEXT("red_zad_fari_svet_and_brake"), TEXT("revers_light")};
const FLinearColor White(.86f, .94f, 1.f);
const FLinearColor Amber(1.f, .23f, .008f);
const FLinearColor Red(1.f, .012f, .007f);
const FLinearColor BrakeRed(1.f, .045f, .022f);
constexpr float LowBeamBrightness = 28.f;
constexpr float HighBeamBrightness = 44.f;
constexpr float TailBrightness = 19.f;
constexpr float BrakeBrightness = 2.f * TailBrightness;
}

void ASchoolVehiclePawn::ToggleBelt()
{
    bBeltFastened = !bBeltFastened;
}

void ASchoolVehiclePawn::ToggleHeadlights()
{
    bHeadlights = !bHeadlights;
    if (!bHeadlights)
        bHighBeam = false;
}

void ASchoolVehiclePawn::ToggleHighBeam()
{
    bHighBeam = !bHighBeam;
    if (bHighBeam)
        bHeadlights = true;
}

void ASchoolVehiclePawn::UpdatePadLightButton(bool bPressed, float Dt)
{
    constexpr float HoldSeconds = .45f;
    if (!bPressed)
    {
        if (PadLightHold > 0.f && PadLightHold < HoldSeconds)
            ToggleHeadlights();
        PadLightHold = 0.f;
        return;
    }
    const float Previous = PadLightHold;
    PadLightHold += Dt;
    if (Previous < HoldSeconds && PadLightHold >= HoldSeconds)
        ToggleHighBeam();
}

void ASchoolVehiclePawn::ToggleLeftSignal()
{
    TurnSignal = TurnSignal == -1 ? 0 : -1;
    BlinkTime = 0.f;
}

void ASchoolVehiclePawn::ToggleRightSignal()
{
    TurnSignal = TurnSignal == 1 ? 0 : 1;
    BlinkTime = 0.f;
}

void ASchoolVehiclePawn::InitM5Lights()
{
    LampMaterials.Reset(SlotCount);
    for (const TCHAR* Name : MaterialSlots)
    {
        const int32 Slot = Body->GetMaterialIndex(FName(Name));
        if (Slot == INDEX_NONE)
            UE_LOG(LogTemp, Error, TEXT("M5 missing light slot %s"), Name);
        LampMaterials.Add(Slot == INDEX_NONE ? nullptr : Body->CreateDynamicMaterialInstance(Slot));
    }
    LastLampState = INDEX_NONE;
    UpdateLamps(0.f);
}

void ASchoolVehiclePawn::UpdateLamps(float Dt)
{
    if (!bHeadlights)
        bHighBeam = false;
    BlinkTime = FMath::Fmod(BlinkTime + Dt, 0.9f);
    const bool Left = TurnSignal < 0, Right = TurnSignal > 0;
    const bool Flash = (Left || Right) && BlinkTime < .45f;
    const bool Braking = Brake > .05f, Reversing = Gear == -1;
    const int32 State = int32(bHeadlights) | (int32(bHighBeam) << 1) | (int32(Left) << 2) |
                        (int32(Right) << 3) | (int32(Flash) << 4) | (int32(Braking) << 5) |
                        (int32(Reversing) << 6);
    if (State == LastLampState || LampMaterials.Num() != SlotCount)
        return;
    LastLampState = State;
    auto Set = [this](ELightSlot Slot, const FLinearColor& Color, float Strength)
    {
        if (auto* Material = LampMaterials[Slot].Get())
        {
            Material->SetVectorParameterValue(TEXT("LampColor"), Color);
            Material->SetScalarParameterValue(TEXT("LampStrength"), Strength);
        }
    };
    // яркость материалов фар и фонарей при дневном свете
    const float LowStrength = bHeadlights ? LowBeamBrightness : 0.f;
    const float Pulse = Flash ? 18.f : 0.f;
    Set(Low, White, LowStrength);
    Set(High, White, bHighBeam ? HighBeamBrightness : 0.f);
    Set(FrontLeft, Left ? Amber : White, Left ? Pulse : LowStrength);
    Set(FrontRight, Right ? Amber : White, Right ? Pulse : LowStrength);
    Set(TurnLeft, Amber, Left ? Pulse : 0.f);
    Set(TurnRight, Amber, Right ? Pulse : 0.f);
    Set(TailBrake, Braking ? BrakeRed : Red, Braking ? BrakeBrightness : (bHeadlights ? TailBrightness : 0.f));
    Set(Reverse, White, Reversing ? 12.f : 0.f);
}

void ASchoolVehiclePawn::RunM5LightsTest()
{
#if !UE_BUILD_SHIPPING
    int32 Checks = 0, Failed = 0;
    FString Report;
    auto Check = [&](const TCHAR* Name, bool Passed)
    {
        ++Checks;
        Failed += !Passed;
        Report += FString::Printf(TEXT("%s %s\n"), Passed ? TEXT("PASS") : TEXT("FAIL"), Name);
    };
    auto Strength = [&](ELightSlot Slot)
    {
        auto* M = LampMaterials[Slot].Get();
        return M ? M->K2_GetScalarParameterValue(TEXT("LampStrength")) : -1.f;
    };
    Check(TEXT("body and four wheels"), Body->GetStaticMesh() && WheelVisuals.Num() == 4 &&
          WheelVisuals[0]->GetStaticMesh() && WheelVisuals[1]->GetStaticMesh() &&
          WheelVisuals[2]->GetStaticMesh() == WheelVisuals[0]->GetStaticMesh() &&
          WheelVisuals[3]->GetStaticMesh() == WheelVisuals[1]->GetStaticMesh());
    Check(TEXT("all eight authored slots"), !LampMaterials.Contains(nullptr));
    Check(TEXT("no vehicle light components"), FindComponentByClass<ULightComponent>() == nullptr);
    for (FName Name : {FName(TEXT("justred")), FName(TEXT("JustLightTexture"))})
    {
        const int32 I = Body->GetMaterialIndex(Name);
        Check(*Name.ToString(), I != INDEX_NONE && !Cast<UMaterialInstanceDynamic>(Body->GetMaterial(I)));
    }
    Check(TEXT("lights off"), Strength(Low) == 0.f && Strength(TailBrake) == 0.f);
    ToggleHeadlights(); UpdateLamps(0.f);
    const float RegularTailStrength = Strength(TailBrake);
    Check(TEXT("low beam and tails"), Strength(Low) == LowBeamBrightness && Strength(FrontRight) == LowBeamBrightness &&
          RegularTailStrength == TailBrightness && Strength(High) == 0.f);
    ToggleLeftSignal(); UpdateLamps(0.f);
    Check(TEXT("left amber pulse"), Strength(FrontLeft) == 18.f && Strength(TurnLeft) == 18.f &&
          LampMaterials[FrontLeft] && LampMaterials[FrontLeft]->K2_GetVectorParameterValue(TEXT("LampColor")).Equals(Amber));
    UpdateLamps(.5f);
    Check(TEXT("left dark gap"), Strength(FrontLeft) == 0 && Strength(TurnLeft) == 0 &&
          Strength(FrontRight) == LowBeamBrightness && Strength(Low) == LowBeamBrightness);
    ToggleRightSignal(); UpdateLamps(0.f);
    Check(TEXT("change sides"), Strength(TurnRight) == 18.f && Strength(TurnLeft) == 0 &&
          Strength(FrontLeft) == LowBeamBrightness && Strength(FrontRight) == 18.f);
    ToggleRightSignal(); UpdateLamps(0.f);
    Check(TEXT("white restored"), Strength(FrontRight) == LowBeamBrightness);
    ToggleHighBeam(); UpdateLamps(0.f);
    Check(TEXT("high beam brighter than low"), Strength(Low) == LowBeamBrightness &&
          Strength(High) == HighBeamBrightness && Strength(High) > Strength(Low));
    Brake = .7f; UpdateLamps(0.f);
    Check(TEXT("stop lights twice as bright as tails"), Strength(TailBrake) == 2.f * RegularTailStrength &&
          LampMaterials[TailBrake] && LampMaterials[TailBrake]->K2_GetVectorParameterValue(TEXT("LampColor")).Equals(BrakeRed));
    Brake = 0.f; UpdateLamps(0.f);
    Check(TEXT("tail brightness and color restored after braking"), Strength(TailBrake) == RegularTailStrength &&
          LampMaterials[TailBrake] && LampMaterials[TailBrake]->K2_GetVectorParameterValue(TEXT("LampColor")).Equals(Red));
    ToggleHeadlights(); Brake = .7f; Gear = -1; UpdateLamps(0.f);
    Check(TEXT("brake and reverse with headlights off"), Strength(TailBrake) == BrakeBrightness && Strength(Reverse) == 12.f &&
          Strength(High) == 0);
    ToggleLeftSignal(); UpdateLamps(0.f);
    Check(TEXT("signals with low beam off"), Strength(FrontLeft) == 18.f && Strength(FrontRight) == 0);
    Report += FString::Printf(TEXT("checks=%d failed=%d\n"), Checks, Failed);
    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/M5F90");
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("RuntimeLights.txt")));
    UE_LOG(LogTemp, Display, TEXT("M5_LIGHT_TEST checks=%d failed=%d"), Checks, Failed);
    FPlatformMisc::RequestExit(false);
#endif
}
