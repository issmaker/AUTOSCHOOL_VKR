// объявление игрового режима учебного автодрома

#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SchoolVehicleGameMode.generated.h"
UCLASS()

class AUTOSCHOOL_API ASchoolVehicleGameMode : public AGameModeBase
{
    GENERATED_BODY()
  public:
    ASchoolVehicleGameMode();
    virtual void StartPlay() override;
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
};
