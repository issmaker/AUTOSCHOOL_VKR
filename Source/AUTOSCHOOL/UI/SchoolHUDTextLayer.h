// отдельный слой надписей на экране

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

// положение и высоту надписи задаём в пикселях
struct FSchoolHUDLabel
{
    FString Text;
    FVector2D Position = FVector2D::ZeroVector;
    float PixelHeight = 16.f;
    FLinearColor Color = FLinearColor::White;
    int32 Align = 0;
    bool bBold = false;
    float OutlinePixels = 0.f;
};

// рисуем шрифт сразу в нужном размере
// слой не перехватывает мышь, клавиатуру или геймпад
class SSchoolHUDTextLayer final : public SLeafWidget
{
  public:
    SLATE_BEGIN_ARGS(SSchoolHUDTextLayer)
    {
    }
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void SetFrame(TArray<FSchoolHUDLabel>&& NewLabels, FVector2D NewFrameSize);

    virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
                          const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
                          int32 LayerId, const FWidgetStyle& InWidgetStyle,
                          bool bParentEnabled) const override;

  private:
    TArray<FSchoolHUDLabel> Labels;
    FVector2D FrameSize = FVector2D(1600, 900);
};
