// состояние отображения и параметры анимации HUD

#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SchoolVehicleHUD.generated.h"

UCLASS()

class AUTOSCHOOL_API ASchoolVehicleHUD : public AHUD
{
    GENERATED_BODY()
  public:
    virtual void DrawHUD() override;
    UTexture2D* GetTheoryImage(const FString& Name);
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

  private:
    void AddWheelAssistLabels(const class ASchoolVehiclePawn& Vehicle, const APlayerController& PC,
                              float Scale, TConstArrayView<FLinearColor> Colors, TArray<struct FSchoolHUDLabel>& Labels);
    UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> TheoryImages;
    bool bDetailed = true, bFirstDraw = true, bShot = false, bInitialized = false;
    int32 DrawFrames = 0;
    uint64 LastKeyFrame = MAX_uint64;
    float DisplayRPM = 850.f, DisplaySpeed = 0.f;
    float DisplayPedals[3] = {}, DisplayTravel[4] = {}, DisplayLoad[4] = {};
    float AssistEnvelope[3] = {};
    bool bEdgeEffects = true;
    float EngineOffAlpha = 0.f;
    FString LastFeedbackAttempt;
    int32 LastFeedbackProgress = -1, LastFeedbackErrors = 0;
    float LessonSuccessPulse = 0.f, LessonErrorPulse = 0.f;
    FLinearColor EdgeTint = FLinearColor::Transparent;
    TSharedPtr<class SSchoolHUDTextLayer> TextLayer;
};
