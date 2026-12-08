#include "Effects/SchoolEffectsComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "DynamicMeshBuilder.h"
#include "Effects/SchoolWaterJet.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialRelevance.h"
#include "Math/TranslationMatrix.h"
#include "Misc/Paths.h"
#include "PrimitiveSceneProxy.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "UObject/ConstructorHelpers.h"
#include "Vehicle/SchoolVehiclePawn.h"

#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#endif

namespace
{
constexpr int32 OpacityBands = 3;
constexpr int32 StyleCount = int32(ESchoolParticleStyle::Count);
constexpr int32 MaterialCount = StyleCount * OpacityBands;
constexpr int32 VehicleParticleLimit = 72;
constexpr int32 LeafParticleReserve = 10;
constexpr float ExhaustFadeStartKmh = 12.f;
constexpr float ExhaustCutoffKmh = 30.f;
constexpr int32 WaterParticleLimit = 112;
constexpr float WaterRangeCm = 6800.f;
constexpr float VehicleRangeCm = 1050.f;

constexpr const TCHAR* TextureNames[] = { TEXT("leaf"), TEXT("smoke"), TEXT("water"), TEXT("mist") };
constexpr float ParticleBrightness[StyleCount] = { 1.13f, 1.18f, 1.10f, 1.14f };
constexpr float Opacities[StyleCount][OpacityBands] = {
    { .28f, .60f, .91f }, { .07f, .16f, .29f }, { .18f, .42f, .76f }, { .055f, .13f, .25f }
};
static_assert(UE_ARRAY_COUNT(TextureNames) == StyleCount);

struct FSchoolFxSprite
{
    FVector Position;
    FVector Axis;
    float Width;
    float Height;
    float Angle;
    int32 Material;
    int32 LeafVariant;
};

UMaterialInstanceDynamic* FindSpriteMaterial(UMaterialInterface* Parent, int32 Style, int32 Band)
{
    static TWeakObjectPtr<UTexture2D> Textures[StyleCount];
    static TWeakObjectPtr<UMaterialInstanceDynamic> Cached[MaterialCount];
    const int32 Index = Style * OpacityBands + Band;
    if (UMaterialInstanceDynamic* Existing = Cached[Index].Get())
        return Existing;

    UTexture2D* Texture = Textures[Style].Get();
    if (!Texture)
    {
        const FString Filename = FPaths::ProjectContentDir() / TEXT("AUTOSCHOOL/Effects/Textures") /
                                 FString::Printf(TEXT("%s.png"), TextureNames[Style]);
        Texture = FImageUtils::ImportFileAsTexture2D(Filename);
        if (!Texture)
        {
            UE_LOG(LogTemp, Warning, TEXT("SCHOOL_EFFECTS_TEXTURE_MISSING %s"), *Filename);
            return nullptr;
        }
        Texture->AddressX = Texture->AddressY = TA_Clamp;
        Texture->UpdateResource();
        Textures[Style] = Texture;
    }

    auto* Result = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
    Result->SetTextureParameterValue(TEXT("SpriteTexture"), Texture);
    Result->SetScalarParameterValue(TEXT("ParticleOpacity"), Opacities[Style][Band]);
    Result->SetScalarParameterValue(TEXT("ParticleBrightness"), ParticleBrightness[Style]);
    Cached[Index] = Result;
    return Result;
}

void AddSprite(FDynamicMeshBuilder& Mesh, const FSchoolFxSprite& Sprite,
               const FSceneView& View, const FVector& Origin)
{
    const FVector Right = View.GetViewRight().GetSafeNormal();
    const FVector Up = View.GetViewUp().GetSafeNormal();
    const FVector Forward = View.GetViewDirection().GetSafeNormal();
    FVector R = Right * FMath::Cos(Sprite.Angle) + Up * FMath::Sin(Sprite.Angle);
    FVector U = Up * FMath::Cos(Sprite.Angle) - Right * FMath::Sin(Sprite.Angle);
    if (!Sprite.Axis.IsNearlyZero())
    {
        const FVector Projected = FVector::VectorPlaneProject(Sprite.Axis, Forward).GetSafeNormal();
        if (!Projected.IsNearlyZero())
        {
            U = Projected;
            R = FVector::CrossProduct(U, Forward).GetSafeNormal();
        }
    }

    const FVector HalfRight = R * Sprite.Width * .5f;
    const FVector HalfUp = U * Sprite.Height * .5f;
    const FVector P = Sprite.Position - Origin;

    float Left = 0.f, Top = 0.f, RightUV = 1.f, Bottom = 1.f;
    if (Sprite.LeafVariant >= 0)
    {
        Left = .5f * (Sprite.LeafVariant % 2);
        Top = .5f * (Sprite.LeafVariant / 2);
        RightUV = Left + .5f;
        Bottom = Top + .5f;
    }

    const int32 Base = Mesh.AddVertex(FDynamicMeshVertex(FVector3f(P - HalfRight + HalfUp),
                                                        FVector2f(Left, Top), FColor::White));
    Mesh.AddVertex(FDynamicMeshVertex(FVector3f(P + HalfRight + HalfUp), FVector2f(RightUV, Top), FColor::White));
    Mesh.AddVertex(FDynamicMeshVertex(FVector3f(P + HalfRight - HalfUp), FVector2f(RightUV, Bottom), FColor::White));
    Mesh.AddVertex(FDynamicMeshVertex(FVector3f(P - HalfRight - HalfUp), FVector2f(Left, Bottom), FColor::White));
    Mesh.AddTriangle(Base, Base + 2, Base + 1);
    Mesh.AddTriangle(Base, Base + 3, Base + 2);
}

class FSchoolFxSceneProxy final : public FPrimitiveSceneProxy
{
  public:
    FSchoolFxSceneProxy(const USchoolEffectsComponent* Component,
                        const TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials)
        : FPrimitiveSceneProxy(Component)
    {
        for (int32 I = 0; I < Materials.Num(); ++I)
            if (const auto* Material = Materials[I].Get())
            {
                RenderMaterials[I] = Material->GetRenderProxy();
                Relevance |= Material->GetRelevance(GetScene().GetShaderPlatform());
            }
    }

    void SetSprites(TArray<FSchoolFxSprite>&& NewSprites)
    {
        Sprites = MoveTemp(NewSprites);
    }

    virtual SIZE_T GetTypeHash() const override
    {
        static int32 Type;
        return reinterpret_cast<SIZE_T>(&Type);
    }

    virtual uint32 GetMemoryFootprint() const override
    {
        return uint32(sizeof(*this) + Sprites.GetAllocatedSize() + GetAllocatedSize());
    }

    virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance Result;
        Result.bDrawRelevance = IsShown(View) && !Sprites.IsEmpty();
        Result.bDynamicRelevance = true;
        Result.bRenderInMainPass = ShouldRenderInMainPass();
        Relevance.SetPrimitiveViewRelevance(Result);
        return Result;
    }

    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily&,
                                       uint32 VisibilityMap, FMeshElementCollector& Collector) const override
    {
        if (Sprites.IsEmpty())
            return;

        FDynamicMeshBuilderSettings Settings;
        Settings.CastShadow = false;
        Settings.bDisableBackfaceCulling = true;
        Settings.bReceivesDecals = false;
        Settings.bUseSelectionOutline = false;
        const FVector Origin = GetLocalToWorld().GetOrigin();
        const FTranslationMatrix ToWorld(Origin);

        for (int32 Index = 0; Index < Views.Num(); ++Index)
        {
            if (!(VisibilityMap & (1u << Index)))
                continue;
            const FSceneView& View = *Views[Index];
            const FVector Eye = View.ViewMatrices.GetViewOrigin();
            TArray<const FSchoolFxSprite*, TInlineAllocator<WaterParticleLimit>> Layer;
            for (int32 Slot = 0; Slot < MaterialCount; ++Slot)
            {
                if (!RenderMaterials[Slot])
                    continue;
                Layer.Reset();
                for (const FSchoolFxSprite& Sprite : Sprites)
                    if (Sprite.Material == Slot)
                        Layer.Add(&Sprite);
                if (Layer.IsEmpty())
                    continue;

                // прозрачные частицы ближе к камере рисуем после дальних
                Layer.Sort([&Eye](const FSchoolFxSprite& A, const FSchoolFxSprite& B)
                {
                    return FVector::DistSquared(A.Position, Eye) > FVector::DistSquared(B.Position, Eye);
                });
                FDynamicMeshBuilder Mesh(GetScene().GetFeatureLevel());
                Mesh.ReserveVertices(Layer.Num() * 4);
                Mesh.ReserveTriangles(Layer.Num() * 2);
                for (const FSchoolFxSprite* Sprite : Layer)
                    AddSprite(Mesh, *Sprite, View, Origin);
                Mesh.GetMesh(ToWorld, RenderMaterials[Slot], SDPG_World, Settings, nullptr, Index, Collector);
            }
        }
    }

  private:
    TArray<FSchoolFxSprite> Sprites;
    const FMaterialRenderProxy* RenderMaterials[MaterialCount] = {};
    FMaterialRelevance Relevance;
};
}

USchoolEffectsComponent::USchoolEffectsComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCastShadow(false);
    SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
        TEXT("/Game/AUTOSCHOOL/Effects/M_SchoolParticles.M_SchoolParticles"));
    SpriteParentMaterial = Material.Object;
}

void USchoolEffectsComponent::GetSavedEmissiveConnection(UMaterial* Material, UObject*& Source, FString& OutputPin)
{
    Source = nullptr;
    OutputPin.Reset();
#if WITH_EDITOR
    const auto* Data = Material ? Material->GetEditorOnlyData() : nullptr;
    auto* Expression = Data ? Data->EmissiveColor.Expression : nullptr;
    if (Expression)
        if (const auto* Output = Expression->GetOutput(Data->EmissiveColor.OutputIndex))
        {
            Source = Expression;
            if (!Output->OutputName.IsNone())
                OutputPin = Output->OutputName.ToString();
        }
#endif
}

void USchoolEffectsComponent::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() == NM_DedicatedServer || !SpriteParentMaterial)
    {
        SetComponentTickEnabled(false);
        return;
    }

    const bool WaterMode = GetOwner()->IsA<ASchoolWaterJet>();
    ParticleMaterials.SetNum(MaterialCount);
    bool Ready = false;
    for (int32 Style = 0; Style < StyleCount; ++Style)
    {
        const bool WaterStyle = Style >= int32(ESchoolParticleStyle::Water);
        if (WaterStyle != WaterMode)
            continue;
        for (int32 Band = 0; Band < OpacityBands; ++Band)
        {
            auto* Material = FindSpriteMaterial(SpriteParentMaterial, Style, Band);
            ParticleMaterials[Style * OpacityBands + Band] = Material;
            Ready |= Material != nullptr;
        }
    }

    SetComponentTickEnabled(Ready);
    if (!Ready)
        return;

    Random.Initialize(GetUniqueID());
    Particles.Reserve(WaterMode ? WaterParticleLimit : VehicleParticleLimit);
    MarkRenderStateDirty();
}

FPrimitiveSceneProxy* USchoolEffectsComponent::CreateSceneProxy()
{
    return ParticleMaterials.IsEmpty() ? nullptr : new FSchoolFxSceneProxy(this, ParticleMaterials);
}

FBoxSphereBounds USchoolEffectsComponent::CalcBounds(const FTransform& LocalToWorld) const
{
    const FVector Extent(VehicleRangeCm);
    return FBoxSphereBounds(LocalToWorld.GetLocation(), Extent, Extent.Size());
}

void USchoolEffectsComponent::GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool) const
{
    for (auto Material : ParticleMaterials)
        if (Material)
            OutMaterials.Add(Material);
}

void USchoolEffectsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    const float Dt = FMath::Min(DeltaTime, .066f);
    const bool HadParticles = !Particles.IsEmpty();
    UpdateParticles(Dt);
    if (const auto* Vehicle = Cast<ASchoolVehiclePawn>(GetOwner()))
        EmitVehicle(*Vehicle, Dt);
    else
        EmitWater(Dt);
    if (HadParticles || !Particles.IsEmpty())
        MarkRenderDynamicDataDirty();
}

void USchoolEffectsComponent::EmitVehicle(const ASchoolVehiclePawn& Vehicle, float Dt)
{
    if (!Vehicle.IsLocallyControlled())
        return;

    const FTransform Pose = GetComponentTransform();
    const float Speed = FMath::Abs(Vehicle.SpeedKmh);
    const float Falloff = 1.f - FMath::SmoothStep(ExhaustFadeStartKmh, ExhaustCutoffKmh, Speed);
    const float Power = .10f + .90f * FMath::Pow(FMath::Clamp(Vehicle.Throttle, 0.f, 1.f), 1.10f);
    const float Desired = Vehicle.bEngineRunning ? Power * Falloff : 0.f;
    ExhaustStrength = FMath::FInterpTo(ExhaustStrength, Desired, Dt, 8.f);
    // поток слабеет раньше, чем исчезают облака, уже вышедшие из труб
    ExhaustVisibility = FMath::FInterpTo(ExhaustVisibility, FMath::Sqrt(Falloff), Dt, 8.f);

    if (Vehicle.bEngineRunning && Speed < ExhaustCutoffKmh)
        ExhaustBudget += Dt * ExhaustStrength * 56.f;
    else
        ExhaustBudget = 0.f;
    while (ExhaustBudget >= 1.f && Particles.Num() < VehicleParticleLimit - LeafParticleReserve)
    {
        ExhaustBudget -= 1.f;
        SpawnExhaust(Pose);
    }
    ExhaustBudget = FMath::Min(ExhaustBudget, 1.f);

    const float LeafRate = FMath::Lerp(2.4f, .4f, FMath::SmoothStep(10.f, 53.f, Speed));
    LeafBudget += Dt * LeafRate;
    while (LeafBudget >= 1.f && Particles.Num() < VehicleParticleLimit)
    {
        LeafBudget -= 1.f;
        SpawnLeaf(Pose);
    }
    LeafBudget = FMath::Min(LeafBudget, 1.f);
}

void USchoolEffectsComponent::EmitWater(float Dt)
{
    const auto* Jet = Cast<ASchoolWaterJet>(GetOwner());
    const auto* Player = GetWorld()->GetFirstPlayerController();
    const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
    if (!Jet || !Jet->bSprayEnabled || !Camera ||
        FVector::DistSquared(GetComponentLocation(), Camera->GetCameraLocation()) > FMath::Square(WaterRangeCm))
        return;

    const float Interval = FMath::Clamp(Jet->Interval, 0.f, 20.f);
    const float Duration = FMath::Clamp(Jet->Duration, .1f, 20.f);
    float Pulse = 1.f;
    if (Interval > Duration)
    {
        const float Shift = float(GetUniqueID() % 251) / 251.f * Interval;
        const float Phase = FMath::Fmod(float(GetWorld()->GetTimeSeconds()) + Shift, Interval);
        Pulse = FMath::SmoothStep(0.f, .14f, Phase) * (1.f - FMath::SmoothStep(Duration * .8f, Duration, Phase));
    }

    const float Intensity = FMath::Clamp(Jet->Intensity, .1f, 1.5f);
    const FTransform Pose = GetComponentTransform();
    const float Speed = FMath::Clamp(Jet->Speed, 250.f, 900.f);
    DropBudget += Dt * 70.f * Intensity * Pulse;
    while (DropBudget >= 1.f && Particles.Num() < WaterParticleLimit)
    {
        DropBudget -= 1.f;
        SpawnDrop(Pose, Speed);
    }
    DropBudget = FMath::Min(DropBudget, 1.f);

    MistBudget += Dt * 11.f * Intensity * Pulse;
    while (MistBudget >= 1.f && Particles.Num() < WaterParticleLimit)
    {
        MistBudget -= 1.f;
        SpawnMist(Pose.GetLocation() + Pose.GetUnitAxis(EAxis::Z) * Random.FRandRange(10.f, 40.f), false);
    }
    MistBudget = FMath::Min(MistBudget, 1.f);
}

void USchoolEffectsComponent::SpawnLeaf(const FTransform& Pose)
{
    auto& Leaf = Particles.AddDefaulted_GetRef();
    Leaf.Style = ESchoolParticleStyle::Leaf;
    Leaf.LeafVariant = Random.RandRange(0, 3);
    const float Side = Random.FRandRange(170.f, 435.f) * (Random.FRand() < .5f ? -1.f : 1.f);
    Leaf.Position = Pose.TransformPositionNoScale(FVector(Random.FRandRange(-260.f, 310.f), Side,
                                                          Random.FRandRange(190.f, 300.f)));
    Leaf.Velocity = FVector(Random.FRandRange(12.f, 42.f), Random.FRandRange(-12.f, 25.f),
                            Random.FRandRange(-83.f, -62.f));
    Leaf.Size = Random.FRandRange(8.f, 15.f);
    Leaf.Lifetime = Random.FRandRange(2.8f, 3.8f);
    Leaf.Phase = Random.FRandRange(0.f, 2.f * PI);
    Leaf.Spin = Random.FRandRange(-3.1f, 3.1f);
    Leaf.GroundZ = Pose.GetLocation().Z - 59.f;
}

void USchoolEffectsComponent::SpawnExhaust(const FTransform& Pose)
{
    auto& Puff = Particles.AddDefaulted_GetRef();
    Puff.Style = ESchoolParticleStyle::Exhaust;
    UseRightOutlet = !UseRightOutlet;

    // точки выхода потока сразу за парами наконечников
    constexpr float OutletX = -247.f, OutletY = 51.3f, OutletZ = -19.8f;
    const float Side = UseRightOutlet ? OutletY : -OutletY;
    Puff.Position = Pose.TransformPositionNoScale(FVector(OutletX, Side + Random.FRandRange(-5.f, 5.f), OutletZ));
    Puff.Velocity = Pose.TransformVectorNoScale(FVector(-FMath::Lerp(36.f, 105.f, ExhaustStrength),
                                                        Random.FRandRange(-15.f, 15.f),
                                                        Random.FRandRange(3.f, 16.f)));
    Puff.Size = FMath::Lerp(18.f, 27.f, ExhaustStrength) * Random.FRandRange(.86f, 1.19f);
    Puff.Lifetime = Random.FRandRange(.80f, 1.32f);
    Puff.Phase = Random.FRandRange(0.f, 2.f * PI);
    Puff.Spin = Random.FRandRange(-.55f, .55f);
}

void USchoolEffectsComponent::SpawnDrop(const FTransform& Pose, float Speed)
{
    auto& Drop = Particles.AddDefaulted_GetRef();
    Drop.Style = ESchoolParticleStyle::Water;
    const float JitterX = Random.FRandRange(-6.f, 6.f), JitterY = Random.FRandRange(-7.f, 7.f);
    Drop.Position = Pose.TransformPositionNoScale(FVector(JitterX, JitterY, 8.f));
    Drop.Velocity = Pose.TransformVectorNoScale(FVector(Random.FRandRange(37.f, 137.f),
                                                        Random.FRandRange(-83.f, 83.f),
                                                        Speed * Random.FRandRange(.73f, 1.14f)));
    Drop.Size = Random.FRandRange(3.9f, 10.1f);
    Drop.Lifetime = 2.4f;
    Drop.GroundZ = Pose.GetLocation().Z + 3.f;
}

void USchoolEffectsComponent::SpawnMist(const FVector& Position, bool AtGround)
{
    auto& Mist = Particles.AddDefaulted_GetRef();
    Mist.Style = ESchoolParticleStyle::Mist;
    Mist.Position = Position;
    Mist.Velocity = FVector(Random.FRandRange(-28.f, 29.f), Random.FRandRange(-26.f, 26.f),
                             AtGround ? Random.FRandRange(15.f, 44.f) : Random.FRandRange(68.f, 139.f));
    Mist.Size = AtGround ? Random.FRandRange(18.f, 30.f) : Random.FRandRange(27.f, 49.f);
    Mist.Lifetime = Random.FRandRange(.38f, .76f);
    Mist.Phase = Random.FRandRange(0.f, 2.f * PI);
    Mist.Spin = Random.FRandRange(-1.3f, 1.3f);
}

void USchoolEffectsComponent::UpdateParticles(float Dt)
{
    TArray<FVector, TInlineAllocator<12>> Splashes;
    const FVector Center = GetComponentLocation();
    for (int32 I = Particles.Num() - 1; I >= 0; --I)
    {
        auto& Particle = Particles[I];
        Particle.Age += Dt;
        FVector Velocity = Particle.Velocity;
        if (Particle.Style == ESchoolParticleStyle::Water)
        {
            Particle.Velocity.Z -= 980.f * Dt;
            Velocity = Particle.Velocity;
        }
        else if (Particle.Style == ESchoolParticleStyle::Leaf)
        {
            const float Phase = Particle.Phase + 3.4f * Particle.Age;
            Velocity += FVector(40.f * FMath::Sin(Phase), 38.f * FMath::Cos(Phase * .77f), 12.f * FMath::Sin(Phase));
        }
        else if (Particle.Style == ESchoolParticleStyle::Exhaust)
            Particle.Velocity.Z += 24.f * Dt;

        Particle.Position += Velocity * Dt;
        if (Particle.Style == ESchoolParticleStyle::Water && Particle.Position.Z < Particle.GroundZ)
        {
            if (Particle.Age > .3f && Random.FRand() < .36f)
                Splashes.Emplace(Particle.Position.X, Particle.Position.Y, Particle.GroundZ);
            Particles.RemoveAtSwap(I, EAllowShrinking::No);
        }
        else if ((Particle.Style == ESchoolParticleStyle::Leaf && Particle.Position.Z < Particle.GroundZ + 7.f) ||
                 Particle.Age >= Particle.Lifetime || FVector::DistSquared(Center, Particle.Position) >
                                                          FMath::Square(VehicleRangeCm))
            Particles.RemoveAtSwap(I, EAllowShrinking::No);
    }
    for (const FVector& Position : Splashes)
        if (Particles.Num() < WaterParticleLimit)
            SpawnMist(Position, true);
}

void USchoolEffectsComponent::SendRenderDynamicData_Concurrent()
{
    Super::SendRenderDynamicData_Concurrent();
    if (!SceneProxy)
        return;

    TArray<FSchoolFxSprite> Sprites;
    Sprites.Reserve(Particles.Num());
    for (const FSchoolFxParticle& Particle : Particles)
    {
        const float Age = FMath::Clamp(Particle.Age / Particle.Lifetime, 0.f, 1.f);
        float Opacity = FMath::SmoothStep(0.f, .12f, Age) * (1.f - FMath::SmoothStep(.48f, 1.f, Age));
        float Size = Particle.Size, Height = Size;
        FVector Axis = FVector::ZeroVector;
        int32 LeafVariant = -1;

        if (Particle.Style == ESchoolParticleStyle::Leaf)
        {
            Opacity *= FMath::SmoothStep(7.f, 71.f, float(Particle.Position.Z) - Particle.GroundZ);
            Size *= .29f + .71f * FMath::Abs(FMath::Cos(Particle.Phase + Particle.Age * 4.3f));
            LeafVariant = Particle.LeafVariant;
        }
        else if (Particle.Style == ESchoolParticleStyle::Water)
        {
            Opacity = .8f + .2f * Opacity;
            Height = FMath::Clamp(8.f + float(Particle.Velocity.Size()) * .035f, 10.f, 38.f);
            Axis = Particle.Velocity;
        }
        else
        {
            Size = Height = Particle.Size * FMath::Lerp(.72f, 2.35f, Age);
            if (Particle.Style == ESchoolParticleStyle::Exhaust)
                Opacity *= ExhaustVisibility;
        }

        if (Opacity < .055f)
            continue;
        const int32 Band = FMath::Clamp(FMath::CeilToInt(Opacity * OpacityBands) - 1, 0, OpacityBands - 1);
        const int32 Material = int32(Particle.Style) * OpacityBands + Band;
        const float EdgeFade = FMath::Lerp(.6f, 1.f, FMath::SmoothStep(.055f, .33f, Opacity));
        Sprites.Add({Particle.Position, Axis, Size * EdgeFade, Height * EdgeFade,
                     Particle.Phase + Particle.Spin * Particle.Age, Material, LeafVariant});
    }

    auto* Proxy = static_cast<FSchoolFxSceneProxy*>(SceneProxy);
    ENQUEUE_RENDER_COMMAND(UpdateSchoolEffects)([Proxy, Sprites = MoveTemp(Sprites)](FRHICommandListImmediate&) mutable
    {
        Proxy->SetSprites(MoveTemp(Sprites));
    });
}
