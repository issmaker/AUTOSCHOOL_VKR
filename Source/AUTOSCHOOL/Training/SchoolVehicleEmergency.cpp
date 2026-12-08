// контраварийное упражнение
// боковой импульс задней оси
#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"

void ASchoolVehiclePawn::ApplyEmergencyKick()
{
    if (!Lesson.IsEmergency())
        return;

    // забираем команду один раз
    const float KickMS = Lesson.PendingKickMS;
    Lesson.PendingKickMS = 0.f;
    if (FMath::IsNearlyZero(KickMS))
        return;

    // импульс в центре задней оси
    const FVector RearLocal = (WheelMountsCm[2] + WheelMountsCm[3]) * .5;
    const FVector Rear = Chassis->GetComponentTransform().TransformPosition(RearLocal);
    const FVector Impulse = Chassis->GetRightVector() * MassKg * KickMS * 100.f;
    Chassis->AddImpulseAtLocation(Impulse, Rear);
}

// видимость учебного препятствия
void ASchoolVehiclePawn::ResetEmergencyVisuals()
{
    if (IsValid(EmergencyObstacle))
        EmergencyObstacle->SetActorHiddenInGame(bObstacleWasHidden);
    EmergencyObstacle = nullptr;
}

void ASchoolVehiclePawn::InitEmergencyVisuals()
{
    if (Lesson.Zone != 7)
        return;
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("SchoolEmergencyObstacle")))
        {
            EmergencyObstacle = *It;
            bObstacleWasHidden = EmergencyObstacle->IsHidden();
            EmergencyObstacle->SetActorHiddenInGame(true);
            break;
        }
}

void ASchoolVehiclePawn::UpdateEmergencyVisuals()
{
    if (IsValid(EmergencyObstacle))
        EmergencyObstacle->SetActorHiddenInGame(!Lesson.Emergency.HazardShown);
}
