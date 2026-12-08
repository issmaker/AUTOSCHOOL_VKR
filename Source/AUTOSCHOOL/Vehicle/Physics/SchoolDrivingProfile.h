// профиль учебной карты

#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Vehicle/SchoolVehiclePawn.h"
#include "SchoolDrivingProfile.generated.h"

// параметры уровня при создании машины
UCLASS(Blueprintable)

class AUTOSCHOOL_API ASchoolDrivingProfile : public AActor
{
    GENERATED_BODY()
  public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bDiagnostics = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson|Audio") bool bVehicleAudio = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson|Audio",
              meta = (ClampMin = "0", ClampMax = "1"))
    float VehicleAudioVolume = .60f;
    // настройки помощников
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bABS = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bESC = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bTCS = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bSpeedSteeringAssist = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bHaptics = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson") bool bAdaptiveTriggers = true;
    // тип привода и момент двигателя
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson")
    ESchoolDriveMode Drive = ESchoolDriveMode::RWD;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson",
              meta = (ClampMin = "0", ClampMax = "1"))
    float FrontShare = 0.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Driving lesson",
              meta = (ClampMin = "80", ClampMax = "350"))
    float EnginePeakNm = ASchoolVehiclePawn::DefaultPeakTorqueNm;
};
