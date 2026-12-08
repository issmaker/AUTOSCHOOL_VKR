// показываем дорожную ситуацию с помощью готовых изображений на плоскостях
// и материалы линз светофоров, не добавляем тяжёлые модели участников

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"

void ASchoolVehiclePawn::ResetRoadVisuals()
{
    if (IsValid(RoadHazard))
    {
        RoadHazard->SetActorTransform(RoadHazardOriginal);
        RoadHazard->SetActorHiddenInGame(false);
    }
    RoadHazard = nullptr;

    for (const auto& B : RoadSignals)
        if (B.Component.IsValid() && B.Original.IsValid())
            B.Component->SetMaterial(B.Slot, B.Original.Get());
    RoadSignals.Reset();
    LastSignalState = -1;
}

void ASchoolVehiclePawn::InitRoadVisuals()
{
    const auto* R = CourseRules ? CourseRules->FindRoad(Lesson.Zone, Lesson.Variant) : nullptr;
    if (!R)
        return;

    RoadHazard = R->HazardTemplate;
    if (IsValid(RoadHazard))
    {
        RoadHazardOriginal = RoadHazard->GetActorTransform();
        RoadHazard->SetActorLocationAndRotation(R->HazardStart, FRotator(0, R->HazardYaw, 0));
        RoadHazard->SetActorHiddenInGame(false);
    }

    if (R->SignalGroup)
    {
        for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
        {
            const int32 Group = It->ActorHasTag(TEXT("SchoolSignalEW"))    ? 1
                                : It->ActorHasTag(TEXT("SchoolSignalNS"))  ? 2
                                : It->ActorHasTag(TEXT("SchoolSignalPED")) ? 3
                                                                           : 0;
            if (!Group)
                continue;

            UStaticMeshComponent* C = It->GetStaticMeshComponent();
            for (int32 Slot = 0; Slot < C->GetNumMaterials(); ++Slot)
            {
                auto* Original = C->GetMaterial(Slot);
                if (!Original)
                    continue;
                const FString Name = Original->GetName();
                const int32 Color = Name.EndsWith(TEXT("Red"))     ? 0
                                    : Name.EndsWith(TEXT("Amber")) ? 1
                                    : Name.EndsWith(TEXT("Green")) ? 2
                                                                   : -1;
                if (Color < 0)
                    continue;
                auto* MID = C->CreateDynamicMaterialInstance(Slot, Original);
                if (!MID)
                    continue;
                FSchoolSignalBinding B;
                B.Component = C;
                B.Original = Original;
                B.Dynamic = MID;
                B.Slot = Slot;
                B.Group = Group;
                B.Color = Color;
                RoadSignals.Add(B);
            }
        }
    }

    LastSignalState = -1;
    UpdateRoadVisuals();
}

void ASchoolVehiclePawn::UpdateRoadVisuals()
{
    const auto* R = CourseRules ? CourseRules->FindRoad(Lesson.Zone, Lesson.Variant) : nullptr;
    if (!R)
        return;

    if (IsValid(RoadHazard))
    {
        RoadHazard->SetActorLocation(FMath::Lerp(R->HazardStart, R->HazardEnd, Lesson.RoadHazardAlpha));
        // после освобождения полосы участник уходит из учебной сцены
        RoadHazard->SetActorHiddenInGame(Lesson.RoadHazardAlpha >= 1.f);
    }

    if (!R->SignalGroup)
        return;
    const float ClearTime =
        .5f + FVector::Dist2D(R->HazardStart, R->HazardEnd) / FMath::Max(1.f, R->HazardSpeedCm);
    int32 State = 0;
    if (!Lesson.RoadBlocked)
        State = 3;
    else if (Lesson.RoadActivated && Lesson.RoadClock >= ClearTime + 2.f)
        State = 2;
    else if (Lesson.RoadActivated && Lesson.RoadClock >= ClearTime)
        State = 1;
    if (State == LastSignalState)
        return;

    LastSignalState = State;
    for (const auto& B : RoadSignals)
    {
        int32 On = 0;
        if (B.Group == R->SignalGroup)
            On = State == 3 ? 2 : 0;
        else if (Lesson.Zone == 10 && B.Group != 3)
            On = State == 0 ? 2 : State == 1 ? 1 : 0;
        else if (Lesson.Zone == 11 && B.Group == 3)
            On = State == 0 ? 2 : 0;
        if (B.Dynamic.IsValid())
            B.Dynamic->SetScalarParameterValue(TEXT("LightIntensity"), B.Color == On ? 5000.f : 0.f);
    }
}
