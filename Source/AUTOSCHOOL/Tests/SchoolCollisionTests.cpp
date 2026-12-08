// проверяем границы препятствий прямо на учебной карте
// проверяем отдельные препятствия лучами и по размеру машины
// для сравнения берём положения машины из прошлых проверок

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::CheckCollisionLayout()
{
    ASchoolCourseRules* Rules = nullptr;
    for (TActorIterator<ASchoolCourseRules> It(GetWorld()); It; ++It)
    {
        Rules = *It;
        break;
    }
    if (!Rules)
    {
        UE_LOG(LogTemp, Error, TEXT("SCHOOL_COLLISION_TEST no course"));
        FPlatformMisc::RequestExit(false);
        return;
    }

    Rules->EnsureInfrastructure();
    int32 Tested = 0, Bad = 0, Zones = 0, Poses = 0, Blocked = 0, Starts = 0;
    FString Report = TEXT("zone,variant,panels,visuals,poses,blocked,start_clear\n");
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SchoolCollisionTest), false, this);

    auto TestBox = [&](UBoxComponent* Box)
    {
        ++Tested;
        const FVector C = Box->GetComponentLocation();
        const FVector Normal = Box->GetRightVector();
        const float D = Box->GetScaledBoxExtent().Y + 100.f;
        FHitResult Hit;
        const bool HitOwn = Box->LineTraceComponent(Hit, C - Normal * D, C + Normal * D, Params);
        const bool Correct = HitOwn && Box->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics &&
                             Box->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Block &&
                             Box->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Ignore;
        Bad += !Correct;
    };
    for (UBoxComponent* Box : Rules->PermanentCollision)
        TestBox(Box);

    FString Data;
    FFileHelper::LoadFileToString(
        Data, *(FPaths::ProjectDir() / TEXT("Source/AUTOSCHOOL/Tests/Fixtures/ParkingPathCandidates.csv")));
    TArray<FString> Rows;
    Data.ParseIntoArrayLines(Rows);
    auto Clear = [&](const FVector& P, float Yaw)
    {
        return !GetWorld()->OverlapBlockingTestByChannel(P, FRotator(0, Yaw, 0).Quaternion(), ECC_PhysicsBody,
                                                         FCollisionShape::MakeBox(SchoolCarGeometry::CollisionExtent()),
                                                         Params);
    };

    for (int32 Zone = 2; Zone <= 11; ++Zone)
    {
        const int32 Count = Rules->LessonVariantCount(Zone);
        for (int32 Variant = 1; Variant <= Count; ++Variant)
        {
            Rules->ActivateCollisionZone(Zone, Variant);
            ++Zones;
            const int32 Panels = Rules->ActiveCollision.Num();
            const int32 Visuals = Rules->BoundaryVisuals->GetInstanceCount();
            const auto* Route = Rules->FindRoute(Zone, Variant);
            const bool RightAngle = Route && Route->IsRightAngle();
            if (!RightAngle)
                Bad += Panels == 0 || Visuals == 0;
            for (UBoxComponent* Box : Rules->ActiveCollision)
                TestBox(Box);

            int32 Checked = 0, Hits = 0;
            for (int32 I = 1; I < Rows.Num(); ++I)
            {
                TArray<FString> Part;
                Rows[I].ParseIntoArray(Part, TEXT(","), false);
                if (Part.Num() != 5 || FCString::Atoi(*Part[0]) != Zone)
                    continue;
                FString Prefix = Zone == 2 || Zone == 3 ? FString::Printf(TEXT("v%d_"), Variant)
                                                        : FString::Printf(TEXT("road%d"), Variant);
                if (!Part[1].StartsWith(Prefix))
                    continue;
                ++Checked;
                Hits += !Clear(FVector(FCString::Atod(*Part[2]), FCString::Atod(*Part[3]), 65),
                               FCString::Atof(*Part[4]));
            }

            FVector Start = FVector::ZeroVector;
            float Yaw = 0;
            const FName Tag(*FString::Printf(TEXT("VehicleTestZone%d"), Zone));
            for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
                if (It->ActorHasTag(Tag))
                {
                    Start = It->GetActorLocation();
                    Yaw = It->GetActorRotation().Yaw;
                    break;
                }
            if (const auto* Road = Rules->FindRoad(Zone, Variant))
            {
                Start = Road->Start;
                Yaw = Road->StartYaw;
            }
            else if (RightAngle)
            {
                const double Z = Start.Z;
                Start = Route->CenterLine[0];
                Start.Z = Z;
                Yaw = 0.f;
            }
            else if (Variant > 1)
            {
                const auto* Original = Rules->FindParking(Zone, 1);
                const auto* Area = Rules->FindParking(Zone, Variant);
                if (Original && Area)
                {
                    const double Length = FVector::DotProduct(Original->Approach - Start,
                                                              FRotator(0, Original->ApproachYaw, 0).Vector());
                    const double Z = Start.Z;
                    Yaw = Area->ApproachYaw;
                    Start = Area->Approach - FRotator(0, Yaw, 0).Vector() * Length;
                    Start.Z = Z;
                }
            }
            if (Zone == 2 || Zone == 3)
                Bad += Checked == 0;
            const bool StartClear = Clear(Start, Yaw);
            ++Starts;
            Poses += Checked;
            Blocked += Hits;
            Bad += !StartClear;
            Report += FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%d\n"), Zone, Variant, Panels, Visuals, Checked,
                                      Hits, StartClear);
        }
    }

    Rules->ActivateCollisionZone(1, 1);
    const bool Free = Rules->ActiveCollision.IsEmpty() && Rules->BoundaryVisuals->GetInstanceCount() == 0 &&
                      !Rules->PermanentCollision.IsEmpty();

    const int32 ExpectedZones = 14 + (Rules->FindRoute(6, 2) != nullptr ? 1 : 0);
    const FString Dir = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29");
    FFileHelper::SaveStringToFile(Report, *(Dir / TEXT("CollisionZoneTests.csv")));
    const FString Json = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"zones\":%d,\"component_tests\":%d,\"bad\":%d,\"poses\":%d,\"blocked_poses\":%d,\"starts\":%d,\"free_practice\":%d}\n"),
        !Bad && !Blocked && Free && Zones == ExpectedZones ? TEXT("PASS") : TEXT("FAIL"), Zones, Tested, Bad, Poses,
        Blocked, Starts, Free);
    FFileHelper::SaveStringToFile(Json, *(Dir / TEXT("CollisionTestReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_COLLISION_TEST %s"), *Json);
    FPlatformMisc::RequestExit(false);
}

// проверяем удар машины о препятствие на карте
// задаём машине начальную скорость, дальше движение рассчитывает движок
void ASchoolVehiclePawn::UpdateCollisionDriveProbe(float Dt)
{
    if (!CollisionProbeRules)
    {
        for (TActorIterator<ASchoolCourseRules> It(GetWorld()); It; ++It)
        {
            CollisionProbeRules = *It;
            break;
        }
        if (!CollisionProbeRules)
        {
            FPlatformMisc::RequestExit(false);
            return;
        }
        CollisionProbeRules->ActivateCollisionZone(2, 1);
        CollisionProbeReport = TEXT("kind,speed_kmh,hit,max_center_cross_cm,pass\n");
    }

    const TCHAR* Names[] = {TEXT("lesson"), TEXT("fence"), TEXT("guardrail"), TEXT("concrete"),
                            TEXT("building")};
    const TCHAR* Prefixes[] = {TEXT(""), TEXT("SM_Fence_12m"), TEXT("SM_WBeam_Standard"), TEXT("SM_Barrier_"),
                               TEXT("SM_Gatehouse")};

    if (CollisionProbeCase >= 5)
    {
        const FString File =
            FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/CollisionImpactReport.csv");
        FFileHelper::SaveStringToFile(CollisionProbeReport, *File);
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_COLLISION_IMPACTS completed"));
        FPlatformMisc::RequestExit(false);
        return;
    }

    if (!CollisionProbeBox.IsValid())
    {
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SchoolImpactTest), false, this);
        const auto Shape = FCollisionShape::MakeBox(Chassis->GetUnscaledBoxExtent());
        TArray<UBoxComponent*> Candidates;
        if (CollisionProbeCase == 0)
        {
            for (UBoxComponent* Box : CollisionProbeRules->ActiveCollision)
                Candidates.Add(Box);
        }
        else
        {
            int32 Index = 0;
            for (const auto& Panel : CollisionProbeRules->CollisionPanels)
                if (Panel.Zone == 0)
                {
                    if (Panel.Source.StartsWith(Prefixes[CollisionProbeCase]))
                        Candidates.Add(CollisionProbeRules->PermanentCollision[Index]);
                    ++Index;
                }
        }

        for (auto* Box : Candidates)
        {
            const FVector C = Box->GetComponentLocation();
            for (float Sign : {-1.f, 1.f})
            {
                const FVector Direction = Box->GetRightVector() * Sign;
                const FRotator Rotation = Direction.Rotation();
                FVector Start = C - Direction * (Box->GetScaledBoxExtent().Y + 460.f);
                Start.Z = 65.f;
                FHitResult Hit, Ground;
                const bool Grounded = GetWorld()->LineTraceSingleByChannel(
                    Ground, Start + FVector(0, 0, 180), Start - FVector(0, 0, 180), ECC_Visibility, Params);
                if (!Grounded || FMath::Abs(Ground.ImpactPoint.Z) > 25.f)
                    continue;
                if (GetWorld()->OverlapBlockingTestByChannel(Start, Rotation.Quaternion(), ECC_PhysicsBody,
                                                             Shape, Params))
                    continue;
                if (!GetWorld()->SweepSingleByChannel(Hit, Start, Start + Direction * 700.f,
                                                      Rotation.Quaternion(), ECC_PhysicsBody, Shape,
                                                      Params) ||
                    Hit.GetComponent() != Box)
                    continue;
                ResetCar(FTransform(Rotation, Start));
                Gear = 0;
                bIgnition = bEngineRunning = false;
                EngineRPM = 0;
                NativeGas = NativeBrake = NativeSteer = NativeClutch = NativeHandbrake = 0;
                Clutch = 0;
                CollisionProbeBox = Box;
                CollisionProbeDirection = Direction;
                CollisionProbeTime = 0;
                bCollisionProbeHit = false;
                CollisionProbeMax = -10000.f;
                Chassis->SetPhysicsLinearVelocity(Direction * 1250.f);
                return;
            }
        }

        CollisionProbeReport += FString::Printf(TEXT("%s,45,0,0,0\n"), Names[CollisionProbeCase++]);
        return;
    }

    CollisionProbeTime += Dt;
    const float Distance = FVector::DotProduct(GetActorLocation() - CollisionProbeBox->GetComponentLocation(),
                                               CollisionProbeDirection);
    CollisionProbeMax = FMath::Max(CollisionProbeMax, Distance);
    if (CollisionProbeTime >= .85f)
    {
        const bool Pass = bCollisionProbeHit && CollisionProbeMax < 0.f;
        CollisionProbeReport += FString::Printf(TEXT("%s,45,%d,%.3f,%d\n"), Names[CollisionProbeCase],
                                                bCollisionProbeHit, CollisionProbeMax, Pass);
        ++CollisionProbeCase;
        CollisionProbeBox.Reset();
    }
}
