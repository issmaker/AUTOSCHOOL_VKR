// размеченные преподавателем зоны и границы дороги
// координаты карты заданы в сантиметрах

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SchoolCourseRules.generated.h"

struct FSchoolParkingApproach
{
    FVector RearAxle = FVector::ZeroVector;
    FVector TurnRearAxle = FVector::ZeroVector;
    float Yaw = 0.f;
    float StraightReverseCm = 0.f;
    bool bRecorded = false;

    bool IsDiagonal() const { return StraightReverseCm > 0.f; }
};

USTRUCT(BlueprintType)

struct FSchoolParkingArea
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Zone = 2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Variant = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Center = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector2D HalfSize = FVector2D(370, 130);
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float FinalYaw = 180;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Approach = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ApproachYaw = 180;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Signal = 1;

    // по оси Y минус один означает въезд с отрицательной стороны, плюс один с положительной
    // по оси X минус два означает въезд с отрицательной стороны, плюс два с положительной
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 EntranceSide = 1;

    FVector ApproachRearAxle(float ParkingRadiusCm = 0.f) const;
    FSchoolParkingApproach ResolveApproach(float ParkingRadiusCm) const;
    bool Contains(const FVector& Point, float Tolerance = 0.f) const;
};

USTRUCT(BlueprintType)

struct FSchoolMarkingSegment
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector A = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector B = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Group = 0;
};

USTRUCT(BlueprintType)

struct FSchoolJunctionArea
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Center = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector2D HalfSize = FVector2D(1000, 1000);

    // фактическое пересечение проезжих частей внутри зоны наблюдения
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector2D CoreHalfSize = FVector2D(420, 400);
    bool Contains(const FVector& Point) const;
    bool ContainsCore(const FVector& Point) const;
};

// данные учебных маршрутов: размеры берутся из геометрии уровня
USTRUCT(BlueprintType)

struct FSchoolRouteGate
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Center = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfLength = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float LimitKmh = 12.f;
    // минус один задаёт обход слева, плюс один справа
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Side = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float RadiusCm = 20.f;

    FVector Forward = FVector::ForwardVector;
};

USTRUCT(BlueprintType)

struct FSchoolRouteArea
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Zone = 4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CenterY = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfWidth = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BeginX = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float FinishX = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float LimitKmh = 15.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector StopPoint = FVector::ZeroVector;

    // половина ширины стоп-линии вдоль оси X, на эстакаде вся полоса имеет ширину 18 сантиметров
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float StopLineHalfLengthCm = 9.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FSchoolRouteGate> Gates;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FVector> ExtraCones;

    TArray<FVector> CenterLine;

    bool IsRightAngle() const { return !CenterLine.IsEmpty(); }
    FVector FinishPoint() const { return IsRightAngle() ? CenterLine.Last() : FVector(FinishX, CenterY, 2.f); }
};

// упражнение с дорожной разметкой и движущимся изображением участника
USTRUCT(BlueprintType)

struct FSchoolRoadArea
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Zone = 10;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Variant = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Start = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float StartYaw = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Line = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Exit = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ExitYaw = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfWidth = 180.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SignalGroup = 0; // ноль означает отсутствие светофора, один задаёт направление восток и запад, два задаёт север и юг
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Turn = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector HazardStart = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector HazardEnd = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HazardSpeedCm = 140.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HazardYaw = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TObjectPtr<AActor> HazardTemplate;
};

// нулевая зона задаёт постоянное препятствие карты
// небольшая толщина вдоль оси Y придаёт плоскому ограждению объём для столкновений
USTRUCT(BlueprintType)

struct FSchoolCollisionPanel
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Center = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector HalfSize = FVector(100, 5, 100);
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FRotator Rotation = FRotator::ZeroRotator;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Zone = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Variant = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float VisualBaseZ = -2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Source;
};

class UBoxComponent;
class UInstancedStaticMeshComponent;

// редактируемые данные уровня, не часть физической модели автомобиля
UCLASS()

class AUTOSCHOOL_API ASchoolCourseRules : public AActor
{
    GENERATED_BODY()

  public:
    ASchoolCourseRules();
    virtual void BeginPlay() override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collision")
    TArray<FSchoolCollisionPanel> CollisionPanels;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Collision")
    TObjectPtr<UInstancedStaticMeshComponent> BoundaryVisuals;

    void ActivateCollisionZone(int32 Zone, int32 Variant);
    void EnsureInfrastructure();
    int32 ActiveCollisionZone = 0, ActiveCollisionVariant = 1;
    UPROPERTY() TArray<TObjectPtr<UBoxComponent>> ActiveCollision;
    UPROPERTY() TArray<TObjectPtr<UBoxComponent>> PermanentCollision;

  private:
    bool bInfrastructureReady = false;
    UBoxComponent* CreateCollisionPanel(const FSchoolCollisionPanel& Panel);

  public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Training")
    TArray<FSchoolParkingArea> ParkingAreas;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Training")
    TArray<FSchoolMarkingSegment> SolidLines;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Training")
    TArray<FSchoolJunctionArea> Junctions;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Training")
    TArray<FSchoolRouteArea> Routes;

    const FSchoolRouteArea* FindRoute(int32 Zone, int32 Variant = 1) const;
    const FSchoolParkingArea* FindParking(int32 Zone, int32 Variant = 1) const;
    int32 LessonVariantCount(int32 Zone) const;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Training") TArray<FSchoolRoadArea> RoadAreas;
    const FSchoolRoadArea* FindRoad(int32 Zone, int32 Variant = 1) const;

    // проверяем, пересёк ли путь машины отрезок разметки на виде сверху
    static bool Crosses(const FVector& Previous, const FVector& Current, const FVector& A, const FVector& B);
};
