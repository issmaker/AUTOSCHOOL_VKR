// рисуем приборы и подсказки для водителя

#include "UI/SchoolVehicleHUD.h"
#include "SchoolDevelopment.h"
#include "UI/SchoolHUDTextLayer.h"
#include "Engine/GameViewportClient.h"
#include "Vehicle/SchoolVehiclePawn.h"
#include "Vehicle/SchoolVehiclePaints.h"
#include "UI/SchoolMainMenu.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Engine/Font.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "CanvasItem.h"
#include "RenderUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "UnrealClient.h"

namespace
{
// цвета интерфейса
FLinearColor C(uint8 R, uint8 G, uint8 B, float A = 1.f)
{
    auto L = FLinearColor(FColor(R, G, B));
    L.A = A;
    return L;
}

const FLinearColor White = C(242, 248, 255), Muted = C(164, 183, 199), Dim = C(103, 125, 144);
const FLinearColor Ice = C(82, 212, 237), Green = C(94, 235, 157), Amber = C(255, 199, 67),
                   Red = C(255, 76, 82), Violet = C(200, 143, 255);
const FLinearColor LessonSurface = C(19, 37, 44, .91f);
const FLinearColor LessonInk = White, LessonMuted = Muted;
const FLinearColor LessonGreen = Green, LessonRed = Red, LessonAmber = Amber;
const FLinearColor Dark = C(19, 37, 44, .78f), Inset = C(39, 62, 66, .82f), Track = C(42, 56, 69, .96f),
                   Edge = C(76, 99, 117, .75f);

float Follow(float Old, float Target, float Dt, float Rate)
{
    return FMath::Lerp(Old, Target, 1.f - FMath::Exp(-Dt * Rate));
}

// общие инструменты рисования
struct FPaint
{
    ASchoolVehicleHUD* HUD;
    UCanvas* Cv;
    float S, W, H;
    TArray<FSchoolHUDLabel>* Labels;

    void Box(float X, float Y, float A, float B, FLinearColor Col)
    {
        if (A <= 0 || B <= 0)
            return;
        FCanvasTileItem Item(FVector2D(X * S, Y * S), FVector2D(A * S, B * S), Col);
        Item.BlendMode = SE_BLEND_Translucent;
        Cv->DrawItem(Item);
    }

    void Line(float X, float Y, float A, float B, FLinearColor Col, float T = 1)
    {
        HUD->DrawLine(X * S, Y * S, A * S, B * S, Col, T * S);
    }

    void Tri(TArray<FCanvasUVTri>& List, FVector2D A, FVector2D B, FVector2D D, FLinearColor CA,
             FLinearColor CB, FLinearColor CD)
    {
        FCanvasUVTri T;
        T.V0_Pos = A * S;
        T.V1_Pos = B * S;
        T.V2_Pos = D * S;
        T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
        T.V0_Color = CA;
        T.V1_Color = CB;
        T.V2_Color = CD;
        List.Add(T);
    }

    void Mesh(TArray<FCanvasUVTri>& List)
    {
        if (List.Num())
        {
            FCanvasTriangleItem I(List, GWhiteTexture);
            I.BlendMode = SE_BLEND_Translucent;
            Cv->DrawItem(I);
        }
    }

    // подсветка плавно исчезает от края к центру
    void Peripheral(FLinearColor Color, float Alpha, float Width, int32 Side = 0)
    {
        Alpha = FMath::Clamp(Alpha, 0.f, .30f);
        if (Alpha < .002f)
            return;
        Color.A = Alpha;
        FLinearColor Clear = Color;
        Clear.A = 0;
        const float D = FMath::Min(Width, FMath::Min(W, H) * .12f);
        const FVector2D A(0, 0), B(W, 0), C0(W, H), D0(0, H);
        const FVector2D E(D, D), F(W - D, D), G(W - D, H - D), H0(D, H - D);
        TArray<FCanvasUVTri> List;
        List.Reserve(Side == 0 ? 8 : 2);
        auto Quad = [&](FVector2D P0, FVector2D P1, FVector2D Q1, FVector2D Q0)
        {
            Tri(List, P0, P1, Q1, Color, Color, Clear);
            Tri(List, P0, Q1, Q0, Color, Clear, Clear);
        };
        if (Side == 0)
        {
            Quad(A, B, F, E);
            Quad(C0, D0, H0, G);
        }
        if (Side >= 0)
            Quad(B, C0, G, F);
        if (Side <= 0)
            Quad(D0, A, E, H0);
        Mesh(List);
    }

    // цвет полосы показывает состояние урока
    void LessonPanel(float X, float Y, float A, float B, FLinearColor Accent)
    {
        Round(X + 1, Y + 3, A, B, 10, C(12, 31, 39, .20f));
        Round(X, Y, A, B, 10, LessonSurface);
        Round(X, Y + 12, 3, B - 24, 1.5f, Accent);
    }

    void TickMark(float X, float Y, bool Done, bool Current)
    {
        const FLinearColor Color = Done ? LessonGreen : Current ? LessonAmber : LessonMuted;
        Arc(X + 7, Y + 7, 7, 1.4f, 0, 360, Color);
        if (Done)
        {
            Line(X + 3, Y + 7, X + 6, Y + 10, Color, 2);
            Line(X + 6, Y + 10, X + 11, Y + 4, Color, 2);
        }
        else if (Current)
            Round(X + 4, Y + 4, 6, 6, 3, Color);
    }

    // рисуем значки кнопок по их форме
    float KeyWidth(ESchoolHintKey Key)
    {
        using K = ESchoolHintKey;
        if (Key == K::Shift || Key == K::Enter || Key == K::Escape)
            return 65.f;
        if (Key == K::L1 || Key == K::R1 || Key == K::L2 || Key == K::R2 || Key == K::LB || Key == K::RB ||
            Key == K::LT || Key == K::RT)
            return 50.f;
        return 36.f;
    }

    void KeyGlyph(ESchoolHintKey Key, float X, float Y)
    {
        using K = ESchoolHintKey;
        const float A = KeyWidth(Key), CX = X + A * .5f, CY = Y + 16.f;
        const bool Face = Key == K::Circle || Key == K::Cross || Key == K::Square || Key == K::Triangle ||
                          Key == K::PadA || Key == K::PadB;
        const bool Dpad = Key == K::DUp || Key == K::DDown || Key == K::DLeft || Key == K::DRight;
        const bool Stick = Key == K::StickLeft || Key == K::StickRight || Key == K::L3 || Key == K::LS;
        if (Face || Stick)
        {
            Round(X + 2, Y + 2, A - 4, 32, 16, C(8, 19, 25));
            Arc(CX, CY + 1, 14.5f, 1.8f, 0, 360, Muted);
            if (Key == K::Circle)
                Arc(CX, CY + 1, 7.3f, 2.1f, 0, 360, White);
            else if (Key == K::Cross)
            {
                Line(CX - 6, CY - 5, CX + 6, CY + 7, White, 2.3f);
                Line(CX + 6, CY - 5, CX - 6, CY + 7, White, 2.3f);
            }
            else if (Key == K::Square)
            {
                Line(CX - 7, CY - 6, CX + 7, CY - 6, White, 2.f);
                Line(CX + 7, CY - 6, CX + 7, CY + 8, White, 2.f);
                Line(CX + 7, CY + 8, CX - 7, CY + 8, White, 2.f);
                Line(CX - 7, CY + 8, CX - 7, CY - 6, White, 2.f);
            }
            else if (Key == K::Triangle)
            {
                Line(CX, CY - 8, CX + 8, CY + 7, White, 2.f);
                Line(CX + 8, CY + 7, CX - 8, CY + 7, White, 2.f);
                Line(CX - 8, CY + 7, CX, CY - 8, White, 2.f);
            }
            else if (Key == K::StickLeft || Key == K::StickRight)
            {
                const float Sign = Key == K::StickLeft ? -1.f : 1.f;
                const float End = CX + Sign * 8.f;
                Line(CX - Sign * 6, CY + 1, End, CY + 1, Ice, 2.1f);
                Line(End, CY + 1, End - Sign * 5, CY - 4, Ice, 2.1f);
                Line(End, CY + 1, End - Sign * 5, CY + 6, Ice, 2.1f);
            }
            else
                Text(SchoolHintKeyLabel(Key), CX, Y + 8, 15, White, 1, true);
        }
        else if (Dpad)
        {
            // подсвечиваем нужную сторону крестовины
            Round(CX - 5, Y, 10, 32, 3, Muted);
            Round(CX - 16, Y + 11, 32, 10, 3, Muted);
            Round(CX - 4, Y + 1, 8, 30, 2, Track);
            Round(CX - 15, Y + 12, 30, 8, 2, Track);
            float PX = CX - 4, PY = Y + 1;
            if (Key == K::DDown)
                PY = Y + 23;
            else if (Key == K::DLeft)
            {
                PX = CX - 15;
                PY = Y + 12;
            }
            else if (Key == K::DRight)
            {
                PX = CX + 7;
                PY = Y + 12;
            }
            Round(PX, PY, 8, 8, 2, Ice);
        }
        else
        {
            // рисуем контур кнопки и её подпись
            Round(X, Y + 3, A, 32, 7, C(7, 15, 21));
            Round(X, Y, A, 30, 7, C(98, 132, 147));
            Round(X + 1, Y + 1, A - 2, 28, 6, C(34, 54, 64));
            Text(SchoolHintKeyLabel(Key), CX, Y + 6, 16, White, 1, true);
        }
    }

    void KeyRow(const TArray<ESchoolHintKey>& Keys, float Center, float Y)
    {
        if (Keys.IsEmpty())
            return;
        float Width = 0;
        for (auto Key : Keys)
            Width += KeyWidth(Key);
        Width += 18.f * (Keys.Num() - 1);
        float X = Center - Width * .5f;
        for (int32 I = 0; I < Keys.Num(); ++I)
        {
            const float A = KeyWidth(Keys[I]);
            KeyGlyph(Keys[I], X, Y);
            X += A;
            if (I + 1 < Keys.Num())
            {
                Text(TEXT("+"), X + 9, Y + 6, 15, Muted, 1, true);
                X += 18;
            }
        }
    }

    void CheckLamp(float X, float Y, float A, const TCHAR* Caption, bool Good)
    {
        const FLinearColor Col = Good ? Green : Red;
        FLinearColor Bg = FMath::Lerp(C(23, 40, 48), Col, .16f);
        Bg.A = 1.f;
        Round(X, Y, A, 25, 7, Bg);
        Text(Caption, X + A * .5f, Y + 3, 14, Col, 1, true);
    }

    void Round(float X, float Y, float A, float B, float R, FLinearColor Col)
    {
        if (A <= 0 || B <= 0)
            return;
        R = FMath::Clamp(R, 0.f, .5f * FMath::Min(A, B));
        TArray<FVector2D, TInlineAllocator<40>> Points;
        const FVector2D Centers[] = {FVector2D(X + A - R, Y + R), FVector2D(X + A - R, Y + B - R),
                                     FVector2D(X + R, Y + B - R), FVector2D(X + R, Y + R)};
        for (int K = 0; K < 4; ++K)
            for (int J = 0; J <= 8; ++J)
            {
                const float A0 = FMath::DegreesToRadians(-90.f + K * 90.f + J * 90.f / 8.f);
                Points.Add(Centers[K] + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * R);
            }
        TArray<FCanvasUVTri> List;
        List.Reserve(Points.Num() * 3);
        const FVector2D Mid(X + A * .5f, Y + B * .5f);
        FLinearColor Clear = Col;
        Clear.A = 0;
        for (int J = 0; J < Points.Num(); ++J)
        {
            const FVector2D P = Points[J], Q = Points[(J + 1) % Points.Num()];
            Tri(List, Mid, P, Q, Col, Col, Col);

            // делаем края значка плавными
            const FVector2D P1 = P + (P - Mid).GetSafeNormal() * .75f,
                            Q1 = Q + (Q - Mid).GetSafeNormal() * .75f;
            Tri(List, P, P1, Q1, Col, Clear, Clear);
            Tri(List, P, Q1, Q, Col, Clear, Col);
        }
        Mesh(List);
    }

    void Panel(float X, float Y, float A, float B)
    {
        Round(X + 2, Y + 4, A, B, 18, C(0, 0, 0, .24f));
        Round(X, Y, A, B, 18, Dark);
        Round(X + 1, Y + 1, A - 2, B - 2, 17, C(17, 26, 37, .45f));
    }

    void Text(const FString& T, float X, float Y, float Size, FLinearColor Col = White, int Align = 0,
              bool Bold = false)
    {
        if (T.IsEmpty())
            return;

        // выводим подписи поверх рисунка
        if (Labels)
        {
            FSchoolHUDLabel L;
            L.Text = T;
            L.Position = FVector2D(X * S, Y * S);
            L.PixelHeight = Size * S;
            L.Color = Col;
            L.Align = Align;
            L.bBold = Bold;
            Labels->Add(MoveTemp(L));
            return;
        }
        // если слой текста недоступен, рисуем подпись сразу
        UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
        if (!Font)
            return;
        const float FontScale = Size * S / FMath::Max(1.f, Font->GetMaxCharHeight());
        float TW = 0, TH = 0;
        Cv->StrLen(Font, T, TW, TH);
        float Left = X * S;
        if (Align == 1)
            Left -= TW * FontScale * .5f;
        else if (Align == 2)
            Left -= TW * FontScale;
        FCanvasTextItem Item(FVector2D(Left, Y * S), FText::FromString(T), Font, Col);
        Item.Scale = FVector2D(FontScale, FontScale);
        Cv->DrawItem(Item);
    }

    void Arc(float X, float Y, float R, float Width, float Start, float Sweep, FLinearColor Col)
    {
        if (Sweep <= .01f)
            return;
        int32 N = FMath::Clamp(FMath::CeilToInt(Sweep / 3.f), 2, 124);
        TArray<FCanvasUVTri> List;
        List.Reserve(N * 6);
        const float Rin = R - Width * .5f, Rout = R + Width * .5f, Feather = .8f;
        const float Rad[] = {Rin - Feather, Rin, Rout, Rout + Feather};
        FLinearColor Zero = Col;
        Zero.A = 0;
        const FLinearColor Colors[] = {Zero, Col, Col, Zero};
        auto V = [&](float A, float D)
        {
            float Z = FMath::DegreesToRadians(A);
            return FVector2D(X + D * FMath::Cos(Z), Y + D * FMath::Sin(Z));
        };
        for (int I = 0; I < N; ++I)
        {
            float A = Start + Sweep * I / N, B = Start + Sweep * (I + 1) / N;
            for (int K = 0; K < 3; ++K)
            {
                FVector2D U = V(A, Rad[K]), V0 = V(B, Rad[K]), U1 = V(A, Rad[K + 1]), V1 = V(B, Rad[K + 1]);
                Tri(List, U, V0, V1, Colors[K], Colors[K], Colors[K + 1]);
                Tri(List, U, V1, U1, Colors[K], Colors[K + 1], Colors[K + 1]);
            }
        }
        Mesh(List);
    }

    void Bar(float X, float Y, float A, float B, float Value, FLinearColor Col)
    {
        Round(X, Y, A, B, B * .5f, Track);
        if (Value > 0)
            Round(X, Y, A * FMath::Clamp(Value, 0.f, 1.f), B, B * .5f, Col);
    }

    void Vertical(float X, float Y, float A, float B, float Value, FLinearColor Col)
    {
        Round(X, Y, A, B, 5, Track);
        const float F = FMath::Clamp(Value, 0.f, 1.f);
        if (F > .001f)
            Round(X + 1, Y + B - (B - 2) * F - 1, A - 2, (B - 2) * F, 4, Col);
        for (int I = 1; I < 4; ++I)
            Box(X + 2, Y + B * I / 4.f, A - 4, 1, C(9, 15, 23, .50f));
    }

    void Signal(float X, float Y, float A, const TCHAR* T, bool Enabled, float Env, float Time,
                FLinearColor Col)
    {
        const float P = .82f + .18f * FMath::Sin(Time * 2.f * PI * 1.7f);
        const float U = Enabled ? FMath::Clamp(Env, 0.f, 1.f) : 0.f;
        FLinearColor Fill = FMath::Lerp(Inset, Col, .23f * U * P);
        Fill.A = .95f;
        Round(X, Y, A, 28, 8, Fill);
        if (U > .015f)
        {
            FLinearColor Glow = Col;
            Glow.A = .15f * U;
            Round(X - 2, Y - 2, A + 4, 32, 10, Glow);
            Round(X + 7, Y + 24, (A - 14) * FMath::Clamp(U * P, 0.f, 1.f), 2, 1, Col);
        }
        Text(T, X + A * .5f, Y + 5, 16, FMath::Lerp(Enabled ? Muted : Dim, Col, U), 1, true);
        if (!Enabled)
            Line(X + 9, Y + 21, X + A - 9, Y + 7, Dim, 1);
    }

    void Lamp(float X, float Y, float A, const TCHAR* T, bool On, FLinearColor Col)
    {
        const FLinearColor Off = C(132, 155, 167);
        FLinearColor Bg = FMath::Lerp(C(23, 40, 48), Col, On ? .18f : 0.f);
        Bg.A = 1.f;
        Round(X, Y, A, 25, 7, Bg);
        Text(T, X + A * .5f, Y + 5, 14, On ? Col : Off, 1, true);
    }
};

// иллюстрации и текст для экрана теории
void TheoryParagraph(FPaint& P, const FString& Value, float X, float Y, float Size, int32 MaxChars,
                     float LineHeight, FLinearColor Color, bool Bold = false)
{
    TArray<FString> Words;
    Value.ParseIntoArray(Words, TEXT(" "), true);
    FString Row;
    for (const FString& Word : Words)
    {
        if (!Row.IsEmpty() && Row.Len() + Word.Len() + 1 > MaxChars)
        {
            P.Text(Row, X, Y, Size, Color, 0, Bold);
            Y += LineHeight;
            Row.Reset();
        }
        if (!Row.IsEmpty())
            Row += TEXT(" ");
        Row += Word;
    }
    if (!Row.IsEmpty())
        P.Text(Row, X, Y, Size, Color, 0, Bold);
}

// схема объясняет манёвр
void TheoryDiagram(FPaint& P, int32 Zone, float X, float Y, float A, float B, bool Explain = true)
{
    P.Round(X, Y, A, B, 12, C(23, 43, 51));
    auto Line = [&](float X0, float Y0, float X1, float Y1, FLinearColor Color, float T = 2.f)
    { P.Line(X + X0, Y + Y0, X + X1, Y + Y1, Color, T); };
    auto Rect = [&](float PX, float PY, float PW, float PH, FLinearColor Col, float Radius = 2.f)
    { P.Round(X + PX, Y + PY, PW, PH, Radius, Col); };
    auto Car = [&](float PX, float PY, float PW, float PH, FLinearColor Color)
    {
        Rect(PX - 4, PY + 5, 5, PH * .27f, C(10, 21, 28));
        Rect(PX + PW - 1, PY + 5, 5, PH * .27f, C(10, 21, 28));
        Rect(PX - 4, PY + PH * .68f, 5, PH * .27f, C(10, 21, 28));
        Rect(PX + PW - 1, PY + PH * .68f, 5, PH * .27f, C(10, 21, 28));
        Rect(PX, PY, PW, PH, Color, 7);
        Rect(PX + PW * .15f, PY + PH * .18f, PW * .7f, PH * .23f, C(15, 35, 46), 4);
        Rect(PX + PW * .15f, PY + PH * .70f, PW * .7f, PH * .14f, C(15, 35, 46), 3);
    };
    auto Arrow = [&](float X0, float Y0, float X1, float Y1, FLinearColor Col)
    {
        Line(X0, Y0, X1, Y1, Col, 3);
        const FVector2D V = FVector2D(X1 - X0, Y1 - Y0).GetSafeNormal();
        const FVector2D N(-V.Y, V.X);
        const FVector2D End(X1, Y1), P0 = End - V * 10 + N * 6, P1 = End - V * 10 - N * 6;
        Line(X1, Y1, P0.X, P0.Y, Col, 3);
        Line(X1, Y1, P1.X, P1.Y, Col, 3);
    };

    P.Text(TEXT("СХЕМА УПРАЖНЕНИЯ"), X + 16, Y + 14, 12, Ice, 0, true);
    if (Zone == 2)
    {
        Rect(35, 50, 245, 268, Track, 6);
        Rect(260, 50, 12, 268, C(113, 131, 140));
        Line(194, 65, 194, 310, Muted, 1.4f);
        Car(208, 74, 40, 83, Dim);
        Rect(201, 170, 54, 132, C(33, 81, 66, .85f));
        Line(201, 170, 255, 170, Green);
        Line(201, 302, 255, 302, Green);
        Line(201, 170, 201, 302, Green);
        Line(255, 170, 255, 302, Green);
        Car(106, 80, 40, 85, Ice);
        Line(89, 145, 181, 145, Amber, 2);
        Arrow(126, 172, 140, 216, Ice);
        Arrow(140, 216, 205, 252, Ice);
        if (Explain)
            P.Text(TEXT("Задняя ось"), X + 43, Y + 152, 12, Amber);
    }
    else if (Zone == 3)
    {
        Rect(23, 50, 270, 268, Track, 6);
        for (int32 I = 0; I < 3; ++I)
        {
            const float PX = 39 + I * 79.f;
            Rect(PX, 209, 75, 92, I == 1 ? C(36, 88, 70) : C(49, 62, 70), 3);
            Line(PX, 209, PX, 301, Muted, 1.5f);
            Line(PX, 301, PX + 75, 301, Muted, 1.5f);
        }
        Line(272, 209, 272, 301, Muted, 1.5f);
        Rect(184, 75, 83, 38, Ice, 7);
        Rect(204, 81, 21, 26, C(15, 35, 46), 4);
        Line(194, 57, 194, 145, Amber, 2);
        Arrow(193, 124, 159, 165, Ice);
        Arrow(159, 165, 153, 222, Ice);
        Car(133, 222, 41, 70, C(49, 130, 94));
        P.Text(TEXT("Начало поворота"), X + 42, Y + 145, 12, Amber);
    }
    else if (Zone == 4)
    {
        Line(26, 262, 76, 262, Muted, 4);
        Line(76, 262, 190, 154, Muted, 4);
        Line(190, 154, 234, 154, Muted, 4);
        Line(234, 154, 290, 207, Muted, 4);
        // показываем положение машины на склоне
        Line(153, 177, 170, 194, Amber, 4);
        Rect(92, 197, 58, 27, Ice, 6);
        P.Arc(X + 105, Y + 225, 8, 2, 0, 360, White);
        P.Arc(X + 137, Y + 225, 8, 2, 0, 360, White);
        Arrow(151, 187, 162, 183, Green);
        if (Explain)
            P.Text(TEXT("10–100 см"), X + 162, Y + 110, 18, Green, 1, true);
        if (Explain)
            P.Text(TEXT("Перед линией"), X + 162, Y + 133, 13, Muted, 1);
        if (Explain)
            P.Text(TEXT("Откат ≤ 30 см"), X + A * .5f, Y + 295, 16, White, 1, true);
    }
    else if (Zone == 5)
    {
        Rect(24, 92, 269, 148, Track, 6);
        for (int32 I = 0; I < 3; ++I)
        {
            const float PX = 73 + I * 78;
            Rect(PX, 96, 23, 140, C(159, 121, 42));
            for (int32 J = 0; J < 6; ++J)
                Rect(PX + 2, 100 + J * 22, 19, 10, Amber);
        }
        Rect(30, 151, 35, 24, Ice, 5);
        Arrow(41, 193, 111, 193, Green);
        if (Explain)
            P.Text(TEXT("До 15 км/ч"), X + A * .5f, Y + 263, 21, Green, 1, true);
        if (Explain)
            P.Text(TEXT("Снизь скорость заранее"), X + A * .5f, Y + 290, 14, Muted, 1);
    }
    else if (Zone == 6)
    {
        Rect(54, 48, 210, 270, Track, 6);
        Line(60, 52, 60, 313, Muted, 2);
        Line(258, 52, 258, 313, Muted, 2);
        for (int32 I = 0; I < 6; ++I)
        {
            const float CY = 74 + I * 43;
            P.Arc(X + 159, Y + CY, 7, 3, 0, 360, Amber);
            if (I < 5)
                Arrow(I % 2 ? 213 : 105, CY, I % 2 ? 105 : 213, CY + 43, Ice);
        }
        if (Explain)
            P.Text(TEXT("Чередуй стороны"), X + A * .5f, Y + 329, 13, Muted, 1);
    }
    else if (Zone == 8)
    {
        Rect(70, 50, 180, 270, Track, 6);
        Rect(70, 50, 180, 176, C(36, 82, 103), 5);
        Line(70, 226, 250, 226, Ice, 3);
        Car(135, 232, 44, 74, Ice);
        Arrow(157, 226, 157, 167, Green);
        Arrow(175, 213, 225, 213, Amber);
        if (Explain)
            P.Text(TEXT("Импульс задней оси"), X + A * .5f, Y + 116, 13, White, 1);
        P.Text(TEXT("Сухой подъезд"), X + A * .5f, Y + 329, 13, Muted, 1);
    }
    else if (Zone == 9)
    {
        const float CX = X + 159, CY = Y + 186;
        P.Arc(CX, CY, 102, 49, 0, 360, Track);
        P.Arc(CX, CY, 102, 49, -90, 180, C(36, 82, 103));
        P.Arc(CX, CY, 102, 2, 0, 360, Ice);
        P.Arc(CX, CY, 128, 2, 0, 360, Muted);
        P.Arc(CX, CY, 77, 2, 0, 360, Muted);
        Arrow(250, 156, 250, 206, Green);
        if (Explain)
            P.Text(TEXT("1 круг"), CX, CY - 17, 25, White, 1, true);
        if (Explain)
            P.Text(TEXT("35–48 км/ч"), CX, CY + 18, 15, Muted, 1);
    }
    else if (Zone == 7)
    {
        Rect(37, 50, 244, 268, Track, 6);
        Car(139, 236, 40, 67, Ice);
        Car(139, 141, 40, 67, Red);
        Arrow(164, 229, 224, 190, Green);
        Arrow(224, 190, 224, 111, Green);
        Arrow(224, 111, 163, 72, Green);
        if (Explain)
            P.Text(TEXT("Объезд справа"), X + 166, Y + 329, 13, Muted, 1);
    }
    else if (Zone == 10)
    {
        Rect(109, 49, 103, 269, Track, 4);
        Rect(24, 133, 269, 105, Track, 4);
        Line(27, 189, 102, 189, Muted, 1.4f);
        Line(160, 49, 160, 127, Muted, 1.4f);
        Line(160, 244, 160, 313, Muted, 1.4f);
        Line(93, 193, 93, 236, White, 4);
        Rect(65, 145, 20, 45, C(10, 21, 28), 5);
        P.Arc(X + 75, Y + 155, 5, 3, 0, 360, Red);
        P.Arc(X + 75, Y + 168, 5, 2, 0, 360, Dim);
        P.Arc(X + 75, Y + 181, 5, 2, 0, 360, Dim);
        Rect(35, 205, 50, 24, Ice, 5);
        Arrow(105, 215, 179, 215, Green);
        Arrow(179, 215, 179, 296, Green);
        Car(117, 67, 30, 56, Dim);
        P.Text(TEXT("Стоп-линия"), X + 30, Y + 250, 12, White);
    }
    else
    {
        Rect(57, 49, 206, 270, Track, 6);
        Line(161, 49, 161, 319, Muted, 1.5f);
        for (int32 I = 0; I < 7; ++I)
            Rect(63 + I * 28, 135, 18, 65, White, 1);
        Car(185, 235, 37, 64, Ice);
        Line(169, 214, 254, 214, Amber, 3);
        P.Arc(X + 124, Y + 152, 8, 3, 0, 360, Green);
        Line(124, 161, 124, 183, Green, 3);
        Line(112, 170, 136, 170, Green, 3);
        Line(124, 183, 113, 196, Green, 3);
        Line(124, 183, 135, 196, Green, 3);
        Arrow(144, 178, 190, 178, Green);
        if (Explain)
            P.Text(TEXT("Дождись освобождения"), X + A * .5f, Y + 329, 13, Muted, 1);
    }
}

// источники изображений указаны в списке авторов
// сохраняем пропорции дорожных знаков
bool TheoryPicture(FPaint& P, const FString& Name, float X, float Y, float A, float B)
{
    auto* Tex = P.HUD->GetTheoryImage(Name);
    if (!Tex || !Tex->GetResource())
        return false;
    const float Scale = FMath::Min(A / Tex->GetSizeX(), B / Tex->GetSizeY());
    const float Width = Tex->GetSizeX() * Scale, Height = Tex->GetSizeY() * Scale;
    FCanvasTileItem Item(FVector2D((X + (A - Width) * .5f) * P.S, (Y + (B - Height) * .5f) * P.S),
                         Tex->GetResource(), FVector2D(Width * P.S, Height * P.S), FLinearColor::White);
    Item.BlendMode = SE_BLEND_Translucent;
    P.Cv->DrawItem(Item);
    return true;
}

void TheoryPictureCredit(FPaint& P, const FString& Name, float X, float Y, float A)
{
    FString Credit;
    if (Name == TEXT("PhotoZebra"))
        Credit = TEXT("Tom Thiel · CC BY 2.0");
    else if (Name == TEXT("PhotoSignal"))
        Credit = TEXT("Artyom Svetlov · CC BY 4.0");
    else if (Name == TEXT("SignNoEntry"))
        Credit = TEXT("Flrn · Public domain");
    else if (Name == TEXT("SignPriority") || Name == TEXT("SignYield"))
        Credit = TEXT("Юкатан · CC BY-SA 3.0");
    else
        Credit = TEXT("Nikolaev · CC BY-SA 3.0");
    P.Text(Credit, X + A * .5f, Y, 11, Muted, 1);
}

void DrawSituation(FPaint& P, int32 Index, float X, float Y, bool Explain)
{
    // показываем машины на перекрёстке сверху
    // стрелки показывают, куда собирается ехать каждый водитель
    const float A = 338;
    P.Round(X, Y, A, 376, 12, C(23, 43, 51));
    auto Rect = [&](float x, float y, float w, float h, FLinearColor c, float r = 3.f)
    { P.Round(X + x, Y + y, w, h, r, c); };
    auto Line = [&](float x, float y, float x1, float y1, FLinearColor c, float w = 2.f)
    { P.Line(X + x, Y + y, X + x1, Y + y1, c, w); };
    auto Arrow = [&](float x, float y, float x1, float y1, FLinearColor c)
    {
        Line(x, y, x1, y1, c, 3);
        const FVector2D V = FVector2D(x1 - x, y1 - y).GetSafeNormal(), N(-V.Y, V.X), E(x1, y1);
        const auto L = E - V * 10 + N * 6, R = E - V * 10 - N * 6;
        Line(x1, y1, L.X, L.Y, c, 3);
        Line(x1, y1, R.X, R.Y, c, 3);
    };
    P.Text(TEXT("ДОРОЖНАЯ СИТУАЦИЯ"), X + 16, Y + 14, 12, Ice, 0, true);
    Rect(111, 47, 114, 276, Track);
    Rect(28, 128, 282, 114, Track);
    Line(168, 49, 168, 122, Muted);
    Line(168, 248, 168, 320, Muted);
    Line(30, 185, 105, 185, Muted);
    Line(231, 185, 308, 185, Muted);
    Rect(183, 257, 28, 57, Ice, 6);
    Rect(187, 263, 20, 13, C(16, 35, 43));
    if (Index == 1)
    {
        Rect(124, 64, 28, 57, Red, 6);
        Rect(128, 101, 20, 13, C(16, 35, 43));
        Arrow(138, 121, 138, 183, Red);
        Arrow(197, 251, 197, 173, Ice);
        Arrow(197, 173, 84, 173, Ice);
    }
    else if (Index == 3)
    {
        Arrow(197, 251, 197, 201, Ice);
        Line(172, 243, 222, 243, White, 4);
        Rect(232, 246, 18, 55, C(9, 20, 27), 5);
        P.Arc(X + 241, Y + 256, 5, 4, 0, 360, Red);
        P.Arc(X + 241, Y + 274, 5, 2, 0, 360, Dim);
        P.Arc(X + 241, Y + 292, 5, 2, 0, 360, Dim);
        TheoryPicture(P, TEXT("SignPriority"), 259, 251, 47, 47);
    }
    else
    {
        Rect(242, 142, 58, 28, Red, 6);
        Rect(248, 146, 13, 20, C(16, 35, 43));
        Arrow(239, 156, 175, 156, Red);
        Arrow(197, 251, 197, 201, Ice);
        if (Index == 2)
            TheoryPicture(P, TEXT("SignYield"), 232, 250, 51, 48);
    }
    P.Text(TEXT("Синий — твой автомобиль"), X + A * .5f, Y + 334, 14, White, 1);
    if (Explain)
        P.Text(Index == 0   ? TEXT("Уступи справа")
               : Index == 1 ? TEXT("Уступи встречному")
               : Index == 2 ? TEXT("Уступи главной дороге")
                            : TEXT("Стоп перед линией"),
               X + A * .5f, Y + 354, 12, Green, 1, true);
}

void DrawTheoryIllustration(FPaint& P, const FSchoolTheorySession& S, float X, float Y, bool Reading,
                            bool Feedback)
{
    if (S.Zone == 13)
    {
        P.Round(X, Y, 338, 376, 12, C(23, 43, 51));
        P.Text(TEXT("ИЗОБРАЖЕНИЕ ЗНАКА"), X + 16, Y + 14, 12, Ice, 0, true);
        const TCHAR* Keys[] = {TEXT("SignPriority"), TEXT("SignYield"), TEXT("SignStop"), TEXT("SignNoEntry"),
                               TEXT("SignCrossing")};
        if (Reading && S.Page == 0)
        {
            for (int32 I = 0; I < 3; ++I)
            {
                const float PY = Y + 44 + I * 108;
                TheoryPicture(P, Keys[I], X + 20, PY, 89, 89);
                P.Text(I == 0   ? TEXT("2.1 Главная дорога")
                       : I == 1 ? TEXT("2.4 Уступите дорогу")
                                : TEXT("2.5 STOP"),
                       X + 121, PY + 21, 15, White, 0, true);
                P.Text(I < 2 ? TEXT("Юкатан") : TEXT("Nikolaev"), X + 121, PY + 45, 12, Muted);
                P.Text(TEXT("CC BY-SA 3.0"), X + 121, PY + 64, 11, Muted);
            }
        }
        else
        {
            const int32 Index = Reading ? (S.Page == 1 ? 3 : 4) : FMath::Clamp(S.Question, 0, 4);
            const FString Key = Keys[Index];
            if (!TheoryPicture(P, Key, X + 41, Y + 62, 256, 256))
                P.Text(TEXT("Изображение недоступно"), X + 169, Y + 174, 16, Amber, 1, true);
            TheoryPictureCredit(P, Key, X, Y + 337, 338);
        }
        return;
    }
    if (S.Zone == 14)
    {
        const int32 Index = Reading ? (S.Page == 0 ? 0 : S.Page == 1 ? 3 : 4) : S.Question;
        if (Index < 4)
            DrawSituation(P, Index, X, Y, Reading || Feedback);
        else
        {
            P.Round(X, Y, 338, 376, 12, C(23, 43, 51));
            P.Text(TEXT("ПЕРЕХОД В МУРМАНСКЕ"), X + 16, Y + 14, 12, Ice, 0, true);
            TheoryPicture(P, TEXT("PhotoZebra"), X + 13, Y + 49, 312, 237);
            TheoryPictureCredit(P, TEXT("PhotoZebra"), X, Y + 306, 338);
            P.Text(TEXT("Условия заданы в тексте"), X + 169, Y + 333, 13, Muted, 1);
        }
        return;
    }
    if ((S.Zone == 11 && (Reading && S.Page == 1 || !Reading && S.Question == 2)))
    {
        P.Round(X, Y, 338, 376, 12, C(23, 43, 51));
        P.Text(TEXT("РЕГУЛИРУЕМЫЙ ПЕРЕХОД"), X + 16, Y + 14, 12, Ice, 0, true);
        TheoryPicture(P, TEXT("PhotoSignal"), X + 13, Y + 49, 312, 237);
        TheoryPictureCredit(P, TEXT("PhotoSignal"), X, Y + 306, 338);
        P.Text(TEXT("Фото — пример дорожной среды"), X + 169, Y + 333, 12, Muted, 1);
        return;
    }
    // показываем схему выбранного упражнения
    TheoryDiagram(P, S.Zone, X, Y, 338, 376, Reading || Feedback);
}

void DrawDriverAssistBriefing(FPaint& P, const FSchoolTheorySession& S, ESchoolHintDevice Device)
{
    static const struct
    {
        const TCHAR* System;
        const TCHAR* Title;
        const TCHAR* Illustration;
        const TCHAR* Description;
    } Cards[] = {
        {TEXT("ABS"), TEXT("Управление при торможении"), TEXT("AssistLesson/abs"),
         TEXT("Когда колесо может заблокироваться, ABS на короткое время уменьшает тормозное усилие на нём. Это помогает сохранить управление.")},
        {TEXT("ESC"), TEXT("Устойчивость в повороте"), TEXT("AssistLesson/esc"),
         TEXT("Если машина отклоняется от траектории, заданной рулём, ESC подтормаживает отдельные колёса и может снизить тягу.")},
        {TEXT("TCS"), TEXT("Контроль пробуксовки"), TEXT("AssistLesson/tc"),
         TEXT("При пробуксовке ведущих колёс TCS уменьшает тягу, помогая шинам восстановить сцепление с дорогой.")},
    };

    constexpr float Width = 1480.f, Height = 760.f, Gap = 20.f, CardHeight = 468.f;
    const float X = (P.W - Width) * .5f, Y = (P.H - Height) * .5f;
    const float CardWidth = (Width - 2 * Gap) / UE_ARRAY_COUNT(Cards);
    const float CardY = Y + 137.f;

    P.Box(0, 0, P.W, P.H, C(16, 23, 30));
    P.Text(TEXT("Контраварийное вождение"), X, Y, 20, Ice, 0, true);
    P.Text(TEXT("Помощники водителя"), X, Y + 27, 49, White, 0, true);
    P.Text(TEXT("Как меняется поведение машины при торможении, в повороте и при разгоне"),
           X, Y + 93, 21, Muted);

    float CX = X;
    for (const auto& Card : Cards)
    {
        constexpr float Padding = 21.f;
        P.Round(CX, CardY, CardWidth, CardHeight, 19, C(45, 59, 72));
        P.Round(CX + 1, CardY + 1, CardWidth - 2, CardHeight - 2, 18, C(23, 32, 41));
        P.Text(Card.System, CX + Padding, CardY + 17, 35, Ice, 0, true);
        P.Text(Card.Title, CX + Padding, CardY + 66, 23, White, 0, true);
        TheoryPicture(P, Card.Illustration, CX + 14, CardY + 100, CardWidth - 28, 248);
        TheoryParagraph(P, Card.Description, CX + Padding, CardY + 361, 19, 40, 25, Muted);
        CX += CardWidth + Gap;
    }

    P.Line(X, Y + 630, X + Width, Y + 630, Edge, 1);
    P.Text(TEXT("После тренировки ты проедешь тот же участок с помощниками, затем с отключёнными системами."),
           X, Y + 647, 18, Muted);
    using K = ESchoolHintKey;
    const bool KB = Device == ESchoolHintDevice::Keyboard;
    const bool Sony = Device == ESchoolHintDevice::DualSense;
    P.KeyGlyph(KB ? K::Escape : Sony ? K::Circle : K::PadB, X, Y + 696);
    P.Text(TEXT("К занятиям"), X + 76, Y + 701, 16, Muted);
    if (!S.ServerNotice.IsEmpty())
        P.Text(S.ServerNotice, X + 250, Y + 701, 16, Amber);
    const float ButtonX = X + Width - 330;
    P.Round(ButtonX, Y + 687, 330, 53, 12, C(28, 87, 97));
    P.KeyGlyph(KB ? K::Enter : Sony ? K::Cross : K::PadA, ButtonX + 12, Y + 697);
    P.Text(TEXT("Начать тренировку"), ButtonX + 95, Y + 699, 21, White, 0, true);
}

void DrawSchoolTheory(FPaint& P, const FSchoolTheorySession& S, ESchoolHintDevice Device)
{
    const auto* Module = FindSchoolTheory(S.Zone);
    if (!Module)
        return;
    if (S.bDriverAssistBriefing)
    {
        DrawDriverAssistBriefing(P, S, Device);
        return;
    }

    const float A = 1160.f, B = 694.f, X = (P.W - A) * .5f, Y = (P.H - B) * .5f;
    P.Box(0, 0, P.W, P.H, C(10, 23, 30, .76f));
    P.Round(X, Y, A, B, 16, C(19, 37, 44, .99f));
    P.Text(TEXT("АВТОШКОЛА   /   УЧЕБНАЯ ПРОГРАММА"), X + 32, Y + 23, 14, Ice, 0, true);
    P.Text(Module->Title, X + 32, Y + 49, 32, White, 0, true);
    P.Line(X + 32, Y + 99, X + A - 32, Y + 99, Edge, 1);

    const bool Reading = S.Screen == ESchoolTheoryScreen::Reading;
    const bool Result = S.Screen == ESchoolTheoryScreen::Result;
    const bool Feedback = S.Screen == ESchoolTheoryScreen::Feedback;
    const FString Stage =
        Reading  ? FString::Printf(TEXT("ТЕОРИЯ  %d / %d"), S.Page + 1, Module->Pages.Num())
        : Result ? TEXT("РЕЗУЛЬТАТ")
                 : FString::Printf(TEXT("ПРОВЕРКА ЗНАНИЙ  %d / %d"), S.Question + 1, Module->Questions.Num());
    P.Text(Stage, X + A - 32, Y + 28, 15, Muted, 2, true);

    if (Reading)
    {
        const auto& Page = Module->Pages[S.Page];
        P.Text(Page.Title, X + 34, Y + 131, 29, White, 0, true);
        TheoryParagraph(P, Page.Text, X + 34, Y + 190, 21, 55, 33, White);
        P.Round(X + 34, Y + 439, 714, 63, 8, C(27, 52, 59));
        P.Text(TEXT("ОСНОВАНИЕ"), X + 49, Y + 450, 11, Ice, 0, true);
        TheoryParagraph(P, Page.Source, X + 49, Y + 469, 14, 75, 19, Muted);
        DrawTheoryIllustration(P, S, X + 788, Y + 131, true, false);
        P.Text(S.Zone >= 13 ? TEXT("Источники и лицензии — в проекте") : TEXT("Иллюстрация к учебной теме"),
               X + 957, Y + 518, 13, Muted, 1);

        for (int32 I = 0; I < Module->Pages.Num(); ++I)
            P.Round(X + 34 + I * 104, Y + 563, 96, 5, 2.5f, I <= S.Page ? Ice : Track);
    }
    else if (!Result)
    {
        const auto& Question = Module->Questions[S.Question];
        TheoryParagraph(P, Question.Text, X + 34, Y + 122, 23, 56, 28, White, true);
        DrawTheoryIllustration(P, S, X + 788, Y + 107, false, Feedback);
        for (int32 I = 0; I < Question.Choices.Num(); ++I)
        {
            const float CY = Y + 220 + I * 77.f;
            const bool Current = I == S.Selected;
            const bool Correct = Feedback && I == Question.Correct;
            const bool Wrong = Feedback && Current && !Correct;
            const FLinearColor Color = Correct ? Green : Wrong ? Red : Current ? Ice : Muted;
            P.Round(X + 34, CY, 732, 69, 8,
                    Correct   ? C(26, 71, 56)
                    : Wrong   ? C(77, 42, 45)
                    : Current ? C(36, 66, 76)
                              : C(29, 48, 57));
            P.Round(X + 46, CY + 18, 34, 34, 7, Color);
            P.Text(FString::FromInt(I + 1), X + 63, CY + 24, 19, C(13, 28, 35), 1, true);
            TheoryParagraph(P, Question.Choices[I], X + 100, CY + 10, 18, 53, 22, White, Current || Correct);
        }
        if (Feedback)
        {
            const bool Correct = S.Answers.Last() == Question.Correct;
            P.Round(X + 34, Y + 485, A - 68, 104, 9, Correct ? C(27, 63, 54) : C(61, 44, 43));
            P.Text(Correct ? TEXT("Верно") : TEXT("Неверно — разбор ответа"), X + 51, Y + 494, 18,
                   Correct ? Green : Amber, 0, true);
            TheoryParagraph(P, Question.Explanation, X + 51, Y + 519, 16, 105, 21, White);
            P.Text(Question.Source, X + 51, Y + 571, 12, Muted);
        }
        else
            P.Text(TEXT("Выбери один вариант и подтверди ответ"), X + 34, Y + 493, 18, Muted);

        for (int32 I = 0; I < Module->Questions.Num(); ++I)
        {
            const bool Answered = S.Answers.IsValidIndex(I);
            const FLinearColor Color = Answered ? (S.bServerMode ? Ice : S.IsCorrect(I) ? Green : Red)
                                       : I == S.Question ? Ice
                                                         : Track;
            P.Round(X + A - 32 - (Module->Questions.Num() - I) * 42, Y + 78, 33, 5, 2.5f, Color);
        }
    }
    else if (S.bServerMode && S.ServerScore < 0)
    {
        P.Text(TEXT("Проверка на сервере"), X + 425, Y + 144, 29, White, 0, true);
        TheoryParagraph(P, S.ServerNotice.IsEmpty() ? TEXT("Ожидаем подтверждения...") : S.ServerNotice,
                        X + 425, Y + 205, 20, 50, 29, White);
        P.Text(TEXT("Оценка появится после ответа сервера"), X + 425, Y + 340, 18, Muted);
    }
    else
    {
        const bool Passed = S.Passed();
        const float CX = X + 230, CY = Y + 312;
        P.Arc(CX, CY, 118, 12, 0, 360, Track);
        P.Arc(CX, CY, 118, 12, 0, 360.f * S.CorrectCount() / Module->Questions.Num(), Passed ? Green : Amber);
        P.Text(FString::Printf(TEXT("%d / %d"), S.CorrectCount(), Module->Questions.Num()), CX, CY - 35, 46,
               White, 1, true);
        P.Text(TEXT("Верных ответов"), CX, CY + 27, 17, Muted, 1);
        P.Text(Passed ? TEXT("Теория пройдена") : TEXT("Нужно повторить материал"), X + 425, Y + 144, 29,
               Passed ? Green : Amber, 0, true);
        TheoryParagraph(
            P,
            Passed
                ? (IsTheoryOnly(S.Zone)
                       ? TEXT("Тема освоена. Вернись в меню и продолжи учебную программу.")
                        : IsDriverAssistLesson(S.Zone)
                            ? TEXT("Перед вождением посмотри, как работают ABS, ESC и TCS.")
                            : TEXT("Следующий этап — вождение с подсказками. После него начнётся самостоятельная практика."))
                : TEXT(
                      "Для допуска к вождению нужны минимум четыре правильных ответа. Вернись к теории и пройди тест заново."),
            X + 425, Y + 201, 20, 60, 29, White);
        P.Text(TEXT("Результаты по вопросам"), X + 425, Y + 310, 16, Muted, 0, true);
        for (int32 I = 0; I < Module->Questions.Num(); ++I)
        {
            const bool Correct = S.IsCorrect(I);
            const float BX = X + 425 + I * 118;
            P.Round(BX, Y + 346, 100, 66, 8, Correct ? C(27, 67, 56) : C(77, 44, 47));
            P.Text(FString::Printf(TEXT("%d"), I + 1), BX + 50, Y + 354, 23, Correct ? Green : Red, 1, true);
            P.Text(Correct ? TEXT("Верно") : TEXT("Ошибка"), BX + 50, Y + 385, 13, White, 1);
        }
        if (S.bServerMode)
        {
            const int32 I=S.ReviewIndex;
            P.Text(FString::Printf(TEXT("Разбор %d / %d · вверх/вниз"),I+1,Module->Questions.Num()),
                   X+425,Y+422,16,Ice,0,true);
            if (S.ServerExplanations.IsValidIndex(I))
                TheoryParagraph(P,S.ServerExplanations[I],X+425,Y+447,15,70,19,White);
            P.Text(S.ServerNotice, X + 425, Y + 548, 14, Muted);
        }
        else
            P.Text(S.bSaved ? TEXT("Результат сохранён")
                            : TEXT("Не удалось сохранить. Подтверди для повтора записи."),
                   X + 425, Y + 454, 16, S.bSaved ? Green : Amber);
    }

    // показываем кнопки последнего устройства ввода
    using K = ESchoolHintKey;
    const bool KB = Device == ESchoolHintDevice::Keyboard;
    const bool Sony = Device == ESchoolHintDevice::DualSense;
    const K Confirm = KB ? K::Enter : Sony ? K::Cross : K::PadA;
    const K Cancel = KB ? K::Escape : Sony ? K::Circle : K::PadB;
    P.Line(X + 32, Y + B - 88, X + A - 32, Y + B - 88, Edge, 1);
    P.KeyGlyph(Cancel, X + 34, Y + B - 61);
    P.Text(TEXT("К занятиям"), X + 110, Y + B - 56, 16, Muted);
    if (Reading || (!Result && !Feedback))
    {
        P.KeyGlyph(KB ? K::UpArrow : K::DUp, X + 300, Y + B - 61);
        P.KeyGlyph(KB ? K::DownArrow : K::DDown, X + 344, Y + B - 61);
        P.Text(Reading ? TEXT("Страницы") : TEXT("Выбор ответа"), X + 395, Y + B - 56, 16, Muted);
    }
    P.Round(X + A - 356, Y + B - 70, 324, 49, 10, C(32, 90, 81));
    P.KeyGlyph(Confirm, X + A - 344, Y + B - 63);
    const TCHAR* Action =
        Reading    ? (S.Page + 1 == Module->Pages.Num() ? TEXT("Начать тест") : TEXT("Далее"))
        : Result   ? (!S.bSaved    ? TEXT("Повторить сохранение")
                      : S.Passed() ? (IsTheoryOnly(S.Zone) ? TEXT("К занятиям")
                                       : IsDriverAssistLesson(S.Zone) ? TEXT("Системы помощи")
                                                                      : TEXT("Начать вождение"))
                                   : TEXT("Повторить теорию"))
        : Feedback ? TEXT("Следующий экран")
                   : TEXT("Подтвердить ответ");
    P.Text(Action, X + A - 258, Y + B - 57, 17, White, 0, true);
}

// меню ученика и настройки
void StudentMenuFooter(FPaint& P, float X, float Y, float A, float B, ESchoolHintDevice Device, bool Navigate,
                       const TCHAR* Caption, bool CanBack = true)
{
    using K = ESchoolHintKey;
    const bool KB = Device == ESchoolHintDevice::Keyboard, Sony = Device == ESchoolHintDevice::DualSense;
    P.Line(X + 30, Y + B - 76, X + A - 30, Y + B - 76, Edge, 1);
    if (CanBack)
    {
        P.KeyGlyph(KB ? K::Escape : Sony ? K::Circle : K::PadB, X + 32, Y + B - 57);
        P.Text(TEXT("Назад"), X + 106, Y + B - 50, 16, Muted);
    }
    if (Navigate)
    {
        P.KeyGlyph(KB ? K::UpArrow : K::DUp, X + 255, Y + B - 57);
        P.KeyGlyph(KB ? K::DownArrow : K::DDown, X + 298, Y + B - 57);
    }
    P.Text(Caption, X + 350, Y + B - 50, 15, Muted);
}

FString RecordDate(const FString& Value)
{
    if (Value.Len() < 16)
        return Value;
    return Value.Left(10) + TEXT("  ") + Value.Mid(11, 5) + TEXT(" UTC");
}

FString RecordScore(const FSchoolStudentRecord& R)
{
    if (R.Kind == ESchoolRecordKind::Theory)
        return FString::Printf(TEXT("%d / %d"), R.Score, R.Total);
    return R.Completed ? FString::Printf(TEXT("%d / 5"), R.Score) : TEXT("Прервано");
}

// показываем ведущие колёса и включённые системы
void DrawVehicleSettings(FPaint& P, const FSchoolVehiclePreferences& V, bool Locked, int32 Selection,
                         ESchoolHintDevice Device, const FString& Notice, float X, float Y, float A, float B)
{
    P.Text(TEXT("Автомобиль"), X + 32, Y + 105, 28, White, 0, true);
    P.Text(Locked ? TEXT("Учебный режим · привод и помощники зафиксированы")
                  : TEXT("Свободная практика · изменения применяются сразу"),
           X + 32, Y + 144, 16, Locked ? Amber : Muted);
    const TCHAR* Names[] = {TEXT("Тип привода"),
                            TEXT("ABS"),
                            TEXT("ESC"),
                            TEXT("TCS"),
                            TEXT("Помощь рулевого управления"),
                            TEXT("Вибрация"),
                            TEXT("Адаптивные курки"),
                            TEXT("Цвет кузова"),
                            TEXT("Вернуть стандартные настройки")};
    const TCHAR* Details[] = {TEXT("Распределение тяги между осями"),
                              TEXT("Антиблокировочная система"),
                              TEXT("Курсовая устойчивость"),
                              TEXT("Контроль пробуксовки ведущих колёс"),
                              TEXT("Ограничение угла руля на скорости"),
                              TEXT("Тактильная обратная связь"),
                              TEXT("Сопротивление курков DualSense"),
                              TEXT("Облик машины сохраняется в профиле"),
                              TEXT("Задний привод, помощники включены, бирюзовый кузов")};
    using Settings = FSchoolVehiclePreferences;
    const auto& Paint = SchoolVehiclePaints::Presets[FMath::Clamp(V.Paint, 0, SchoolVehiclePaints::Count - 1)];
    const bool Values[] = {false, V.ABS, V.ESC, V.TCS, V.SteeringAssist, V.Rumble, V.Triggers};
    const TCHAR* Drives[] = {TEXT("ПЕРЕДНИЙ"), TEXT("ЗАДНИЙ"), TEXT("ПОЛНЫЙ")};
    for (int32 I = 0; I < Settings::RowCount; ++I)
    {
        const float LX = X + 32, LY = Y + 178 + I * 51.f, LW = 744.f;
        const bool Current = I == Selection;
        const bool Disabled = (Locked && (I <= 4 || I == Settings::ResetRow)) || (I == 3 && !V.ESC);
        P.Round(LX, LY, LW, 46, 8, Current ? C(39, 77, 76) : C(28, 48, 57));
        if (Current)
            P.Round(LX, LY + 7, 4, 32, 2, Disabled ? Amber : Ice);
        P.Text(Names[I], LX + 16, LY + 6, 19, Disabled ? Muted : White, 0, true);
        P.Text(I == 3 && !V.ESC ? TEXT("Недоступно без ESC") : Details[I], LX + 16, LY + 29, 12, Muted);
        if (I == 0)
        {
            P.Text(Drives[FMath::Clamp(V.Drive, 0, 2)], LX + LW - 18, LY + 15, 18, Disabled ? Muted : Ice, 2,
                   true);
        }
        else if (I == Settings::PaintRow)
        {
            P.Round(LX + LW - 53, LY + 10, 32, 26, 6, Edge);
            P.Round(LX + LW - 51, LY + 12, 28, 22, 4, FLinearColor(Paint.Swatch));
            P.Text(Paint.Name, LX + LW - 65, LY + 13, 17, White, 2, true);
        }
        else if (I < Settings::PaintRow)
        {
            const bool On = Values[I] && !Disabled;
            const float TX = LX + LW - 68, TY = LY + 13;
            // показываем текущее положение переключателя
            P.Round(TX, TY, 50, 25, 12.5f, Values[I] ? C(34, 112, 89) : C(56, 74, 84));
            P.Round(TX + (Values[I] ? 28 : 4), TY + 4, 17, 17, 8.5f, Disabled ? Muted : White);
            P.Text(Values[I] ? TEXT("Вкл.") : TEXT("Выкл."), TX - 13, LY + 17, 15,
                   Disabled ? Muted
                   : On     ? Green
                            : Muted,
                   2);
        }
        else
            P.Text(TEXT("СБРОС"), LX + LW - 18, LY + 16, 15, Disabled ? Muted : Ice, 2, true);
    }

    const float RX = X + 800, RY = Y + 178, RW = 368;
    P.Round(RX, RY, RW, 449, 12, C(25, 46, 54));
    P.Text(TEXT("ВЕДУЩИЕ КОЛЁСА"), RX + 18, RY + 16, 13, Muted, 0, true);
    const float CX = RX + RW * .5f, CY = RY + 59;
    P.Round(CX - 46, CY, 92, 225, 25, Edge);
    P.Round(CX - 44, CY + 2, 88, 221, 23, FLinearColor(Paint.Swatch));
    P.Round(CX - 32, CY + 39, 64, 43, 9, C(17, 34, 41));
    P.Round(CX - 32, CY + 149, 64, 37, 8, C(17, 34, 41));
    for (int32 Axle = 0; Axle < 2; ++Axle)
    {
        const float Y0 = CY + 36 + 153 * Axle;
        const bool Driven = V.Drive == 2 || V.Drive == Axle;
        const FLinearColor Color = Driven ? Green : C(69, 92, 102);
        P.Line(CX - 65, Y0 + 15, CX + 65, Y0 + 15, Color, 5.f);
        P.Round(CX - 68, Y0 - 3, 22, 36, 6, Color);
        P.Round(CX + 46, Y0 - 3, 22, 36, 6, Color);
    }
    P.Text(TEXT("ПЕРЕД"), CX, CY - 18, 11, Muted, 1, true);
    P.Text(TEXT("ЗАД"), CX, CY + 237, 11, Muted, 1, true);
    P.Text(Drives[FMath::Clamp(V.Drive, 0, 2)], CX, RY + 335, 22, White, 1, true);
    P.Text(V.Drive == 2   ? TEXT("Обе оси")
           : V.Drive == 0 ? TEXT("Передняя ось")
                          : TEXT("Задняя ось"),
           CX, RY + 368, 16, Green, 1, true);
    P.Text(Locked ? TEXT("Конфигурация урока") : TEXT("Конфигурация практики"), CX, RY + 405, 13, Muted, 1);
    if (!Notice.IsEmpty())
        P.Text(Notice, X + 32, Y + 650, 15, Notice == TEXT("Настройки сохранены") ? Green : Amber);
    else
        P.Text(TEXT("Учебные заезды: полный ход руля; сравнение с ABS/ESC/TCS и без."), X + 32, Y + 650, 15,
               Muted);
    StudentMenuFooter(P, X, Y, A, B, Device, true, TEXT("Выбор · ← → / подтверждение — изменить"));
}

void DrawStudentMenu(FPaint& P, const FSchoolStudentProfile& Student, const TMap<int32, FString>& Passed,
                     ESchoolMenuPage Page, int32 Selection, int32 HistorySelection, int32 ErrorPage,
                     ESchoolHintDevice Device, const FString& Notice, bool HasSession,
                     float Volume, bool VSync, float MaxFPS,
                     int32 SettingsSelection, int32 VehicleSelection,
                     const FSchoolVehiclePreferences& Vehicle, bool VehicleLocked)
{
    const float A = 1200.f, B = 774.f, X = (P.W - A) * .5f, Y = (P.H - B) * .5f;
    P.Box(0, 0, P.W, P.H, C(8, 20, 28, .76f));
    P.Round(X, Y, A, B, 18, C(19, 37, 44, .99f));
    P.Text(TEXT("АВТОШКОЛА"), X + 32, Y + 20, 29, White, 0, true);
    P.Text(TEXT("СИМУЛЯТОР ОБУЧЕНИЯ ВОЖДЕНИЮ"), X + 32, Y + 57, 12, Ice, 0, true);
    P.Text(Student.Ready ? Student.Name : TEXT("Профиль недоступен"), X + A - 32, Y + 25, 20, White, 2, true);
    P.Text(TEXT("ЛОКАЛЬНЫЙ РЕЖИМ"), X + A - 32, Y + 54, 12, Muted, 2);
    P.Line(X + 32, Y + 84, X + A - 32, Y + 84, Edge, 1);

    if (Page == ESchoolMenuPage::Main)
    {
        const int32 Practice = Student.CompletedPracticeCount();
        const int32 TheoryCount = Passed.Num();
        // берём результаты из истории попыток
        const float MetricW = (A - 64 - 24) / 3.f;
        const TCHAR* Labels[] = {TEXT("Теория"), TEXT("Самостоятельная практика"), TEXT("Попытки в истории")};
        const FString Values[] = {FString::Printf(TEXT("%d / 12"), TheoryCount),
                                  FString::Printf(TEXT("%d / 10"), Practice),
                                  FString::FromInt(Student.History.Num())};
        for (int32 I = 0; I < 3; ++I)
        {
            const float MX = X + 32 + I * (MetricW + 12);
            P.Round(MX, Y + 100, MetricW, 84, 10, C(29, 51, 60));
            P.Text(Labels[I], MX + 15, Y + 111, 15, Muted);
            P.Text(Values[I], MX + 15, Y + 137, 29, I == 0 ? Ice : I == 1 ? Green : White, 0, true);
        }

        struct FCard { const TCHAR* Title; const TCHAR* Detail; };
        static const FCard Cards[] = {
            {TEXT("Все занятия"), TEXT("Теория, тесты и упражнения")},
            {TEXT("Свободная практика"), TEXT("Вождение без учебных ограничений")},
            {TEXT("Мой прогресс"), TEXT("Результаты по двенадцати темам")},
            {TEXT("История попыток"), TEXT("Оценки, нарушения и разбор ошибок")},
            {TEXT("Настройки"), TEXT("Изображение и громкость")},
            {TEXT("Управление"), TEXT("Клавиатура и контроллер")},
            {TEXT("Выход"), TEXT("Завершить работу симулятора")}
        };
        static_assert(UE_ARRAY_COUNT(Cards) == SchoolMainMenu::Count);
        for (int32 I = 0; I < SchoolMainMenu::Count; ++I)
        {
            const float BX = X + 32 + (I % 2) * 576.f, BY = Y + 204 + (I / 2) * 83.f;
            const bool Current = I == Selection;
            P.Round(BX, BY, 560, 71, 10, Current ? C(39, 81, 79) : C(28, 48, 57));
            if (Current)
            {
                P.Round(BX, BY + 10, 4, 51, 2, Green);
                P.Round(BX + 1, BY + 1, 558, 69, 10, C(37, 76, 76, .32f));
            }
            P.Text(Cards[I].Title, BX + 20, BY + 10, 22, White, 0, true);
            P.Text(Cards[I].Detail, BX + 20, BY + 42, 15, Current ? C(185, 222, 215) : Muted);
            P.Line(BX + 532, BY + 29, BX + 540, BY + 35, Current ? Green : Dim, 2);
            P.Line(BX + 540, BY + 35, BX + 532, BY + 41, Current ? Green : Dim, 2);
        }
        if (!Notice.IsEmpty())
            P.Text(Notice, X + 32, Y + 639, 15, Amber, 0, true);
        StudentMenuFooter(P, X, Y, A, B, Device, true, TEXT("Все стрелки — выбор"), HasSession);
        using K = ESchoolHintKey;
        P.KeyGlyph(Device == ESchoolHintDevice::Keyboard    ? K::Enter
                   : Device == ESchoolHintDevice::DualSense ? K::Cross
                                                            : K::PadA,
                   X + A - 230, Y + B - 57);
        P.Text(TEXT("Открыть"), X + A - 146, Y + B - 50, 17, White, 0, true);
        return;
    }

    if (Page == ESchoolMenuPage::Progress)
    {
        P.Text(TEXT("Мой прогресс"), X + 32, Y + 105, 28, White, 0, true);
        P.Text(TEXT("Лучшие результаты. Прерванные попытки не засчитываются."), X + 32, Y + 144, 16, Muted);
        P.Text(TEXT("ЗАНЯТИЕ"), X + 49, Y + 203, 13, Muted, 0, true);
        P.Text(TEXT("ТЕОРИЯ"), X + 620, Y + 203, 13, Muted, 1, true);
        P.Text(TEXT("ОБУЧЕНИЕ"), X + 812, Y + 203, 13, Muted, 1, true);
        P.Text(TEXT("ПРАКТИКА"), X + 1051, Y + 203, 13, Muted, 1, true);
        int32 I = 0;
        for (const auto& M : GetSchoolTheoryModules())
        {
            const float CY = Y + 220 + I++ * 38.f;
            const int32 T = Student.BestTheory(M.Zone), G = Student.BestPractice(M.Zone);
            const bool Done = Student.TrainingDone(M.Zone);
            P.Round(X + 32, CY, A - 64, 33, 7, C(27, 48, 56));
            P.Text(M.Title, X + 49, CY + 8, 20, White, 0, true);
            P.Text(T < 0 ? TEXT("—") : FString::Printf(TEXT("%d / 5"), T), X + 620, CY + 9, 18,
                   Passed.Contains(M.Zone) ? Green
                   : T < 0                 ? Dim
                                           : Amber,
                   1, true);
            if (!IsTheoryOnly(M.Zone))
                P.TickMark(X + 770, CY + 8, Done, false);
            P.Text(IsTheoryOnly(M.Zone) ? TEXT("Только теория")
                   : Done               ? TEXT("Пройдено")
                                        : TEXT("Ещё нет"),
                   X + 818, CY + 9, 16, Done ? Green : Muted, 1);
            P.Text(IsTheoryOnly(M.Zone) ? TEXT("—")
                   : G > 0              ? FString::Printf(TEXT("%d / 5"), G)
                                        : TEXT("—"),
                   X + 1051, CY + 7, 22,
                   G >= 3  ? Green
                   : G > 0 ? Amber
                           : Dim,
                   1, true);
        }
        StudentMenuFooter(P, X, Y, A, B, Device, false, TEXT(" "));
        return;
    }

    if (Page == ESchoolMenuPage::History)
    {
        P.Text(TEXT("История попыток"), X + 32, Y + 105, 28, White, 0, true);
        P.Text(FString::Printf(TEXT("Записей: %d · последние сначала"), Student.History.Num()), X + 32,
               Y + 145, 16, Muted);
        if (Student.History.IsEmpty())
        {
            P.Text(TEXT("Здесь появятся результаты после первого занятия."), X + 32, Y + 236, 21, White);
        }
        else
        {
            const int32 Index = FMath::Clamp(HistorySelection, 0, Student.History.Num() - 1);
            const int32 Start = (Index / 7) * 7;
            for (int32 I = Start; I < FMath::Min(Start + 7, Student.History.Num()); ++I)
            {
                const auto& R = Student.History[I];
                const float CY = Y + 186 + (I - Start) * 65.f;
                const bool Chosen = I == Index;
                P.Round(X + 32, CY, 567, 58, 8, Chosen ? C(38, 77, 76) : C(27, 48, 56));
                P.Text(R.Title, X + 46, CY + 7, 17, White, 0, true);
                P.Text(R.KindName() + TEXT(" · ") + RecordDate(R.Date), X + 46, CY + 32, 12, Muted);
                P.Text(RecordScore(R), X + 583, CY + 17, 19,
                       R.Passed      ? Green
                       : R.Completed ? Amber
                                     : Muted,
                       2, true);
            }
            const auto& R = Student.History[Index];
            const float RX = X + 625;
            P.Round(RX, Y + 186, 543, 450, 12, C(27, 48, 56));
            P.Text(R.KindName(), RX + 18, Y + 200, 13, Ice, 0, true);
            P.Text(R.Title, RX + 18, Y + 226, 22, White, 0, true);
            P.Text(RecordScore(R), RX + 525, Y + 200, 22, R.Passed ? Green : Amber, 2, true);
            P.Text(R.Completed ? TEXT("Завершено") : TEXT("Попытка прервана"), RX + 18, Y + 265, 15,
                   R.Completed ? Green : Muted);
            const FString Metrics =
                R.Kind == ESchoolRecordKind::Theory
                    ? (R.Passed ? TEXT("Допуск получен") : TEXT("Требуется повторить теорию"))
                    : FString::Printf(TEXT("Штраф: %d · время: %02d:%02d"), R.Penalty, int32(R.Duration) / 60,
                                      int32(R.Duration) % 60);
            P.Text(Metrics, RX + 18, Y + 291, 15, Muted);
            P.Line(RX + 18, Y + 322, RX + 525, Y + 322, Edge, 1);
            P.Text(R.Kind == ESchoolRecordKind::Theory ? TEXT("Вопросы с ошибками") : TEXT("Нарушения"),
                   RX + 18, Y + 338, 17, White, 0, true);
            if (R.Errors.IsEmpty())
                P.Text(R.Completed ? TEXT("Ошибок нет") : TEXT("Нарушения не записаны"), RX + 18, Y + 375, 16,
                       Green);
            else
            {
                const int32 LastPage = (R.Errors.Num() - 1) / 3;
                const int32 EP = FMath::Clamp(ErrorPage, 0, LastPage);
                for (int32 J = 0; J < 3 && EP * 3 + J < R.Errors.Num(); ++J)
                {
                    const float EY = Y + 372 + J * 69.f;
                    P.Round(RX + 18, EY, 3, 44, 1.5f, Red);
                    TheoryParagraph(P, R.Errors[EP * 3 + J], RX + 31, EY, 15, 53, 19, White);
                }
                P.Text(FString::Printf(TEXT("‹  Ошибки %d / %d  ›"), EP + 1, LastPage + 1), RX + 271, Y + 602,
                       13, Muted, 1);
            }
            P.Text(FString::Printf(TEXT("Попытка %d из %d"), Index + 1, Student.History.Num()), X + 32,
                   Y + 650, 13, Muted);
            if (R.Legacy)
                P.Text(TEXT("Перенесено из предыдущей версии"), RX + 18, Y + 650, 12, Muted);
        }
        StudentMenuFooter(P, X, Y, A, B, Device, true, TEXT("Попытка · ← → — страницы ошибок"));
        return;
    }

    if (Page == ESchoolMenuPage::Vehicle)
    {
        DrawVehicleSettings(P, Vehicle, VehicleLocked, VehicleSelection, Device, Notice, X, Y, A, B);
        return;
    }

    if (Page == ESchoolMenuPage::Settings)
    {
        P.Text(TEXT("Настройки"), X + 32, Y + 105, 28, White, 0, true);
        P.Text(TEXT("Изображение"), X + 32, Y + 159, 18, Ice, 0, true);
        P.Round(X + 32, Y + 194, A - 64, 76, 10, C(27, 48, 56));
        P.Text(TEXT("Вертикальная синхронизация"), X + 52, Y + 206, 22, White, 0, true);
        P.Text(TEXT("Автоматически при запуске"), X + 52, Y + 237, 15, Muted);
        P.Text(VSync ? TEXT("ВКЛЮЧЕНА") : TEXT("ВЫКЛЮЧЕНА"), X + A - 52, Y + 219, 20, VSync ? Green : Amber,
               2, true);
        P.Round(X + 32, Y + 282, A - 64, 76, 10, C(27, 48, 56));
        P.Text(TEXT("Частота кадров"), X + 52, Y + 294, 22, White, 0, true);
        P.Text(TEXT("Постоянный шаг модели · 1/60 секунды"), X + 52, Y + 325, 15, Muted);
        P.Text(FString::Printf(TEXT("%.0f FPS"), MaxFPS), X + A - 52, Y + 308, 22, Ice, 2, true);
        P.Text(TEXT("Звук"), X + 32, Y + 388, 18, Ice, 0, true);
        P.Round(X + 32, Y + 423, A - 64, 115, 10, SettingsSelection == 0 ? C(35, 67, 71) : C(27, 48, 56));
        if (SettingsSelection == 0)
            P.Round(X + 32, Y + 433, 4, 95, 2, Ice);
        P.Text(TEXT("Общая громкость автомобиля"), X + 52, Y + 436, 22, White, 0, true);
        P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Volume * 100)), X + A - 52, Y + 438, 25, White,
               2, true);
        P.Round(X + 52, Y + 485, A - 104, 9, 4.5f, Track);
        P.Round(X + 52, Y + 485, (A - 104) * Volume, 9, 4.5f, Ice);
        P.Text(TEXT("Влево / вправо — изменить на 5%"), X + 52, Y + 509, 15, Muted);
        P.Round(X + 32, Y + 554, A - 64, 81, 10, SettingsSelection == 1 ? C(35, 67, 71) : C(27, 48, 56));
        if (SettingsSelection == 1)
            P.Round(X + 32, Y + 564, 4, 61, 2, Ice);
        P.Text(TEXT("Автомобиль"), X + 52, Y + 565, 23, White, 0, true);
        P.Text(TEXT("Привод · ABS · ESC · TCS · руление · контроллер"), X + 52, Y + 597, 15, Muted);
        P.Text(TEXT("Открыть ›"), X + A - 52, Y + 580, 19, SettingsSelection == 1 ? Ice : Muted, 2, true);
        if (!Notice.IsEmpty())
            P.Text(Notice, X + 32, Y + 649, 15, Amber);
        StudentMenuFooter(P, X, Y, A, B, Device, true,
                          TEXT("Выбор · ← → — громкость · подтверждение — открыть"));
        return;
    }

    if (Page == ESchoolMenuPage::Controls)
    {
        P.Text(TEXT("Управление"), X + 32, Y + 105, 28, White, 0, true);
        P.Text(TEXT("Назначения соответствуют режимам сцепления и текущей модели."), X + 32, Y + 144, 16,
               Muted);
        const TCHAR* Action[] = {TEXT("Газ"),
                                 TEXT("Рабочий тормоз"),
                                 TEXT("Руль"),
                                 TEXT("Передачи"),
                                 TEXT("Сцепление"),
                                 TEXT("Ремень безопасности"),
                                 TEXT("Ближний свет"),
                                 TEXT("Стояночный тормоз"),
                                 TEXT("Запуск двигателя"),
                                 TEXT("Указатели поворота"),
                                 TEXT("Меню")};
        const TCHAR* Keyboard[] = {TEXT("W"),     TEXT("S"),     TEXT("A / D"), TEXT("Q / E"),
                                   TEXT("Shift"), TEXT("B"),     TEXT("L"),     TEXT("H"),
                                   TEXT("I"),     TEXT("Z / C"), TEXT("F5")};
        using K = ESchoolHintKey;
        const bool Generic = Device == ESchoolHintDevice::Gamepad;
        const TArray<K> Buttons[] = {{Generic ? K::RT : K::R2},
                                     {Generic ? K::LT : K::L2},
                                     {K::StickLeft, K::StickRight},
                                     {Generic ? K::LB : K::L1, Generic ? K::RB : K::R1},
                                     {Generic ? K::LT : K::L2},
                                     {Generic ? K::PadB : K::Circle},
                                     {K::DUp},
                                     {K::DDown},
                                     {Generic ? K::RT : K::R2, Generic ? K::LS : K::L3},
                                     {K::DLeft, K::DRight},
                                     {}};
        P.Text(TEXT("КЛАВИАТУРА"), X + 697, Y + 181, 12, Muted, 1, true);
        P.Text(Generic ? TEXT("ГЕЙМПАД") : TEXT("DUALSENSE"), X + 977, Y + 181, 12, Muted, 1, true);
        for (int32 I = 0; I < 11; ++I)
        {
            const float CY = Y + 205 + I * 40.f;
            P.Round(X + 32, CY, A - 64, 36, 6, C(27, 48, 56));
            P.Text(Action[I], X + 49, CY + 8, 17, White);
            P.Text(Keyboard[I], X + 697, CY + 7, 17, White, 1, true);
            if (I == 10)
                P.Text(Generic ? TEXT("View") : TEXT("Create"), X + 977, CY + 8, 15, Muted, 1);
            else if (I == 1)
                P.Text(Generic ? TEXT("LT / A вручную") : TEXT("L2 / крестик вручную"), X + 977, CY + 9, 14,
                       White, 1, true);
            else
                P.KeyRow(Buttons[I], X + 977, CY + 1);
        }
        P.Text(TEXT("В ручном режиме геймпада сцепление — левый курок, тормоз — нижняя кнопка."), X + 32,
               Y + 658, 14, Muted);
        StudentMenuFooter(P, X, Y, A, B, Device, false, TEXT(" "));
        return;
    }

    P.Text(Student.bServerAccount ? TEXT("Учётная запись курсанта") : TEXT("Локальный профиль"), X + 32, Y + 105, 28, White, 0, true);
    P.Round(X + 32, Y + 172, A - 64, 104, 10, C(28, 50, 59));
    P.Text(Student.Name, X + 52, Y + 189, 27, White, 0, true);
    P.Text(Student.Ready ? TEXT("История доступна на этом компьютере") : TEXT("Не удалось загрузить профиль"),
           X + 52, Y + 233, 16, Student.Ready ? Green : Amber);
    P.Text(TEXT("Идентификатор профиля"), X + 32, Y + 314, 17, Muted);
    P.Text(Student.Id, X + 32, Y + 350, 20, White);
    P.Text(TEXT("Режим доступа"), X + 32, Y + 412, 17, Muted);
    TheoryParagraph(
        P,
        Student.bServerAccount
            ? TEXT("Результаты передаются преподавателю через сервер. F8 — сменить учётную запись в меню.")
            : TEXT("Локальный профиль не является серверной учётной записью."),
        X + 32, Y + 447, 20, 92, 29, White);
    StudentMenuFooter(P, X, Y, A, B, Device, false, TEXT(" "));
}

FString GearText(int32 G)
{
    return G < 0 ? TEXT("R") : G == 0 ? TEXT("N") : FString::FromInt(G);
}
}

// загрузка и кеш изображений теории
UTexture2D* ASchoolVehicleHUD::GetTheoryImage(const FString& Name)
{
    if (auto* Cached = TheoryImages.Find(Name))
        return Cached->Get();
    UTexture2D* Tex = nullptr;
    if (Name.StartsWith(TEXT("AssistLesson/")))
    {
        const FString File = FPaths::ProjectContentDir() / TEXT("AUTOSCHOOL") / (Name + TEXT(".png"));
        Tex = FImageUtils::ImportFileAsTexture2D(File);
        if (!Tex)
            UE_LOG(LogTemp, Warning, TEXT("SCHOOL_ASSIST_IMAGE_MISSING %s"), *File);
    }
    else
    {
        const FString Path = FString::Printf(TEXT("/Game/AUTOSCHOOL/Theory/Images/%s.%s"), *Name, *Name);
        Tex = LoadObject<UTexture2D>(nullptr, *Path);
    }
    TheoryImages.Add(Name, Tex);
    return Tex;
}

void ASchoolVehicleHUD::DrawHUD()
{
    Super::DrawHUD();
    auto* PC = GetOwningPlayerController();
    auto* V = PC ? Cast<ASchoolVehiclePawn>(PC->GetPawn()) : nullptr;
    if (!Canvas || !PC || !V || V->WheelStates.Num() != 4 ||
        FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolNoHUD")))
    {
        if (TextLayer)
            TextLayer->SetFrame({}, FVector2D(1600, 900));
        return;
    }

    // подготовка текста и масштаба для нового кадра
    if (!TextLayer && GEngine && GEngine->GameViewport)
    {
        TextLayer = SNew(SSchoolHUDTextLayer);
        GEngine->GameViewport->AddViewportWidgetContent(TextLayer.ToSharedRef(), 20);
    }
    TArray<FSchoolHUDLabel> Labels;
    Labels.Reserve(96);
    const bool NewFrame = LastKeyFrame != GFrameCounter;
    if (NewFrame)
    {
        LastKeyFrame = GFrameCounter;
        if (PC->WasInputKeyJustPressed(EKeys::F7))
            bDetailed = !bDetailed;
        if (PC->WasInputKeyJustPressed(EKeys::F6))
            bEdgeEffects = !bEdgeEffects;
    }
    const float Scale = FMath::Max(.15f, FMath::Min(Canvas->SizeX / 1600.f, Canvas->SizeY / 900.f));
    FPaint P{
        this, Canvas, Scale, Canvas->SizeX / Scale, Canvas->SizeY / Scale, TextLayer ? &Labels : nullptr};
    const float W = P.W, H = P.H, M = 24.f, T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
    auto PresentFrame = [&]()
    {
        if (TextLayer)
            TextLayer->SetFrame(MoveTemp(Labels), FVector2D(Canvas->SizeX, Canvas->SizeY));
        ++DrawFrames;
        if (bFirstDraw)
        {
            bFirstDraw = false;
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_HUD_READY %dx%d scale=%.3f wheel_labels=%d"), Canvas->SizeX,
                   Canvas->SizeY, Scale, V->bShowDebug);
        }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        int32 ShotFrame = 150;
        FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShotFrame="), ShotFrame);
        if (!bShot && DrawFrames >= ShotFrame && FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShot")))
        {
            bShot = true;
            const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() /
                                                                  TEXT("Verification/Vehicle/Stage29"));
            FString Name = TEXT("HUD_Runtime");
            FParse::Value(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShotName="), Name);
            IFileManager::Get().MakeDirectory(*Dir, true);
            FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), true, false);
            const FString Report = FString::Printf(
                TEXT(
                    "{\"status\":\"PASS\",\"width\":%d,\"height\":%d,\"scale\":%.6f,\"draw_frames\":%d,\"wheel_labels\":%d,\"detailed\":%d,\"abs\":%d,\"esc\":%d,\"tcs\":%d,\"wheel_count\":%d}\n"),
                Canvas->SizeX, Canvas->SizeY, Scale, DrawFrames, V->bShowDebug, bDetailed, V->bABSActive,
                V->bESCActive, V->bTCSActive, V->WheelStates.Num());
            FFileHelper::SaveStringToFile(Report, *(Dir / (Name + TEXT(".json"))));
        }
#endif
    };

    // полноэкранные страницы теории и меню
    if (V->Theory.bOpen)
    {
        DrawSchoolTheory(P, V->Theory, V->HintInput.Device);
        PresentFrame();
        return;
    }

    if (V->bLessonSelectorOpen && V->MenuPage != ESchoolMenuPage::Lessons)
    {
        const auto* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"));
        const auto* FPS = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
        DrawStudentMenu(P, V->Student, V->PassedTheory, V->MenuPage, V->MainMenuSelection,
                        V->HistorySelection, V->HistoryErrorPage, V->HintInput.Device, V->MenuNotice,
                        V->bHasDrivingSession, V->VehicleAudioVolume,
                        VSync && VSync->GetInt() != 0, FPS ? FPS->GetFloat() : 60.f, V->SettingsSelection,
                        V->VehicleSettingsSelection, V->CurrentVehicleSettings(), V->VehicleSettingsLocked());
        if (V->OnlineMode())
            P.Text(V->OnlineStatus() + TEXT(" · F8 — выход"), W - 24, 10, 14, Ice, 2, true);
        PresentFrame();
        return;
    }

    // показываем выбор урока после остановки
    if (V->bLessonSelectorOpen)
    {
        const float MW = 740.f, MH = 725.f;
        const float MX = (W - MW) * .5f, MY = (H - MH) * .5f;
        P.LessonPanel(MX, MY, MW, MH, LessonGreen);
        P.Text(TEXT("АВТОШКОЛА · УЧЕБНЫЕ ЗАНЯТИЯ"), MX + 22, MY + 17, 26, LessonInk, 0, true);
        P.Text(FString::Printf(TEXT("Теория пройдена: %d из 12 · выбери занятие"), V->PassedTheory.Num()),
               MX + 22, MY + 52, 16, LessonMuted);

        const TCHAR* Names[] = {TEXT("Свободная практика"),  TEXT("Параллельная парковка"),
                                TEXT("Парковка под 90°"),    TEXT("Эстакада"),
                                TEXT("Неровности"),          TEXT("Змейка"),
                                TEXT("Контраварийная зона"), TEXT("Мокрая прямая"),
                                TEXT("Мокрый круг"),         TEXT("Перекрёсток"),
                                TEXT("Пешеходный переход"),  TEXT("Комплексный зачёт"),
                                TEXT("Дорожные знаки"),      TEXT("Дорожные ситуации")};
        for (int32 I = 0; I < 14; ++I)
        {
            const float Y = MY + 86 + I * 37.f;
            const bool Selected = V->SelectedLessonZone == I + 1;
            P.Round(MX + 16, Y, MW - 32, 33, 7, Selected ? C(42, 84, 83) : C(32, 52, 59, .93f));
            P.Round(MX + 26, Y + 4, 28, 25, 6, Selected ? C(35, 122, 91) : C(49, 73, 83));
            P.Text(FString::FromInt(I + 1), MX + 40, Y + 6, 16, Selected ? White : LessonInk, 1, true);
            P.Text(Names[I], MX + 68, Y + 6, 18, LessonInk, 0, Selected);
            const int32 Variants = V->CourseRules->LessonVariantCount(I + 1);
            const FString Kind =
                I == 11 ? (V->PassedTheory.Num() == 12 ? TEXT("10 ЗАДАНИЙ") : TEXT("НУЖНА ТЕОРИЯ"))
                : Selected && I + 1 == 6 && Variants > 1
                    ? (V->SelectedLessonVariant == 2 ? TEXT("‹ Повороты 90° ›") : TEXT("‹ Конусы ›"))
                : Selected && Variants > 1
                    ? FString::Printf(TEXT("‹  Место %d/%d  ›"), V->SelectedLessonVariant, Variants)
                : FindSchoolTheory(I + 1)
                    ? (V->PassedTheory.Contains(I + 1)
                           ? TEXT("ТЕОРИЯ ПРОЙДЕНА")
                           : (IsTheoryOnly(I + 1) ? TEXT("ТЕОРИЯ + ТЕСТ") : TEXT("ТЕОРИЯ + ВОЖДЕНИЕ")))
                    : TEXT("ПРАКТИКА");
            P.Text(Kind, MX + MW - 30, Y + 10, 12,
                   V->PassedTheory.Contains(I + 1) || Selected ? LessonGreen : LessonMuted, 2, true);
        }
        if (V->OnlineMode())
            P.Text(V->OnlineStatus(), W - 24, 10, 14, Ice, 2, true);
        if (!V->MenuNotice.IsEmpty())
            P.Text(V->MenuNotice, MX + 22, MY + 620, 15, Amber, 0, true);
        using K = ESchoolHintKey;
        const auto Device = V->HintInput.Device;
        const bool KB = Device == ESchoolHintDevice::Keyboard;
        P.KeyGlyph(KB ? K::UpArrow : K::DUp, MX + 22, MY + 663);
        P.KeyGlyph(KB ? K::DownArrow : K::DDown, MX + 66, MY + 663);
        P.Text(TEXT("Занятие · влево/вправо — вариант"), MX + 112, MY + 669, 15, Muted);
        P.KeyGlyph(KB                                       ? K::Enter
                   : Device == ESchoolHintDevice::DualSense ? K::Cross
                                                            : K::PadA,
                   MX + MW - 176, MY + 663);
        P.Text(TEXT("Начать"), MX + MW - 97, MY + 669, 17, White, 0, true);
        PresentFrame();
        return;
    }

    // сглаживание показаний приборов
    const float Dt = 1.f / 60.f;
    const float SuspensionHeight = 240.f;
    const float Pedals[] = {FMath::Max(V->Clutch, V->NativeClutch), V->Brake, V->Throttle};
    bool Active[] = {V->bABSActive, V->bESCActive, V->bTCSActive};
    if (!bInitialized)
    {
        DisplaySpeed = V->SpeedKmh;
        DisplayRPM = V->EngineRPM;
        for (int I = 0; I < 3; ++I)
            DisplayPedals[I] = Pedals[I];
        for (int I = 0; I < 4; ++I)
        {
            DisplayTravel[I] = V->WheelStates[I].CompressionCm;
            DisplayLoad[I] = V->WheelStates[I].LoadN;
        }
        EngineOffAlpha = V->bEngineRunning ? 0.f : 1.f;
        bInitialized = true;
    }
    if (NewFrame)
    {
        DisplaySpeed = Follow(DisplaySpeed, V->SpeedKmh, Dt, 18.f);
        DisplayRPM = Follow(DisplayRPM, V->EngineRPM, Dt, 24.f);
        for (int I = 0; I < 3; ++I)
        {
            DisplayPedals[I] = Follow(DisplayPedals[I], Pedals[I], Dt, 22.f);
            AssistEnvelope[I] = Follow(AssistEnvelope[I], Active[I] ? 1.f : 0.f, Dt, Active[I] ? 24.f : 11.f);
        }
        EngineOffAlpha = Follow(EngineOffAlpha, V->bEngineRunning ? 0.f : 1.f, Dt, 9.f);
        for (int I = 0; I < 4; ++I)
        {
            DisplayTravel[I] = Follow(DisplayTravel[I], V->WheelStates[I].CompressionCm, Dt, 26.f);
            DisplayLoad[I] = Follow(DisplayLoad[I], V->WheelStates[I].LoadN, Dt, 22.f);
        }
    }
    float Load = 0.f, Front = 0.f;
    for (int I = 0; I < 4; ++I)
    {
        Load += DisplayLoad[I];
        if (I < 2)
            Front += DisplayLoad[I];
    }
    // цвет краёв показывает, какая система помогает водителю
    const float Levels[] = {AssistEnvelope[0], AssistEnvelope[1], AssistEnvelope[2]};
    int32 Dominant = Levels[1] > .08f ? 1 : Levels[0] > .08f ? 0 : 2;
    const FLinearColor SignalColors[] = {Amber, Violet, Ice};
    if (V->bShowDebug)
        AddWheelAssistLabels(*V, *PC, Scale, SignalColors, Labels);
    const float Rates[] = {1.6f, 1.2f, 1.35f};
    const float Level = FMath::Clamp(Levels[Dominant], 0.f, 1.f);
    if (NewFrame)
        EdgeTint = FMath::Lerp(EdgeTint, SignalColors[Dominant], .18f);
    const bool ShowEdgeEffects = bEdgeEffects && !FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolNoEdgeFX"));
    const int32 FlashingSignal = V->BlinkTime < .45f ? V->TurnSignal : 0;
    if (ShowEdgeEffects)
    {
        if (FlashingSignal != 0)
            P.Peripheral(Green, .30f, 64.f, FlashingSignal);
        const float Pulse = .76f + .24f * FMath::Sin(T * 2.f * PI * Rates[Dominant]);
        P.Peripheral(EdgeTint, .22f * Level * Pulse, 58.f);
        P.Peripheral(EdgeTint, .07f * Level, 18.f);
    }
    // подсвечиваем выполненный шаг или ошибку
    // в контрольной попытке показываем только ошибки
    if (V->CourseRules && !V->Lesson.AttemptId.IsEmpty() && NewFrame)
    {
        const auto& L = V->Lesson;
        const int32 Ready = int32(V->bBeltFastened) + int32(V->bHeadlights) + int32(V->bEngineRunning);
        const int32 Progress =
            int32(L.Phase) * 10 + (L.Phase == ESchoolLessonPhase::Preparation ? Ready : L.GuideStage);
        if (LastFeedbackAttempt != L.AttemptId)
        {
            LastFeedbackAttempt = L.AttemptId;
            LastFeedbackProgress = Progress;
            LastFeedbackErrors = L.Errors.Num();
            LessonSuccessPulse = LessonErrorPulse = 0;
        }
        if (!L.bPractice && Progress > LastFeedbackProgress)
            LessonSuccessPulse = 1.f;
        if (L.Errors.Num() > LastFeedbackErrors)
            LessonErrorPulse = 1.f;
        LastFeedbackProgress = FMath::Max(LastFeedbackProgress, Progress);
        LastFeedbackErrors = L.Errors.Num();
        LessonSuccessPulse = FMath::Max(0.f, LessonSuccessPulse - Dt * 1.6f);
        LessonErrorPulse = FMath::Max(0.f, LessonErrorPulse - Dt * 1.3f);
    }

    if (ShowEdgeEffects)
    {
        if (LessonErrorPulse > .01f)
            P.Peripheral(Red, .19f * LessonErrorPulse, 45.f);
        else if (LessonSuccessPulse > .01f && Level < .2f)
            P.Peripheral(Green, .18f * LessonSuccessPulse, 48.f);
    }

    auto Device = V->HintInput.Device;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHUDShot")))
    {
        if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHintPreviewSony")))
            Device = ESchoolHintDevice::DualSense;
        else if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolHintPreviewKeyboard")))
            Device = ESchoolHintDevice::Keyboard;
    }
#endif
    const auto* HintRoute = V->CourseRules ? V->CourseRules->FindRoute(V->Lesson.Zone, V->Lesson.Variant) : nullptr;
    const FSchoolLessonHint HintInfo = BuildSchoolHint(V->Lesson, Device, V->bAutomaticClutch, V->Gear,
                                                       V->TurnSignal, V->SpeedKmh, HintRoute);

    // в учебной попытке показываем шаги, в самостоятельной только цель
    float LessonPanelHeight = 44.f;
    if (V->CourseRules && !V->Lesson.AttemptId.IsEmpty())
    {
        const auto& L = V->Lesson;
        const float AW = 424.f;
        const bool ShowMetrics = !HintInfo.Target.IsEmpty();
        const bool SideKeys = !HintInfo.Keys.IsEmpty() && L.Phase != ESchoolLessonPhase::Preparation &&
                              L.Phase != ESchoolLessonPhase::Secure;
        const float Extra = (ShowMetrics ? 31.f : 0.f) + (SideKeys ? 41.f : 0.f);
        LessonPanelHeight = L.bPractice || !L.IsGraded() ? 82.f : 218.f + Extra;
        P.LessonPanel(M, M, AW, LessonPanelHeight, L.bPractice ? LessonAmber : LessonGreen);
        P.Text(L.IsEmergency() && L.bSystemsOff ? TEXT("03 / БЕЗ ABS, ESC, TCS")
               : L.IsEmergency() && L.bPractice ? TEXT("02 / С СИСТЕМАМИ")
               : L.bPractice                    ? TEXT("02  /  САМОСТОЯТЕЛЬНО")
               : L.IsGraded()                   ? TEXT("01  /  ОБУЧЕНИЕ")
                                                : TEXT("СВОБОДНАЯ ПРАКТИКА"),
               M + 17, M + 10, 12, L.bPractice ? LessonAmber : LessonGreen, 0, true);
        P.Text(L.Title(), M + 17, M + 30, 21, LessonInk, 0, true);
        if (L.IsParking())
            P.Text(
                FString::Printf(TEXT("МЕСТО %d/%d"), L.Variant, V->CourseRules->LessonVariantCount(L.Zone)),
                M + AW - 14, M + 11, 12, LessonMuted, 2, true);

        if (L.bPractice)
            P.Text(L.Zone == 8    ? TEXT("Вход 40–55 км/ч · восстанови курс")
                   : L.Zone == 9  ? TEXT("Один круг · 35–48 км/ч")
                   : L.Zone == 7  ? TEXT("Вход 35–55 км/ч · объезд справа")
                   : L.Zone == 10 ? TEXT("Поверни направо и остановись у финиша")
                   : L.Zone == 11 ? TEXT("Уступи пешеходу и проедь переход")
                                  : TEXT("Выполни упражнение самостоятельно"),
                   M + 17, M + 57, 14, LessonMuted);
        else if (!L.IsGraded())
            P.Text(TEXT("Соблюдай правила дорожного движения"), M + 17, M + 57, 14, LessonMuted);
        else
        {
            const FString Detail = L.IsFinished()
                ? (L.Saved ? TEXT("Результат попытки сохранён") : TEXT("Сохраняем результат попытки"))
                : HintInfo.Explanation;
            P.Text(L.Hint, M + 17, M + 62, 18, LessonInk, 0, true);
            P.Text(Detail, M + 17, M + 86, 13, LessonMuted);
            float MetricsY = M + 106.f;
            if (ShowMetrics)
            {
                P.Round(M + 14, MetricsY, AW - 28, 27, 6, Inset);
                P.Text(HintInfo.Target, M + 24, MetricsY + 5, 14, White, 0, true);
                P.Text(HintInfo.Actual, M + AW - 24, MetricsY + 5, 14, HintInfo.bOverTarget ? Amber : Ice, 2,
                       true);
                MetricsY += 31;
            }
            if (SideKeys)
            {
                P.KeyRow(HintInfo.Keys, M + AW * .5f, MetricsY + 2);
                MetricsY += 41;
            }
            P.Line(M + 17, MetricsY + 2, M + AW - 17, MetricsY + 2, Edge, 1);

            const TCHAR* Steps[] = {TEXT("Подготовить машину"), TEXT("Занять исходную позицию"),
                                    TEXT("Выполнить манёвр"), TEXT("Закрепить автомобиль")};
            bool Done[] = {int32(L.Phase) > 0, int32(L.Phase) > 1, int32(L.Phase) > 2, L.IsFinished()};
            int32 Current = FMath::Min(3, int32(L.Phase));
            if (L.Phase == ESchoolLessonPhase::Preparation)
            {
                Steps[0] = TEXT("Пристегнуть ремень");
                Steps[1] = TEXT("Включить ближний свет");
                Steps[2] = TEXT("Запустить двигатель");
                Steps[3] = TEXT("Передача, сигнал, ручник");
                Done[0] = V->bBeltFastened;
                Done[1] = V->bHeadlights;
                Done[2] = V->bEngineRunning;
                Done[3] = V->Gear == 1 && V->TurnSignal == -1 && V->ParkingBrakeAmount < .1f;
                Current = !Done[0] ? 0 : !Done[1] ? 1 : !Done[2] ? 2 : 3;
            }
            else if (L.IsParking() && L.Phase == ESchoolLessonPhase::Parking)
            {
                Steps[0] = TEXT("Совместить заднюю ось");
                Steps[1] = TEXT("Начать поворот");
                Steps[2] = L.Zone == 2 ? TEXT("Повернуть руль в другую сторону") : TEXT("Выпрямить колёса");
                Steps[3] = TEXT("Выровнять кузов");
                Current = FMath::Clamp(L.GuideStage - 1, 0, 3);
                for (int32 I = 0; I < 4; ++I)
                    Done[I] = I < Current;
            }
            for (int32 I = 0; I < 4; ++I)
            {
                const float Y = M + 117 + Extra + I * 23.f;
                if (I == Current && !L.IsFinished())
                    P.Round(M + 12, Y - 2, AW - 24, 22, 5, C(41, 67, 73, .9f));
                P.TickMark(M + 18, Y + 2, Done[I], I == Current && !L.IsFinished());
                P.Text(Steps[I], M + 42, Y, 14, Done[I] ? LessonGreen : LessonInk, 0, I == Current);
            }
        }
    }
    else
    {
        P.Round(M, M, 194, 44, 10, LessonSurface);
        P.Text(TEXT("АВТОШКОЛА"), M + 12, M + 9, 19, LessonInk, 0, true);
    }
    if (V->CourseRules && V->SelectorNoticeTime > 0.f)
    {
        P.Round(M, M + LessonPanelHeight + 8, 410, 28, 7, LessonSurface);
        P.Text(TEXT("Останови автомобиль перед сменой занятия"), M + 13, M + LessonPanelHeight + 14, 14,
               Amber, 0, true);
    }

    // показываем последние ошибки, полный список остаётся в результатах
    if (V->CourseRules && !V->Lesson.AttemptId.IsEmpty())
    {
        const auto& L = V->Lesson;
        const int32 Total = L.Errors.Num();
        const int32 Count = FMath::Min(4, Total);
        const float EW = 378, EX = W - M - EW, EY = M;
        float ErrorHeight = 68;
        for (int32 I = 0; I < Count; ++I)
            ErrorHeight += L.Errors[Total - 1 - I].Measurement.IsEmpty() ? 43.f : 61.f;
        P.LessonPanel(EX, EY, EW, Count ? ErrorHeight : 56, Count ? Red : Green);
        if (!Count)
        {
            P.TickMark(EX + 16, EY + 20, true, false);
            P.Text(TEXT("Без ошибок"), EX + 43, EY + 15, 19, Green, 0, true);
        }
        else
        {
            P.Text(TEXT("Ошибки"), EX + 17, EY + 11, 19, White, 0, true);
            P.Text(FString::FromInt(Total), EX + EW - 17, EY + 11, 19, Red, 2, true);
            P.Text(FString::Printf(TEXT("Штрафные баллы: %d"), L.Penalty), EX + 17, EY + 37, 14, Muted);
            P.Line(EX + 17, EY + 59, EX + EW - 17, EY + 59, Edge, 1);
            float Y = EY + 66.f;
            for (int32 I = 0; I < Count; ++I)
            {
                const auto& E = L.Errors[Total - 1 - I];
                const bool HasValue = !E.Measurement.IsEmpty();
                P.Round(EX + 17, Y + 4, 3, HasValue ? 43 : 25, 1.5f, Red);
                P.Text(E.Message, EX + 29, Y, 14, White, 0, true);
                if (HasValue)
                    P.Text(E.Measurement, EX + 29, Y + 19, 13, Amber, 0, true);
                P.Text(FString::Printf(TEXT("%02d:%02d · Штраф: %d"), int32(E.Time) / 60, int32(E.Time) % 60,
                                       E.Points),
                       EX + 29, Y + (HasValue ? 37 : 19), 12, Muted);
                Y += HasValue ? 61 : 43;
            }
        }
        if (L.IsFinished())
        {
            const float CX = W * .5f, CY = H * .25f;
            P.LessonPanel(CX - 235, CY - 36, 470, 105, LessonGreen);
            P.Text((V->bFullCourse && V->bFullCourseFinished) ? TEXT("КОМПЛЕКСНЫЙ ЗАЧЁТ ЗАВЕРШЁН")
                   : L.bPractice                              ? TEXT("КОНТРОЛЬНАЯ ПОПЫТКА ЗАВЕРШЕНА")
                                                              : TEXT("ОБУЧЕНИЕ ЗАВЕРШЕНО"),
                   CX, CY - 23, 21, LessonGreen, 1, true);
            P.Text(V->bFullCourse && V->bFullCourseFinished
                       ? FString::Printf(TEXT("%s %d / 5 · штраф %d"),
                            V->OnlineMode() && (!V->Network() || !V->Network()->CourseConfirmed(V->CourseRunId))
                            ? TEXT("Предварительно") : TEXT("Итог"),
                            V->CourseGrade,V->CoursePenalty)
                       : FString::Printf(TEXT("Оценка %d / 5 · ошибок %d"), L.Grade(), L.Errors.Num()),
                   CX, CY + 8, 23, LessonInk, 1, true);
            FString Next = TEXT("Не удалось сохранить результат");
            if (L.Saved)
            {
                if(V->bFullCourse && V->bFullCourseFinished && V->OnlineMode())
                    Next=V->Network() && V->Network()->CourseConfirmed(V->CourseRunId)
                        ? TEXT("Зачёт подтверждён сервером")
                        : V->Network() && V->Network()->CourseRejected(V->CourseRunId)
                            ? TEXT("Зачёт отклонён сервером; локальная копия сохранена")
                            : TEXT("Зачёт сохранён. Ожидается подтверждение сервера");
                else if (V->bFullCourse && !V->bFullCourseFinished)
                    Next = V->MenuNotice.IsEmpty() ? TEXT("Следующее задание через несколько секунд") : V->MenuNotice;
                else if (!L.bPractice)
                    Next = FString::Printf(TEXT("Практика без подсказок через %d с"),
                                           FMath::Max(1, FMath::CeilToInt(3.f - V->PracticeDelay)));
                else if (L.WantsComparison() && !V->bFullCourse)
                    Next = FString::Printf(TEXT("Заезд без ABS, ESC и TCS через %d с"),
                                           FMath::Max(1, FMath::CeilToInt(3.f - V->PracticeDelay)));
                else
                    Next = TEXT("Результат сохранён");
            }
            P.Text(Next, CX, CY + 39, 14, L.Saved ? LessonMuted : LessonRed, 1);
            if (L.IsEmergency() && L.bSystemsOff && !L.AssistedAttemptId.IsEmpty())
            {
                const auto& A = L.AssistedMetrics;
                const auto& B = L.Emergency;
                const float PX = CX - 280, PY = CY + 88;
                P.LessonPanel(PX, PY, 560, 154, LessonAmber);
                P.Text(TEXT("СРАВНЕНИЕ ЗАЕЗДОВ"), PX + 18, PY + 11, 16, White, 0, true);
                P.Text(TEXT("С системами / без систем"), PX + 542, PY + 14, 12, Muted, 2);
                P.Text(FString::Printf(TEXT("Скорость входа       %.1f / %.1f км/ч"), A.EntrySpeed,
                                       B.EntrySpeed),
                       PX + 18, PY + 42, 16, White);
                P.Text(FString::Printf(TEXT("Пик скольжения      %.1f° / %.1f°"), A.PeakBeta, B.PeakBeta),
                       PX + 18, PY + 66, 16, White);
                P.Text(FString::Printf(TEXT("Макс. отклонение    %.2f / %.2f м"), A.MaxDeviationCm * .01f,
                                       B.MaxDeviationCm * .01f),
                       PX + 18, PY + 90, 16, White);
                P.Text(FMath::Abs(A.EntrySpeed - B.EntrySpeed) > 3.f
                           ? TEXT("Скорость различалась: сравнение условное")
                           : TEXT("Сходная скорость входа"),
                       PX + 18, PY + 119, 13, Muted);
            }
        }

        // берём положение рамки и точки подхода с карты
        if (const auto* Area = V->CourseRules->FindParking(L.Zone, L.Variant))
        {
            const bool Approach =
                L.Phase == ESchoolLessonPhase::Preparation || L.Phase == ESchoolLessonPhase::Approach;
            if (!L.bPractice && !L.IsFinished() && V->bEngineRunning && (Approach || L.Zone == 3))
            {
                const auto Sample = V->MakeLessonSample();
                const auto Setup = Area->ResolveApproach(Sample.ParkingRadiusCm);
                const FVector Ref = Setup.RearAxle + FVector(0, 0, 8);
                const FVector TurnRef = Setup.TurnRearAxle + FVector(0, 0, 8);
                const FVector Rear = (Sample.Wheels[2] + Sample.Wheels[3]) * .5;
                const float HeadingError = FMath::Abs(FMath::FindDeltaAngleDegrees(Sample.Yaw, Setup.Yaw));
                const bool AngledAlign = Setup.IsDiagonal() || (Setup.bRecorded && L.Zone == 3);
                const bool TurnGuide = !Approach && Setup.IsDiagonal() && L.GuideStage <= 1;
                const bool AtMarker = FVector::Dist2D(Rear, Ref) < (AngledAlign ? 35.f : 30.f) &&
                                      HeadingError < (AngledAlign ? 8.f : 15.f);
                const FVector Goal = Approach ? Ref : TurnGuide ? TurnRef : Area->Center + FVector(0, 0, 8);
                FVector2D Pixel;
                if (PC->ProjectWorldLocationToScreen(Goal, Pixel))
                {
                    const FVector2D Q = Pixel / Scale;
                    if (Q.X > 0 && Q.X < W && Q.Y > 180 && Q.Y < H - 100)
                    {
                        const FLinearColor Color = Approach ? (AtMarker ? Green : Ice) : TurnGuide ? Amber : Green;
                        P.Arc(Q.X, Q.Y, 18, 3, 0, 360, Color);
                        P.Round(Q.X - 3, Q.Y - 3, 6, 6, 3, Color);
                        P.Text(Approach ? TEXT("СТАРТ МАНЁВРА") : TurnGuide ? TEXT("НАЧАЛО ПОВОРОТА")
                                                                       : TEXT("ПАРКОВКА"),
                               Q.X, Q.Y - 37, 14, Color, 1, true);
                        const FString Metric =
                            Approach ? FString::Printf(TEXT("До метки %.2f м · разница угла %.0f°"),
                                                       FVector::Dist2D(Rear, Ref) * .01f, HeadingError)
                            : TurnGuide ? FString::Printf(TEXT("Колёса прямо · %.2f м до поворота"),
                                                         FVector::Dist2D(Rear, TurnRef) * .01f)
                                        : FString::Printf(TEXT("Угол %.0f° · %s"), L.GuideAngle,
                                                          L.bGuideInside ? TEXT("кузов внутри") : TEXT("вход в место"));
                        P.Round(Q.X - 140, Q.Y + 20, 280, 25, 6, LessonSurface);
                        P.Text(Metric, Q.X, Q.Y + 25, 12, LessonInk, 1, true);
                    }
                }
                // показываем положение задней оси машины
                const FRotator Pose(0, Setup.Yaw, 0);
                const FVector Forward = Pose.Vector();
                const FVector Side = Pose.RotateVector(FVector::RightVector);
                auto WorldLine = [&](FVector A, FVector B, FLinearColor Col, float Thickness)
                {
                    FVector2D PA, PB;
                    if (PC->ProjectWorldLocationToScreen(A, PA) && PC->ProjectWorldLocationToScreen(B, PB))
                        P.Line(PA.X / Scale, PA.Y / Scale, PB.X / Scale, PB.Y / Scale, Col, Thickness);
                };
                if (Approach || (L.GuideStage <= 1 && !TurnGuide))
                    WorldLine(Ref - Side * 145, Ref + Side * 145, AtMarker ? Green : Ice, 3.f);
                if (Approach && AngledAlign)
                {
                    // силуэт показывает положение кузова относительно линии оси
                    const FVector Origin = Ref - Forward * SchoolCarGeometry::RearAxleCm;
                    const FVector GhostFront = Origin + Forward * SchoolCarGeometry::HalfLengthCm;
                    const FVector Back = Origin - Forward * SchoolCarGeometry::HalfLengthCm;
                    const FVector Width = Side * SchoolCarGeometry::HalfWidthCm;
                    const FLinearColor GhostTint(Ice.R, Ice.G, Ice.B, .65f);
                    WorldLine(GhostFront - Width, GhostFront + Width, GhostTint, 2.f);
                    WorldLine(Back - Width, Back + Width, GhostTint, 2.f);
                    WorldLine(GhostFront - Width, Back - Width, GhostTint, 2.f);
                    WorldLine(GhostFront + Width, Back + Width, GhostTint, 2.f);
                    WorldLine(GhostFront - Forward * 52.f - Side * 27.f, GhostFront - Forward * 16.f, GhostTint, 2.f);
                    WorldLine(GhostFront - Forward * 16.f, GhostFront - Forward * 52.f + Side * 27.f, GhostTint, 2.f);
                }
                if (TurnGuide)
                {
                    WorldLine(TurnRef - Side * 105, TurnRef + Side * 105, Amber, 3.f);
                    WorldLine(Ref, TurnRef, FLinearColor(Ice.R, Ice.G, Ice.B, .55f), 2.f);
                }
                FVector RearL = Sample.Wheels[2], RearR = Sample.Wheels[3];
                RearL.Z = RearR.Z = Area->Center.Z + 10.f;
                WorldLine(RearL, RearR, Ice, 3.f);

                if (!Approach)
                {
                    const float X = Area->HalfSize.X, Y = Area->HalfSize.Y;
                    const FVector Corners[] = {
                        Area->Center + FVector(-X, -Y, 5), Area->Center + FVector(X, -Y, 5),
                        Area->Center + FVector(X, Y, 5), Area->Center + FVector(-X, Y, 5)};
                    for (int32 I = 0; I < 4; ++I)
                    {
                        FVector2D A, B;
                        if (PC->ProjectWorldLocationToScreen(Corners[I], A) &&
                            PC->ProjectWorldLocationToScreen(Corners[(I + 1) % 4], B))
                            P.Line(A.X / Scale, A.Y / Scale, B.X / Scale, B.Y / Scale, Green, 2);
                    }
                }
            }
        }
    }

    // показываем ближайшую цель маршрута
    if (V->CourseRules && V->bEngineRunning && !V->Lesson.IsFinished() && !V->Lesson.bPractice)
    {
        const auto& L = V->Lesson;
        if (const auto* Route = V->CourseRules->FindRoute(L.Zone, L.Variant))
        {
            const FVector Goal = L.RouteGoal(*Route);
            const bool HillLine = L.Zone == 4 && !L.HillHeld;
            const FLinearColor GoalColor = HillLine && L.HillStopGapCm < 0.f ? Red
                                           : HillLine && L.HillStopGapCm >= 10.f && L.HillStopGapCm <= 100.f
                                               ? Green
                                               : Amber;

            if (HillLine)
            {
                FVector2D A, B;
                const FVector Left = Goal + FVector(0, -Route->HalfWidth, 4.f);
                const FVector Right = Goal + FVector(0, Route->HalfWidth, 4.f);
                if (PC->ProjectWorldLocationToScreen(Left, A) && PC->ProjectWorldLocationToScreen(Right, B))
                    P.Line(A.X / Scale, A.Y / Scale, B.X / Scale, B.Y / Scale, GoalColor, 3.f);
            }
            FVector2D Pixel;
            if (PC->ProjectWorldLocationToScreen(Goal + FVector(0, 0, 15), Pixel))
            {
                const FVector2D Q = Pixel / Scale;
                if (Q.X > 0 && Q.X < W && Q.Y > 180 && Q.Y < H - 100)
                {
                    if (!HillLine)
                    {
                        P.Arc(Q.X, Q.Y, 18, 3, 0, 360, GoalColor);
                        P.Round(Q.X - 3, Q.Y - 3, 6, 6, 3, GoalColor);
                    }
                    P.Text(HillLine                           ? TEXT("СТОП-ЛИНИЯ")
                           : Route->IsRightAngle()           ? (L.RouteIndex < Route->Gates.Num()
                                                                    ? TEXT("ПОВОРОТ") : TEXT("ФИНИШ"))
                           : L.Zone == 6                     ? TEXT("СЛЕДУЮЩИЙ КОНУС")
                           : L.Zone == 5 ? TEXT("НЕРОВНОСТЬ / ФИНИШ")
                                         : TEXT("ФИНИШ"),
                           Q.X, Q.Y - 35, 14, GoalColor, 1, true);
                    const float Distance =
                        HillLine ? L.HillStopGapCm : FVector::Dist2D(V->GetActorLocation(), Goal);
                    P.Text(FString::Printf(TEXT("%.2f м"), Distance * .01f), Q.X, Q.Y + 22, 12, GoalColor, 1);
                }
            }
        }
    }

    // ориентиры на дороге
    if (V->CourseRules && V->bEngineRunning && !V->Lesson.IsFinished())
    {
        const auto& L = V->Lesson;
        const auto* R = V->CourseRules->FindRoad(L.Zone, L.Variant);
        const auto* Route = V->CourseRules->FindRoute(L.Zone, L.Variant);
        if (R || (Route && L.bPractice))
        {
            const FVector Goal = R ? (L.bPractice || L.RoadPassed ? R->Exit : R->Line)
                                   : Route->FinishPoint();
            FVector2D Pixel;
            if (PC->ProjectWorldLocationToScreen(Goal + FVector(0, 0, 12), Pixel))
            {
                const FVector2D Q = Pixel / Scale;
                if (Q.X > 0 && Q.X < W && Q.Y > 180 && Q.Y < H - 100)
                {
                    const bool Finish = L.bPractice || L.RoadPassed || !R;
                    const FLinearColor Color = Finish ? White : L.RoadBlocked ? Red : Green;
                    P.Arc(Q.X, Q.Y, 14, 2.4f, 0, 360, Color);
                    P.Round(Q.X - 92, Q.Y - 48, 184, 30, 7, LessonSurface);
                    P.Text(Finish         ? TEXT("ФИНИШ")
                           : L.Zone == 11 ? TEXT("ПЕШЕХОДНЫЙ ПЕРЕХОД")
                                          : TEXT("СТОП-ЛИНИЯ"),
                           Q.X, Q.Y - 42, 14, LessonInk, 1, true);
                    if (!L.bPractice && R)
                    {
                        P.Round(Q.X - 95, Q.Y + 22, 190, 25, 6, LessonSurface);
                        P.Text(FString::Printf(TEXT("%.1f м · %s"),
                                               Finish ? FVector::Dist2D(V->GetActorLocation(), Goal) * .01f
                                                      : L.RoadGapCm * .01f,
                                               L.RoadBlocked ? TEXT("ожидание") : TEXT("свободно")),
                               Q.X, Q.Y + 27, 12, LessonInk, 1);
                    }
                }
            }
        }
    }

    // ориентиры для упражнений на скользкой площадке
    if (V->CourseRules && V->Lesson.IsEmergency() && !V->Lesson.IsFinished() && V->bEngineRunning)
    {
        const auto& L = V->Lesson;
        if (!L.bPractice || L.Zone != 9)
        {
            FVector Goal = L.EmergencyGoal();
            if (L.bPractice)
                Goal = L.Zone == 7 ? FVector(SchoolEmergency::AvoidFinishX, SchoolEmergency::AvoidY, 2)
                                   : FVector(SchoolEmergency::StraightFinishX, SchoolEmergency::StraightY, 2);
            FVector2D Pixel;
            if (PC->ProjectWorldLocationToScreen(Goal + FVector(0, 0, 12), Pixel))
            {
                const auto Q = Pixel / Scale;
                if (Q.X > 0 && Q.X < W && Q.Y > 180 && Q.Y < H - 100)
                {
                    P.Arc(Q.X, Q.Y, 16, 2.4f, 0, 360, Ice);
                    P.Text(L.bPractice                          ? TEXT("ФИНИШ")
                           : L.Zone == 8 && !L.Emergency.Kicked ? TEXT("МОКРЫЙ УЧАСТОК")
                                                                : TEXT("ЦЕЛЬ"),
                           Q.X, Q.Y - 37, 14, White, 1, true);
                    if (!L.bPractice)
                        P.Text(FString::Printf(TEXT("%.1f м"),
                                               FVector::Dist2D(Goal, V->GetActorLocation()) * .01f),
                               Q.X, Q.Y + 22, 13, White, 1);
                }
            }
        }
        if (!L.bPractice && L.Zone == 8 && L.Emergency.Kicked && !L.Emergency.Recovered)
        {
            const float X = W * .5f, Y = H * .37f;
            P.Round(X - 220, Y - 35, 440, 70, 12, LessonSurface);
            P.Text(TEXT("ВОССТАНОВИ КУРС"), X, Y - 24, 20, Amber, 1, true);
            P.Text(TEXT("Плавная коррекция, затем выравнивание"), X, Y + 6, 15, White, 1);
        }
    }

    // прогресс на мокром круге
    if (V->CourseRules && V->Lesson.Zone == 9 && !V->Lesson.IsFinished() && V->bEngineRunning &&
        V->Lesson.Phase != ESchoolLessonPhase::Preparation && V->Lesson.Phase != ESchoolLessonPhase::Secure)
    {
        const auto& R = V->Lesson.Emergency;
        const float Progress = R.CircleComplete ? 1.f : FMath::Clamp(R.LapDegrees / 355.f, 0.f, .99f);
        const float CX = W * .5f, CY = H * .135f;
        P.LessonPanel(CX - 220, CY, 440, R.CircleComplete ? 104.f : 79.f, R.CircleComplete ? Green : Ice);
        P.Text(R.CircleComplete ? TEXT("КРУГ ЗАСЧИТАН") : TEXT("МОКРЫЙ КРУГ"), CX, CY + 10, 20,
               R.CircleComplete ? Green : White, 1, true);
        P.Round(CX - 192, CY + 43, 384, 7, 3.5f, Track);
        P.Round(CX - 192, CY + 43, 384 * Progress, 7, 3.5f, Green);
        P.Text(FString::Printf(TEXT("%.0f%% · %s"), Progress * 100.f,
                               R.CircleComplete ? TEXT("пройдено") : TEXT("один круг по часовой стрелке")),
               CX, CY + 56, 13, Muted, 1);
        if (R.CircleComplete)
        {
            P.Text(R.StopRadius >= 2400.f && R.StopRadius <= 4500.f ? TEXT("Остановись на асфальте")
                                                                    : TEXT("Вернись на асфальт и остановись"),
                   CX, CY + 79, 18, White, 1, true);
        }
        // после зачёта показываем ближайшее место для остановки
        if (R.CircleComplete && V->SpeedKmh > 1.f)
        {
            const FVector Pos = V->GetActorLocation();
            const float Angle =
                FMath::Atan2(Pos.Y - SchoolEmergency::CircleY, Pos.X - SchoolEmergency::CircleX) + .12f;
            FVector2D L, R0;
            const FVector A(SchoolEmergency::CircleX + 2600.f * FMath::Cos(Angle),
                            SchoolEmergency::CircleY + 2600.f * FMath::Sin(Angle), 5);
            const FVector B(SchoolEmergency::CircleX + 4300.f * FMath::Cos(Angle),
                            SchoolEmergency::CircleY + 4300.f * FMath::Sin(Angle), 5);
            if (PC->ProjectWorldLocationToScreen(A, L) && PC->ProjectWorldLocationToScreen(B, R0))
                P.Line(L.X / Scale, L.Y / Scale, R0.X / Scale, R0.Y / Scale, Green, 3.f);
        }
    }

    // скорость, обороты и передача видны внизу справа
    const float RW = 344, RH = 278, RX = W - M - RW, RY = H - M - RH;
    P.Panel(RX, RY, RW, RH);
    P.Text(V->DriveModeName(), RX + 14, RY + 10, 13, Muted, 0, true);
    const float GX = RX + 224, GY = RY + 119, Radius = 96.f, A0 = 150.f, Sweep = 240.f;
    const float MaxRPM = FMath::Max(1000.f, V->RedlineRPM + 350.f),
                Frac = FMath::Clamp(DisplayRPM / MaxRPM, 0.f, 1.f);
    const float Limit = FMath::Clamp(V->RedlineRPM / MaxRPM, 0.f, 1.f);
    P.Arc(GX, GY, Radius, 9, A0, Sweep, Track);
    P.Arc(GX, GY, Radius, 9, A0 + Sweep * Limit, Sweep * (1 - Limit), C(119, 37, 43));
    P.Arc(GX, GY, Radius + 1, 18, A0, Sweep * Frac, C(77, 211, 235, .10f));
    const float Normal = FMath::Min(Frac, .81f);
    P.Arc(GX, GY, Radius, 9, A0, Sweep * Normal, Ice);
    if (Frac > .81f)
        P.Arc(GX, GY, Radius, 9, A0 + Sweep * .81f, Sweep * (FMath::Min(Frac, Limit) - .81f), Amber);
    if (Frac > Limit)
        P.Arc(GX, GY, Radius, 9, A0 + Sweep * Limit, Sweep * (Frac - Limit), Red);
    for (int I = 0; I <= int(MaxRPM / 1000.f); ++I)
    {
        const float A = FMath::DegreesToRadians(A0 + Sweep * I * 1000.f / MaxRPM);
        const float X = FMath::Cos(A), Y = FMath::Sin(A);
        P.Line(GX + X * 80, GY + Y * 80, GX + X * 87, GY + Y * 87, C(132, 157, 176), 1.2f);
        P.Text(FString::FromInt(I), GX + X * 70, GY + Y * 70 - 7, 12, I >= 6 ? Amber : Muted, 1, true);
    }
    P.Text(FString::Printf(TEXT("%03d"), FMath::RoundToInt(FMath::Max(0.f, DisplaySpeed))), GX, GY - 31, 61,
           White, 1, true);
    P.Text(TEXT("км/ч"), GX, GY + 24, 14, Muted, 1);
    P.Text(FString::Printf(TEXT("%.0f об/мин"), DisplayRPM), GX, GY + 44, 15, V->bRevLimiter ? Amber : Muted,
           1, true);
    const float GearX = GX - 32, GearY = GY + 68;
    P.Round(GearX, GearY, 64, 43, 11, Inset);
    P.Text(GearText(V->Gear), GX - 7, GearY + 2, 36, White, 1, true);
    P.Round(GearX + 43, GearY + 6, 15, 17, 5, V->bAutomaticClutch ? C(30, 75, 77) : C(79, 54, 112));
    P.Text(V->bAutomaticClutch ? TEXT("A") : TEXT("M"), GearX + 50.5f, GearY + 8, 12,
           V->bAutomaticClutch ? Ice : Violet, 1, true);
    if (V->bRevLimiter)
        P.Text(TEXT("ОТСЕЧКА"), GX, RY + 32, 13, Amber, 1, true);

    // белая метка показывает, насколько разомкнуто сцепление
    const float PX = RX + 15, PY = RY + 66, PH = 111, BW = 19;
    const TCHAR* PN[] = {TEXT("СЦ"), TEXT("Т"), TEXT("Г")};
    const FLinearColor PCOL[] = {Violet, Red, Green};
    P.Text(TEXT("ПЕДАЛИ"), PX + 40, RY + 38, 12, Muted, 1, true);
    for (int I = 0; I < 3; ++I)
    {
        const float X = PX + I * 28;
        P.Vertical(X, PY, BW, PH, DisplayPedals[I], PCOL[I]);
        if (I == 0)
        {
            const float Marker = PY + PH * (1.f - FMath::Clamp(1.f - V->ClutchEngagement, 0.f, 1.f));
            P.Box(X - 2, FMath::Clamp(Marker, PY + 1, PY + PH - 2), BW + 4, 2, White);
        }
        P.Text(PN[I], X + BW * .5f, PY + PH + 5, 13, Muted, 1, true);
        P.Text(FString::Printf(TEXT("%.0f"), DisplayPedals[I] * 100), X + BW * .5f, PY + PH + 22, 12, White,
               1);
    }
    P.Text(TEXT("РУЛЬ"), PX + 40, RY + 214, 11, Muted, 1);
    P.Round(PX, RY + 230, 76, 5, 2.5f, Track);
    P.Round(PX + 36 + 34 * FMath::Clamp(V->Steering, -1.f, 1.f), RY + 227, 4, 11, 2, Ice);

    // подсвечиваем систему, когда она помогает водителю
    P.Signal(RX + 112, RY + 232, 66, TEXT("ABS"), V->bABSEnabled, AssistEnvelope[0], T, Amber);
    P.Signal(RX + 185, RY + 232, 66, TEXT("ESC"), V->bESCEnabled, AssistEnvelope[1], T + .11f, Violet);
    P.Signal(RX + 258, RY + 232, 72, TEXT("TCS"), V->bTCSEnabled && V->bESCEnabled, AssistEnvelope[2],
             T + .23f, Ice);

    // размещаем лампы над приборами
    P.Lamp(RX, RY - 34, 62, TEXT("←"), FlashingSignal < 0, Green);
    P.CheckLamp(RX + 68, RY - 34, 62, TEXT("СВЕТ"), V->bHeadlights);
    P.CheckLamp(RX + 136, RY - 34, 68, TEXT("РЕМЕНЬ"), V->bBeltFastened);
    P.Lamp(RX + 210, RY - 34, 66, TEXT("РУЧНИК"), V->ParkingBrakeAmount > .1f, Red);
    P.Lamp(RX + 282, RY - 34, 62, TEXT("→"), FlashingSignal > 0, Green);
    if (V->bStartGasLatch || V->bWaitPadPedals)
    {
        P.Round(RX, RY - 73, RW, 31, 9, Dark);
        P.Text(V->bStartGasLatch ? TEXT("Отпусти газ после запуска")
                                 : TEXT("Отпусти педали перед сменой режима"),
               RX + RW * .5f, RY - 65, 15, Amber, 1, true);
    }
    // показываем ход подвески и нагрузку на колёса
    if (bDetailed)
    {
        const float LW = 248.f, LH = SuspensionHeight, LX = M, LY = H - M - LH;
        P.Panel(LX, LY, LW, LH);
        P.Text(TEXT("ПОДВЕСКА"), LX + 15, LY + 13, 16, White, 0, true);

        const float CX = LX + LW * .5f;
        P.Round(CX - 29, LY + 49, 58, 130, 16, C(35, 54, 64));
        P.Round(CX - 20, LY + 76, 40, 65, 8, C(13, 25, 32));
        P.Round(CX - 19, LY + 57, 38, 13, 4, C(58, 83, 91));
        P.Round(CX - 19, LY + 151, 38, 13, 4, C(58, 83, 91));
        P.Line(CX - 9, LY + 44, CX, LY + 36, Muted, 1.8f);
        P.Line(CX, LY + 36, CX + 9, LY + 44, Muted, 1.8f);

        const float MaxTravel = FMath::Max(1.f, V->BumpTravelCm + V->DroopTravelCm);
        const float Zero = FMath::Clamp(V->DroopTravelCm / MaxTravel, 0.f, 1.f);
        for (int I = 0; I < 4; ++I)
        {
            const bool Right = (I % 2) != 0;
            const float X = LX + (Right ? LW - 53 : 29), Y = LY + (I < 2 ? 52 : 128);
            const float SH = 53.f, SW = 22.f;
            const bool Contact = V->WheelStates[I].bGrounded;
            const FLinearColor Color = Contact ? Ice : Red;
            const float Pos = FMath::Clamp((DisplayTravel[I] + V->DroopTravelCm) / MaxTravel, 0.f, 1.f);

            P.Round(X, Y, SW, SH, 6, Track);
            const float Mid = Y + SH * (1.f - Zero);
            const float Marker = Y + SH * (1.f - Pos);
            const float FillHeight = FMath::Abs(Mid - Marker);
            if (FillHeight > .5f)
                P.Round(X + 3, FMath::Min(Mid, Marker), SW - 6, FillHeight, 3, Color);
            for (int Tick = 1; Tick <= 3; ++Tick)
                P.Box(X + SW + 4, Y + SH * Tick / 4.f, 3, 1, Edge);
            P.Box(X - 3, Mid, SW + 6, 1, Muted);
            P.Round(X - 2, FMath::Clamp(Marker - 2, Y, Y + SH - 4), SW + 4, 4, 2, White);

            // подсвечиваем колесо, когда оно отрывается от дороги
            P.Round(CX + (Right ? 32 : -44), LY + (I < 2 ? 60 : 139), 12, 28, 4,
                    Contact ? C(12, 22, 29) : Red);
            P.Round(CX + (Right ? 36 : -40), LY + (I < 2 ? 67 : 146), 4, 14, 2, Contact ? Green : Red);
        }

        // показываем нагрузку цветной полосой
        const float Balance = Load > 1.f ? FMath::Clamp(Front / Load, 0.f, 1.f) : .5f;
        P.Text(TEXT("ПЕРЕД"), LX + 15, LY + 203, 11, Muted, 0, true);
        P.Text(TEXT("ЗАД"), LX + LW - 15, LY + 203, 11, Muted, 2, true);
        P.Round(LX + 15, LY + 221, LW - 30, 6, 3, Violet);
        if (Balance > 0.f)
            P.Round(LX + 15, LY + 221, (LW - 30) * Balance, 6, 3, Ice);
        P.Box(LX + 15 + (LW - 30) * Balance - 1, LY + 218, 2, 12, White);
    }
    // выводим в центре одну подсказку
    const auto& Lesson = V->Lesson;
    const bool Guided = V->CourseRules && Lesson.IsGraded() && !Lesson.bPractice && !Lesson.IsFinished();
    const bool StepPrompt = Guided && (Lesson.Phase == ESchoolLessonPhase::Preparation ||
                                       Lesson.Phase == ESchoolLessonPhase::Secure);
    if (StepPrompt)
    {
        const float CX = W * .5f, CY = H * .37f;
        const FString& Message = Lesson.Hint;
        const bool Keys = !HintInfo.Keys.IsEmpty();
        const float Width = FMath::Clamp(float(Message.Len()) * 14.f + 70.f, 360.f, 620.f);
        const float Height = Keys ? 124.f : 82.f;
        const float Top = CY - Height * .5f;
        P.Round(CX - Width * .5f, Top, Width, Height, 13, LessonSurface);
        P.Round(CX - Width * .5f + 12, Top + 16, 4, Height - 32, 2, Ice);
        P.Text(Message, CX, Top + 12, 23, White, 1, true);
        P.Text(HintInfo.Explanation, CX, Top + 43, 15, Muted, 1);
        if (Keys)
            P.KeyRow(HintInfo.Keys, CX, Top + 77);
    }
    else if (EngineOffAlpha > .015f && !Lesson.bPractice && (!V->CourseRules || !Lesson.IsFinished()))
    {
        const float A = EngineOffAlpha, CX = W * .5f, CY = H * .37f;
        auto Fade = [&](FLinearColor Color)
        {
            Color.A *= A;
            return Color;
        };
        P.Round(CX - 230, CY - 49, 460, V->SpeedKmh <= 2.f ? 139.f : 98.f, 18, Fade(C(9, 15, 23, .94f)));
        P.Round(CX - 212, CY - 27, 5, 50, 2.5f, Fade(Red));
        P.Text(TEXT("ДВИГАТЕЛЬ ВЫКЛЮЧЕН"), CX, CY - 28, 24, Fade(White), 1, true);
        P.Text(V->SpeedKmh > 2.f ? TEXT("Остановись, чтобы запустить двигатель")
                                 : TEXT("Запусти двигатель перед началом движения"),
               CX, CY + 13, 17, Fade(Muted), 1);
        if (V->SpeedKmh <= 2.f)
        {
            TArray<ESchoolHintKey> StartKeys;
            if (Device == ESchoolHintDevice::Keyboard)
                StartKeys.Add(ESchoolHintKey::I);
            else if (Device == ESchoolHintDevice::DualSense)
                StartKeys = {ESchoolHintKey::R2, ESchoolHintKey::L3};
            else
                StartKeys = {ESchoolHintKey::RT, ESchoolHintKey::LS};
            P.KeyRow(StartKeys, CX, CY + 55);
        }
    }
    if (V->ParkingCaptureNoticeUntil > FPlatformTime::Seconds() &&
        V->ParkingCaptureAttemptId == Lesson.AttemptId && Lesson.IsParking())
    {
        const float CX = W * .5f;
        const FLinearColor Color = V->bParkingCaptureWritten ? Ice : Amber;
        const FString Message = V->bParkingCaptureWritten
                                    ? FString::Printf(TEXT("Позиция записана · место %d"), Lesson.Variant)
                                    : TEXT("Не удалось записать позицию");
        P.Round(CX - 134.f, 18.f, 268.f, 30.f, 7.f, LessonSurface);
        P.Text(Message, CX, 24.f, 14, Color, 1, true);
    }
    PresentFrame();
}

// убираем подписи при выходе из карты
void ASchoolVehicleHUD::EndPlay(const EEndPlayReason::Type Reason)
{
    if (TextLayer && GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->RemoveViewportWidgetContent(TextLayer.ToSharedRef());
    }
    TextLayer.Reset();
    Super::EndPlay(Reason);
}
