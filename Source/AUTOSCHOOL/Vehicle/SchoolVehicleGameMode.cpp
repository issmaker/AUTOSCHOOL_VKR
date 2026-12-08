// игровой режим, создание автомобиля и подключение HUD

#include "Vehicle/SchoolVehicleGameMode.h"
#include "Vehicle/SchoolVehiclePawn.h"
#include "UI/SchoolVehicleHUD.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "UObject/ConstructorHelpers.h"

ASchoolVehicleGameMode::ASchoolVehicleGameMode()
{
    static ConstructorHelpers::FClassFinder<ASchoolVehiclePawn> CarBlueprint(
        TEXT("/Game/AUTOSCHOOL/Vehicle/Blueprints/BP_SchoolCar"));
    DefaultPawnClass = CarBlueprint.Succeeded() ? CarBlueprint.Class.Get() : ASchoolVehiclePawn::StaticClass();
    HUDClass = ASchoolVehicleHUD::StaticClass();
}

void ASchoolVehicleGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    HUDClass = ASchoolVehicleHUD::StaticClass();
}

// настройки частоты кадров берём из настроек движка и игры
// здесь только проверка фактически загруженных значений, без своего таймера
void ASchoolVehicleGameMode::StartPlay()
{
    Super::StartPlay();
    const auto* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"));
    const auto* FPS = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
    const auto* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_VIDEO_SETTINGS vsync=%d user_vsync=%d maxfps=%.1f"),
           VSync ? VSync->GetInt() : -1, Settings ? int32(Settings->IsVSyncEnabled()) : -1,
           FPS ? FPS->GetFloat() : -1.f);
}
