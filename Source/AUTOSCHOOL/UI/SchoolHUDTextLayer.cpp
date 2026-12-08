// рисуем надписи с учётом плотности пикселей

#include "UI/SchoolHUDTextLayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

void SSchoolHUDTextLayer::Construct(const FArguments& Args)
{
    SetVisibility(EVisibility::HitTestInvisible);
    SetCanTick(false);
    ForceVolatile(true);
}

void SSchoolHUDTextLayer::SetFrame(TArray<FSchoolHUDLabel>&& NewLabels, FVector2D NewFrameSize)
{
    Labels = MoveTemp(NewLabels);
    FrameSize = NewFrameSize;
    Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SSchoolHUDTextLayer::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
    return FVector2D(1, 1);
}

int32 SSchoolHUDTextLayer::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry,
                                   const FSlateRect& MyCullingRect, FSlateWindowElementList& Elements,
                                   int32 LayerId, const FWidgetStyle& InWidgetStyle,
                                   bool bParentEnabled) const
{
    if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer() || FrameSize.X <= 0 ||
        FrameSize.Y <= 0)
    {
        return LayerId;
    }

    const FVector2D LocalSize = Geometry.GetLocalSize();
    const float SX = float(LocalSize.X / FrameSize.X);
    const float SY = float(LocalSize.Y / FrameSize.Y);
    if (SX <= 0 || SY <= 0)
    {
        return LayerId;
    }

    // подбираем размер шрифта под плотность экрана
    // при стандартной плотности экрана на 72 пункта шрифта приходится 96 пикселей
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const float LocalScale = FMath::Min(SX, SY);
    const float LayoutScale = FMath::Max(.01f, Geometry.GetAccumulatedLayoutTransform().GetScale());

    for (const FSchoolHUDLabel& L : Labels)
    {
        if (L.Text.IsEmpty() || L.Color.A < .005f)
        {
            continue;
        }

        const float SizePt = FMath::Max(6.f, L.PixelHeight * LocalScale * .75f);
        FSlateFontInfo Font =
            FCoreStyle::GetDefaultFontStyle(L.bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")), SizePt);
        if (L.OutlinePixels > 0.f)
        {
            Font.OutlineSettings.OutlineSize = FMath::Max(1, FMath::RoundToInt(L.OutlinePixels * LocalScale));
            Font.OutlineSettings.OutlineColor = FLinearColor(FColor(12, 21, 29));
        }

        const FVector2D Extent = Measure->Measure(FStringView(L.Text), Font);
        FVector2D Position(L.Position.X * SX, L.Position.Y * SY);
        if (L.Align == 1)
        {
            Position.X -= Extent.X * .5;
        }
        else if (L.Align == 2)
        {
            Position.X -= Extent.X;
        }

        // ставим начало строки на целый пиксель, чтобы буквы не дрожали
        Position.X = FMath::RoundToDouble(Position.X * LayoutScale) / LayoutScale;
        Position.Y = FMath::RoundToDouble(Position.Y * LayoutScale) / LayoutScale;
        const FPaintGeometry Paint =
            Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(Position)));

        FSlateDrawElement::MakeText(Elements, LayerId, Paint, L.Text, Font, ESlateDrawEffect::None, L.Color);
    }

    return LayerId;
}
