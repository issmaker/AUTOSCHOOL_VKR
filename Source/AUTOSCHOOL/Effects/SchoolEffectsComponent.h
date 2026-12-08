// небольшие эффекты вокруг машины и на мокрых площадках
#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "SchoolEffectsComponent.generated.h"

class ASchoolVehiclePawn;
class UMaterial;
class UMaterialInstanceDynamic;
class UMaterialInterface;

enum class ESchoolParticleStyle : uint8
{
    Leaf,
    Exhaust,
    Water,
    Mist,
    Count
};

struct FSchoolFxParticle
{
    FVector Position = FVector::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    float Age = 0.f;
    float Lifetime = 1.f;
    float Size = 0.f;
    float Phase = 0.f;
    float Spin = 0.f;
    float GroundZ = 0.f;
    ESchoolParticleStyle Style = ESchoolParticleStyle::Leaf;
    uint8 LeafVariant = 0;
};

UCLASS()
class AUTOSCHOOL_API USchoolEffectsComponent : public UPrimitiveComponent
{
    GENERATED_BODY()

  public:
    USchoolEffectsComponent();

    UFUNCTION(BlueprintCallable, Category = "Effects", meta = (DevelopmentOnly))
    static void GetSavedEmissiveConnection(UMaterial* Material, UObject*& Source, FString& OutputPin);
    virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
    virtual void GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials = false) const override;

  protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void SendRenderDynamicData_Concurrent() override;

  private:
    void EmitVehicle(const ASchoolVehiclePawn& Vehicle, float Dt);
    void EmitWater(float Dt);
    void UpdateParticles(float Dt);
    void SpawnLeaf(const FTransform& Pose);
    void SpawnExhaust(const FTransform& Pose);
    void SpawnDrop(const FTransform& Pose, float Speed);
    void SpawnMist(const FVector& Position, bool AtGround);

    UPROPERTY()
    TObjectPtr<UMaterialInterface> SpriteParentMaterial;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInstanceDynamic>> ParticleMaterials;

    TArray<FSchoolFxParticle> Particles;
    FRandomStream Random;
    float LeafBudget = 0.f;
    float ExhaustBudget = 0.f;
    float DropBudget = 0.f;
    float MistBudget = 0.f;
    float ExhaustStrength = 0.f;
    float ExhaustVisibility = 0.f;
    bool UseRightOutlet = false;
};
