// границы учебных площадок и препятствий
// храним форму препятствий в карте по размерам исходных моделей
// камера и лучи подвески проходят сквозь эти границы

#include "Training/SchoolCourseRules.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"

UBoxComponent* ASchoolCourseRules::CreateCollisionPanel(const FSchoolCollisionPanel& Panel)
{
    UBoxComponent* Box = NewObject<UBoxComponent>(this);
    AddInstanceComponent(Box);
    Box->SetupAttachment(GetRootComponent());
    Box->SetMobility(EComponentMobility::Movable);
    Box->SetBoxExtent(Panel.HalfSize);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Box->SetCollisionObjectType(ECC_WorldStatic);
    Box->SetCollisionResponseToAllChannels(ECR_Ignore);

    // кузов упирается в стену
    // камера и лучи подвески пропускают вертикальные ограждения
    Box->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
    Box->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
    Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Box->SetGenerateOverlapEvents(false);
    Box->SetHiddenInGame(true);
    Box->ComponentTags.Add(Panel.Zone > 0 ? TEXT("SchoolLessonWall") : TEXT("SchoolInfrastructure"));
    Box->RegisterComponent();
    Box->SetWorldLocationAndRotation(Panel.Center, Panel.Rotation);
    return Box;
}

void ASchoolCourseRules::EnsureInfrastructure()
{
    if (bInfrastructureReady)
        return;

    bInfrastructureReady = true;
    for (const FSchoolCollisionPanel& Panel : CollisionPanels)
        if (Panel.Zone == 0)
            PermanentCollision.Add(CreateCollisionPanel(Panel));
}

void ASchoolCourseRules::BeginPlay()
{
    Super::BeginPlay();
    EnsureInfrastructure();
}

void ASchoolCourseRules::ActivateCollisionZone(int32 Zone, int32 Variant)
{
    EnsureInfrastructure();

    for (UBoxComponent* Box : ActiveCollision)
        if (IsValid(Box))
            Box->DestroyComponent();
    ActiveCollision.Reset();

    if (BoundaryVisuals)
        BoundaryVisuals->ClearInstances();

    ActiveCollisionZone = Zone;
    ActiveCollisionVariant = Variant;

    // свободная практика не ограничена учебными стенами
    if (Zone <= 1)
        return;

    for (const FSchoolCollisionPanel& Panel : CollisionPanels)
    {
        if (Panel.Zone != Zone || Panel.Variant != Variant)
            continue;

        ActiveCollision.Add(CreateCollisionPanel(Panel));
        if (!BoundaryVisuals || !BoundaryVisuals->GetStaticMesh())
            continue;

        // исходная панель ограждения имеет длину четыре метра и высоту метр восемьдесят
        // повторяем материал участками, чтобы текстура не растягивалась на всю трассу
        const float Length = Panel.HalfSize.X * 2.f - 4.f;
        const int32 Count = FMath::Max(1, FMath::CeilToInt(Length / 400.f));
        const float Piece = Length / Count;
        const FVector Along = Panel.Rotation.Vector();
        for (int32 I = 0; I < Count; ++I)
        {
            FVector P = Panel.Center + Along * (-Length * .5f + Piece * (I + .5f));
            P.Z = Panel.VisualBaseZ;
            BoundaryVisuals->AddInstance(FTransform(Panel.Rotation, P, FVector(Piece / 400.f, 1.f, 1.f)),
                                         true);
        }
    }
}
