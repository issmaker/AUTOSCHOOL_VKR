#pragma once

#include "CoreMinimal.h"

namespace SchoolVehiclePaints
{
struct FPaint
{
    const TCHAR* Name;
    const TCHAR* AssetName;
    FColor Swatch;
};

inline const FPaint Presets[] = {
    {TEXT("Бирюзовый"), TEXT("MI_M5_Paint_Original"), FColor(0, 116, 116)},
    {TEXT("Чёрный"), TEXT("MI_M5_Paint_Black"), FColor(24, 28, 34)},
    {TEXT("Стальной"), TEXT("MI_M5_Paint_Steel"), FColor(133, 139, 145)},
    {TEXT("Тёмно-синий"), TEXT("MI_M5_Paint_MidnightBlue"), FColor(18, 38, 68)},
    {TEXT("Бордовый"), TEXT("MI_M5_Paint_Burgundy"), FColor(89, 24, 42)},
};

inline constexpr int32 Count = UE_ARRAY_COUNT(Presets);
}
