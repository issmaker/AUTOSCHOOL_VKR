#include "SchoolCourseRules.h"
#include "Components/SceneComponent.h"
#include "Vehicle/Physics/SchoolCarGeometry.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"

namespace
{
struct FRecordedParkingPose
{
    int32 Zone;
    int32 Variant;
    FVector2D BayCenterCm;
    FVector2D RearAxleCm;
    float YawDeg;
};

// остановки курсанта из журнала парковки от седьмого декабря
// сверяем центр места чтобы не переносить точки на другую площадку
const FRecordedParkingPose RecordedParkingPoses[] = {
    {2, 1, {2189.9999618530273, -850.0}, {1584.5232493020089, -555.01659170555365}, 176.28096478667266f},
    {2, 2, {3840.0001525878906, -850.0}, {3229.8643100831919, -524.14313043893458}, 174.17834496344329f},
    {3, 1, {1075.0000190734863, 2525.0000381469727}, {1545.7165657900509, 3037.3021156514069},
     82.299507226431729f},
    {3, 2, {5364.9998474121094, 2786.0}, {4902.6265354910229, 3215.5969253381309}, 113.66464392840565f}};

FSchoolRouteArea MakeRightAngleRoute()
{
    FSchoolRouteArea Route;
    Route.Zone = 6;
    Route.HalfWidth = 240.f;
    Route.LimitKmh = 18.f;

    // путь задней оси из SchoolRightAngleRoute.json в координатах unreal
    const auto BodyCenter = [](float X, float Y, float Heading)
    {
        const FVector Forward = FRotator(0.f, -Heading, 0.f).Vector();
        return FVector(X, -Y, 2.f) - Forward * SchoolCarGeometry::RearAxleCm;
    };
    // текущему кузову нужна середина завершающего коридора на сорок сантиметров южнее старого следа
    constexpr float ExitLaneY = 2025.f;
    constexpr int32 ArcSteps = 16;
    Route.CenterLine.Add(BodyCenter(-5950.f, 865.f, 0.f));
    for (int32 I = 0; I <= ArcSteps; ++I)
    {
        const float Heading = 90.f * I / ArcSteps;
        const float Angle = FMath::DegreesToRadians(Heading);
        Route.CenterLine.Add(BodyCenter(-3820.f + 470.f * FMath::Sin(Angle),
                                        1335.f - 470.f * FMath::Cos(Angle), Heading));
    }
    for (int32 I = 0; I <= ArcSteps; ++I)
    {
        const float Heading = 90.f * I / ArcSteps;
        const float Angle = FMath::DegreesToRadians(Heading);
        Route.CenterLine.Add(BodyCenter(-2805.f - 545.f * FMath::Cos(Angle),
                                        ExitLaneY - 545.f + 545.f * FMath::Sin(Angle), 90.f - Heading));
    }
    Route.CenterLine.Add(BodyCenter(-500.f, ExitLaneY, 0.f));
    Route.BeginX = Route.CenterLine[0].X;
    Route.FinishX = Route.CenterLine.Last().X;

    auto& NorthGate = Route.Gates.AddDefaulted_GetRef();
    NorthGate.Center = BodyCenter(-3350.f, 1370.f, 90.f);
    NorthGate.Forward = -FVector::RightVector;
    auto& EastGate = Route.Gates.AddDefaulted_GetRef();
    EastGate.Center = BodyCenter(-2400.f, ExitLaneY, 0.f);
    return Route;
}
}

ASchoolCourseRules::ASchoolCourseRules()
{
    PrimaryActorTick.bCanEverTick = false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CourseData")));
    BoundaryVisuals = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LessonStopWalls"));
    BoundaryVisuals->SetupAttachment(GetRootComponent());
    BoundaryVisuals->SetMobility(EComponentMobility::Movable);
    BoundaryVisuals->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BoundaryVisuals->SetGenerateOverlapEvents(false);
    BoundaryVisuals->SetCastShadow(false);
}

FVector FSchoolParkingArea::ApproachRearAxle(float ParkingRadiusCm) const
{
    const FRotator Orientation(0, ApproachYaw, 0);
    const FVector Forward = Orientation.Vector();
    const FVector Rear = Approach + Forward * SchoolCarGeometry::RearAxleCm;
    if (ParkingRadiusCm <= 0.f || (Zone != 2 && Zone != 3))
        return Rear;

    // старая метка построена для исходного радиуса
    // при более крутом повороте начинаем дугу позже по ходу движения назад
    const float NominalRadiusCm = Zone == 2 ? SchoolCarGeometry::ParallelGuideRadiusCm
                                            : SchoolCarGeometry::ReverseGuideRadiusCm;
    const float GuideRadiusCm = FMath::Clamp(ParkingRadiusCm, NominalRadiusCm - 100.f, NominalRadiusCm);
    const float TighteningCm = NominalRadiusCm - GuideRadiusCm;
    float TravelSavedCm = TighteningCm;
    if (Zone == 2)
    {
        const FVector Right = Orientation.RotateVector(FVector::RightVector);
        const float LaneOffsetCm = float(FMath::Abs(FVector::DotProduct(Center - Rear, Right)));
        const auto TwoArcTravelCm = [LaneOffsetCm](float RadiusCm)
        {
            return FMath::Sqrt(FMath::Max(0.f, LaneOffsetCm * (4.f * RadiusCm - LaneOffsetCm)));
        };
        TravelSavedCm = TwoArcTravelCm(NominalRadiusCm) - TwoArcTravelCm(GuideRadiusCm);
    }

    // оставляем небольшой запас от боковой границы места
    const float MarginCm = FMath::Min(20.f, .3f * TighteningCm);
    return Rear - Forward * FMath::Max(0.f, TravelSavedCm - MarginCm);
}

FSchoolParkingApproach FSchoolParkingArea::ResolveApproach(float ParkingRadiusCm) const
{
    const FVector StraightRear = ApproachRearAxle(ParkingRadiusCm);
    FSchoolParkingApproach Pose{StraightRear, StraightRear, ApproachYaw};
    for (const auto& Recorded : RecordedParkingPoses)
    {
        if (Recorded.Zone == Zone && Recorded.Variant == Variant &&
            Recorded.BayCenterCm.Equals(FVector2D(Center.X, Center.Y), .5))
        {
            // берем высоту исходной метки чтобы линия оставалась на дороге
            Pose.RearAxle = FVector(Recorded.RearAxleCm.X, Recorded.RearAxleCm.Y, StraightRear.Z);
            Pose.TurnRearAxle = Pose.RearAxle;
            Pose.Yaw = Recorded.YawDeg;
            Pose.bRecorded = true;
            return Pose;
        }
    }

    const float TurnToBay = FMath::FindDeltaAngleDegrees(ApproachYaw, FinalYaw);
    if (Zone != 3 || ParkingRadiusCm <= 0.f || !FMath::IsNearlyEqual(FMath::Abs(TurnToBay), 90.f, 1.f))
        return Pose;

    // начинаем обратную дугу под углом к дороге
    // до дуги едем прямо вдоль нового направления
    constexpr float DiagonalDeg = 15.f;
    constexpr float FirstBayForwardCm = 30.f;
    constexpr float OpeningClearanceCm = 60.f;
    constexpr float TowardBayCenterCm = 20.f;
    const float NominalRadius = SchoolCarGeometry::ReverseGuideRadiusCm;
    const float Radius = FMath::Clamp(ParkingRadiusCm, NominalRadius - 100.f, NominalRadius);
    const float ArcAngle = FMath::DegreesToRadians(90.f - DiagonalDeg);
    const float ArcSin = FMath::Sin(ArcAngle);
    const float ArcCos = FMath::Cos(ArcAngle);
    const FVector RoadForward = FRotator(0, ApproachYaw, 0).Vector();
    const FVector BayForward = FRotator(0, FinalYaw, 0).Vector();
    const float StationShiftCm = Variant == 1 ? FirstBayForwardCm : 0.f;

    Pose.Yaw = FRotator::NormalizeAxis(ApproachYaw + FMath::Sign(TurnToBay) * DiagonalDeg);
    Pose.TurnRearAxle = StraightRear - RoadForward * (Radius * ArcCos - TowardBayCenterCm) +
                       BayForward * (OpeningClearanceCm - Radius * (1.f - ArcSin));
    Pose.StraightReverseCm = (Radius * ArcCos + StationShiftCm - TowardBayCenterCm) / ArcSin;
    Pose.RearAxle = Pose.TurnRearAxle + FRotator(0, Pose.Yaw, 0).Vector() * Pose.StraightReverseCm;
    return Pose;
}

bool FSchoolParkingArea::Contains(const FVector& Point, float Tolerance) const
{
    // стороны парковочных мест совпадают с осями карты
    return FMath::Abs(Point.X - Center.X) <= HalfSize.X + Tolerance &&
           FMath::Abs(Point.Y - Center.Y) <= HalfSize.Y + Tolerance;
}

bool FSchoolJunctionArea::Contains(const FVector& Point) const
{
    return FMath::Abs(Point.X - Center.X) <= HalfSize.X && FMath::Abs(Point.Y - Center.Y) <= HalfSize.Y;
}

const FSchoolParkingArea* ASchoolCourseRules::FindParking(int32 Zone, int32 Variant) const
{
    return ParkingAreas.FindByPredicate([Zone, Variant](const FSchoolParkingArea& Area)
                                        { return Area.Zone == Zone && Area.Variant == Variant; });
}

bool ASchoolCourseRules::Crosses(const FVector& Previous, const FVector& Current, const FVector& A,
                                 const FVector& B)
{
    const FVector2D P(Previous.X, Previous.Y);
    const FVector2D R(Current.X - Previous.X, Current.Y - Previous.Y);
    const FVector2D Q(A.X, A.Y);
    const FVector2D S(B.X - A.X, B.Y - A.Y);

    // сразу отбрасываем отрезки, если их границы не перекрываются
    if (FMath::Max(Previous.X, Current.X) < FMath::Min(A.X, B.X) ||
        FMath::Min(Previous.X, Current.X) > FMath::Max(A.X, B.X) ||
        FMath::Max(Previous.Y, Current.Y) < FMath::Min(A.Y, B.Y) ||
        FMath::Min(Previous.Y, Current.Y) > FMath::Max(A.Y, B.Y))
    {
        return false;
    }

    auto Cross = [](const FVector2D& X, const FVector2D& Y) { return X.X * Y.Y - X.Y * Y.X; };

    // находим общую точку двух прямых
    // принимаем только точку внутри обоих отрезков
    const double Denominator = Cross(R, S);
    if (FMath::Abs(Denominator) < 0.001 || R.SizeSquared() < 0.25)
    {
        return false;
    }

    const double T = Cross(Q - P, S) / Denominator;
    const double U = Cross(Q - P, R) / Denominator;

    return T > 0.00001 && T <= 1.00001 && U >= -0.00001 && U <= 1.00001;
}

bool FSchoolJunctionArea::ContainsCore(const FVector& Point) const
{
    return FMath::Abs(Point.X - Center.X) <= CoreHalfSize.X &&
           FMath::Abs(Point.Y - Center.Y) <= CoreHalfSize.Y;
}

const FSchoolRouteArea* ASchoolCourseRules::FindRoute(int32 Zone, int32 Variant) const
{
    if (Zone == 6 && Variant == 2 && GetWorld() &&
        GetWorld()->GetMapName().EndsWith(TEXT("L_Training_PartlyCloudy_LAST_UDS")))
    {
        static const FSchoolRouteArea RightAngleRoute = MakeRightAngleRoute();
        return &RightAngleRoute;
    }
    return Variant == 1 ? Routes.FindByPredicate([Zone](const FSchoolRouteArea& R) { return R.Zone == Zone; })
                        : nullptr;
}

int32 ASchoolCourseRules::LessonVariantCount(int32 Zone) const
{
    if (Zone == 6 && FindRoute(Zone, 2))
        return 2;

    int32 Count = 0;
    for (const auto& Area : ParkingAreas)
        Count += Area.Zone == Zone;
    for (const auto& Area : RoadAreas)
        Count += Area.Zone == Zone;
    return FMath::Max(1, Count);
}

const FSchoolRoadArea* ASchoolCourseRules::FindRoad(int32 Zone, int32 Variant) const
{
    return RoadAreas.FindByPredicate([Zone, Variant](const FSchoolRoadArea& A)
                                     { return A.Zone == Zone && A.Variant == Variant; });
}
