#include "Effects/SchoolWaterJet.h"

#include "Components/ArrowComponent.h"
#include "Effects/SchoolEffectsComponent.h"

ASchoolWaterJet::ASchoolWaterJet()
{
    PrimaryActorTick.bCanEverTick = false;
    Spray = CreateDefaultSubobject<USchoolEffectsComponent>(TEXT("WaterSpray"));
    SetRootComponent(Spray);

#if WITH_EDITORONLY_DATA
    Direction = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("SprayDirection"));
    if (Direction)
    {
        Direction->SetupAttachment(Spray);
        Direction->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
        Direction->SetArrowColor(FLinearColor(FColor(39, 183, 226)));
        Direction->SetIsVisualizationComponent(true);
        Direction->SetHiddenInGame(true);
    }
#endif
}
