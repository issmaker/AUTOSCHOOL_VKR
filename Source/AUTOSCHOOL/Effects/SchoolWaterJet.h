// отдельная струя воды для мокрых участков
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SchoolWaterJet.generated.h"

class UArrowComponent;
class USchoolEffectsComponent;

UCLASS(Blueprintable, BlueprintType, Placeable, meta = (DisplayName = "School Water Jet"))
class AUTOSCHOOL_API ASchoolWaterJet : public AActor
{
    GENERATED_BODY()

  public:
    ASchoolWaterJet();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
    bool bSprayEnabled = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water",
              meta = (ClampMin = "0", ClampMax = "20", UIMin = "0", UIMax = "6", Units = "s"))
    float Interval = 2.8f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water",
              meta = (ClampMin = "0.1", ClampMax = "20", UIMin = "0.2", UIMax = "5", Units = "s"))
    float Duration = 1.65f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water",
              meta = (ClampMin = "250", ClampMax = "900", UIMin = "350", UIMax = "800", Units = "cm/s"))
    float Speed = 590.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water",
              meta = (ClampMin = "0.1", ClampMax = "1.5", UIMin = "0.2", UIMax = "1.5"))
    float Intensity = 1.f;

  private:
    UPROPERTY(VisibleAnywhere, Category = "Water")
    TObjectPtr<USchoolEffectsComponent> Spray;

#if WITH_EDITORONLY_DATA
    UPROPERTY()
    TObjectPtr<UArrowComponent> Direction;
#endif
};
