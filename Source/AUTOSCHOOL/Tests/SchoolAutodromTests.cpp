// проверяем контакт колёс с дорогой в учебных зонах

#include "Vehicle/SchoolVehiclePawn.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::CheckAutodromContacts()
{
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(SchoolMapCheck), true, this);
    FString Report = TEXT(
        "zone,x_cm,y_cm,z_cm,yaw_deg,contacts,grass,concrete,wet,min_ground_cm,max_ground_cm,clearance_cm\n");

    // проверяем четыре места установки колёс, не перемещая автомобиль
    for (int32 Zone = 1; Zone <= 9; ++Zone)
    {
        const FName Tag(*FString::Printf(TEXT("VehicleTestZone%d"), Zone));
        for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
        {
            if (!It->ActorHasTag(Tag))
                continue;

            const FTransform Pose = It->GetActorTransform();
            int32 Contacts = 0, Grass = 0, Concrete = 0, Wet = 0;
            double MinZ = 1e6, MaxZ = -1e6;

            for (int32 I = 0; I < WheelMountsCm.Num(); ++I)
            {
                const FVector P = Pose.TransformPosition(WheelMountsCm[I]);
                FHitResult Hit;
                const bool bHit = GetWorld()->LineTraceSingleByChannel(
                    Hit, P + FVector(0, 0, 300), P - FVector(0, 0, 350), ECC_Visibility, Params);

                UpdateWheelSurface(I, Hit, bHit);
                if (!bHit || Hit.ImpactNormal.Z < .5f)
                    continue;

                ++Contacts;
                Grass += FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, .55f);
                Concrete += FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, .80f);
                Wet += WheelStates[I].bWet;
                MinZ = FMath::Min(MinZ, Hit.ImpactPoint.Z);
                MaxZ = FMath::Max(MaxZ, Hit.ImpactPoint.Z);
            }

            const FVector P = Pose.GetLocation();
            Report += FString::Printf(TEXT("%d,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%d,%.3f,%.3f,%.3f\n"), Zone, P.X,
                                      P.Y, P.Z, Pose.Rotator().Yaw, Contacts, Grass, Concrete, Wet, MinZ,
                                      MaxZ, P.Z - MaxZ);
            break;
        }
    }

    // проверяем возможные подъезды к перпендикулярной парковке
    // данные нужны только для выбора стартовой позиции на этой карте
    FString Candidates = TEXT("x_cm,y_cm,yaw_deg,contacts,dry_asphalt,min_z,max_z\n");
    for (int32 X = 600; X <= 2000; X += 200)
    {
        for (int32 Y = 1400; Y <= 3400; Y += 200)
        {
            for (float Yaw : {0.f, 90.f})
            {
                const FTransform Pose(FRotator(0, Yaw, 0), FVector(X, Y, 65));
                int32 Contacts = 0, Asphalt = 0;
                double MinZ = 1e6, MaxZ = -1e6;
                for (int32 I = 0; I < WheelMountsCm.Num(); ++I)
                {
                    const FVector P = Pose.TransformPosition(WheelMountsCm[I]);
                    FHitResult Hit;
                    if (!GetWorld()->LineTraceSingleByChannel(
                            Hit, P + FVector(0, 0, 250), P - FVector(0, 0, 200), ECC_Visibility, Params) ||
                        Hit.ImpactNormal.Z < .9f)
                        continue;
                    ++Contacts;
                    UpdateWheelSurface(I, Hit, true);
                    Asphalt += !WheelStates[I].bWet && FMath::IsNearlyEqual(WheelStates[I].SurfaceMu, GripMu);
                    MinZ = FMath::Min(MinZ, Hit.ImpactPoint.Z);
                    MaxZ = FMath::Max(MaxZ, Hit.ImpactPoint.Z);
                }
                Candidates += FString::Printf(TEXT("%d,%d,%.0f,%d,%d,%.3f,%.3f\n"), X, Y, Yaw, Contacts,
                                              Asphalt, MinZ, MaxZ);
            }
        }
    }

    // отдельные точки поверхности взяты из отчёта подготовки карты
    const FVector Samples[] = {FVector(166.6667, 4466.6667, -2),
                               FVector(805.801, -857.1241, 0),
                               FVector(10136.6524, -10155.2999, 1.95343),
                               FVector(3266.6667, -3240, 51.48315),
                               FVector(-2000, 12700, 7),
                               FVector(23500, 200, -2),
                               FVector(23700, 9700, -2)};
    FString Surfaces = TEXT("sample,x_cm,y_cm,hit,z_cm,mu,wet\n");
    for (int32 I = 0; I < UE_ARRAY_COUNT(Samples); ++I)
    {
        FHitResult Hit;
        const FVector P = Samples[I];
        const bool bHit = GetWorld()->LineTraceSingleByChannel(
            Hit, P + FVector(0, 0, 200), P - FVector(0, 0, 150), ECC_Visibility, Params);
        UpdateWheelSurface(0, Hit, bHit);
        Surfaces += FString::Printf(TEXT("%d,%.3f,%.3f,%d,%.3f,%.3f,%d\n"), I, P.X, P.Y, bHit,
                                    Hit.ImpactPoint.Z, WheelStates[0].SurfaceMu, WheelStates[0].bWet);
    }
    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
    FFileHelper::SaveStringToFile(Candidates, *(Dir / TEXT("ParkingStartCandidates.csv")));
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("ZoneContacts.csv")));
    FFileHelper::SaveStringToFile(Surfaces, *(Dir / TEXT("SurfaceContacts.csv")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_AUTODROM_CONTACTS complete"));
    FPlatformMisc::RequestExit(false);
}
