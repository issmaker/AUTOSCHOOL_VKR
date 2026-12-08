// сцепление с дорогой
// коэффициенты учебной модели

#include "Vehicle/SchoolVehiclePawn.h"
#include "Components/PrimitiveComponent.h"

void ASchoolVehiclePawn::UpdateWheelSurface(int32 Index, const FHitResult& Hit, bool bHit)
{
    auto& Wheel = WheelStates[Index];
    // сухое покрытие по умолчанию
    Wheel.bWet = false;
    Wheel.SurfaceMu = GripMu;

    if (!bHit)
    {
        return;
    }

    const auto* Component = Hit.GetComponent();
    const auto* Actor = Hit.GetActor();

    // определение покрытия по тегу
    if (Component && Component->ComponentHasTag(TEXT("SchoolGrass")))
    {
        Wheel.SurfaceMu = 0.55f;
        return;
    }

    if (Component && Component->ComponentHasTag(TEXT("SchoolConcrete")))
    {
        Wheel.SurfaceMu = 0.80f;
        return;
    }

    // мокрый участок на тестовой карте
    Wheel.bWet = Actor && Actor->ActorHasTag(TEXT("SchoolWetSurface"));

    // границы мокрой зоны на автодроме
    if (Component && Component->ComponentHasTag(TEXT("SchoolWetCourse")))
    {
        const FVector Point = Hit.ImpactPoint * 0.01; // перевод в метры
        const bool bStraight = Point.X >= 178.1 && Point.X <= 278.9 && Point.Y >= -10.2 && Point.Y <= 14.2;

        const double Radius = FVector::Dist2D(Point, FVector(202, 97, 0));
        const bool bCircle = Point.X >= 202.5 && Radius >= 23.85 && Radius <= 45.2;

        // граница по переходной полосе
        Wheel.bWet = Wheel.bWet || bStraight || bCircle;
    }

    // коэффициент сцепления колеса
    Wheel.SurfaceMu = Wheel.bWet ? WetGripMu : GripMu;
}
