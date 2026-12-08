// показываем работу помощников рядом с колёсами

#include "UI/SchoolVehicleHUD.h"
#include "UI/SchoolHUDTextLayer.h"
#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"

void ASchoolVehicleHUD::AddWheelAssistLabels(const ASchoolVehiclePawn& Vehicle, const APlayerController& PC,
                                             float Scale, TConstArrayView<FLinearColor> Colors,
                                             TArray<FSchoolHUDLabel>& Labels)
{
    const TCHAR* Names[] = {TEXT("ABS"), TEXT("ESC"), TEXT("TCS")};
    const float LineHeight = FMath::Max(15.f, 22.f * Scale);

    for (int32 I = 0; I < Vehicle.WheelStates.Num(); ++I)
    {
        const auto& Wheel = Vehicle.WheelStates[I];
        if (!Wheel.bGrounded || !Vehicle.WheelVisuals.IsValidIndex(I) || !Vehicle.WheelVisuals[I])
            continue;

        // при снижении тяги подсвечиваем ведущие колёса
        const bool TorqueCut = Vehicle.bTCSActive && Vehicle.TCSTorqueScale < 1.f && Vehicle.WheelDriveShare(I) > 0.f;
        const bool Active[] = {Wheel.bABSActive, Wheel.ESCBrakeNm > 0.f, Wheel.TCSBrakeNm > 0.f || TorqueCut};
        const int32 Count = int32(Active[0]) + int32(Active[1]) + int32(Active[2]);
        if (Count == 0)
            continue;

        const FVector Hub = Vehicle.WheelVisuals[I]->GetComponentLocation();
        const FVector Outside = Vehicle.GetActorRightVector() * (I % 2 ? 42.f : -42.f);
        FVector2D WheelPixel, Position;
        if (!PC.ProjectWorldLocationToScreen(Hub, WheelPixel) || !PC.ProjectWorldLocationToScreen(Hub + Outside, Position))
            continue;

        // при повороте камеры надпись остаётся снаружи колеса
        Position += (Position - WheelPixel).GetSafeNormal() * (20.f * Scale);
        Position.Y -= Count * LineHeight * .5f;
        for (int32 System = 0; System < UE_ARRAY_COUNT(Names); ++System)
        {
            if (!Active[System])
                continue;

            FSchoolHUDLabel& Label = Labels.AddDefaulted_GetRef();
            Label.Text = Names[System];
            Label.Position = Position;
            Label.PixelHeight = FMath::Max(12.f, 18.f * Scale);
            Label.Color = Colors[System];
            Label.Align = 1;
            Label.bBold = true;
            Label.OutlinePixels = 2.f * Scale;
            Position.Y += LineHeight;
        }
    }
}
