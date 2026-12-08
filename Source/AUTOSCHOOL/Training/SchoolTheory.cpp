#include "Training/SchoolTheory.h"

bool FSchoolTheorySession::Open(int32 InZone, int32 InVariant)
{
    const auto* Module = FindSchoolTheory(InZone);
    if (!Module || Module->Pages.IsEmpty() || Module->Questions.Num() < PassCount || InVariant < 1)
        return false;

    *this = FSchoolTheorySession();
    bOpen = true;
#if UE_BUILD_SHIPPING
    bServerMode = true;
#endif
    Zone = InZone;
    Variant = InVariant;
    AttemptId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    return true;
}

bool FSchoolTheorySession::OpenDriverAssistBriefing()
{
    if (!bOpen || bDriverAssistBriefing || !IsDriverAssistLesson(Zone) || !bSaved || !Passed())
        return false;

    bDriverAssistBriefing = true;
    ServerNotice.Reset();
    return true;
}

void FSchoolTheorySession::Move(int32 Direction)
{
    const auto* Module = FindSchoolTheory(Zone);
    if (!bOpen || !Module || bDriverAssistBriefing)
        return;

    if (Screen == ESchoolTheoryScreen::Reading)
    {
        Page = FMath::Clamp(Page + Direction, 0, Module->Pages.Num() - 1);
    }
    else if (bServerMode && Screen == ESchoolTheoryScreen::Result && ServerScore >= 0)
        ReviewIndex = FMath::Clamp(ReviewIndex + Direction, 0, Module->Questions.Num() - 1);
    else if (Screen == ESchoolTheoryScreen::Question)
    {
        const int32 Count = Module->Questions[Question].Choices.Num();
        Selected = FMath::Clamp(Selected + Direction, 0, Count - 1);
    }
}

void FSchoolTheorySession::Confirm()
{
    const auto* Module = FindSchoolTheory(Zone);
    if (!bOpen || !Module)
        return;

    switch (Screen)
    {
    case ESchoolTheoryScreen::Reading:
        if (Page + 1 < Module->Pages.Num())
            ++Page;
        else
            Screen = ESchoolTheoryScreen::Question;
        break;
    case ESchoolTheoryScreen::Question:
        // один подтверждённый ответ на вопрос, повторное подтверждение не переписывает ответ
        if (Answers.Num() == Question && Module->Questions[Question].Choices.IsValidIndex(Selected))
        {
            Answers.Add(Selected);
            if (!bServerMode)
                Screen = ESchoolTheoryScreen::Feedback;
            else if (Question + 1 < Module->Questions.Num())
            {
                ++Question;
                Selected = 0;
            }
            else
                Screen = ESchoolTheoryScreen::Result;
        }
        break;
    case ESchoolTheoryScreen::Feedback:
        if (Question + 1 < Module->Questions.Num())
        {
            ++Question;
            Selected = 0;
            Screen = ESchoolTheoryScreen::Question;
        }
        else
            Screen = ESchoolTheoryScreen::Result;
        break;
    case ESchoolTheoryScreen::Result:
        // следующее действие выполняет контроллер учебного меню
        break;
    }
}

bool FSchoolTheorySession::IsCorrect(int32 I) const
{
    if (bServerMode)
        return ServerCorrect.IsValidIndex(I) && ServerCorrect[I];
#if UE_BUILD_SHIPPING
    return false;
#else
    const auto* M = FindSchoolTheory(Zone);
    return M && Answers.IsValidIndex(I) && M->Questions.IsValidIndex(I) && Answers[I] == M->Questions[I].Correct;
#endif
}

int32 FSchoolTheorySession::CorrectCount() const
{
    if (bServerMode) return FMath::Max(0, ServerScore);
#if UE_BUILD_SHIPPING
    return 0;
#else
    const auto* Module = FindSchoolTheory(Zone);
    if (!Module)
        return 0;

    int32 Score = 0;
    for (int32 I = 0; I < Answers.Num() && I < Module->Questions.Num(); ++I)
        Score += Answers[I] == Module->Questions[I].Correct;
    return Score;
#endif
}

bool FSchoolTheorySession::Passed() const
{
    const auto* Module = FindSchoolTheory(Zone);
    return (!bServerMode || ServerScore >= 0) && Module && Screen == ESchoolTheoryScreen::Result && Answers.Num() == Module->Questions.Num() &&
           CorrectCount() >= PassCount;
}
