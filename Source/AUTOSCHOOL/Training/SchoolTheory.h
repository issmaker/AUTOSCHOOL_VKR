// учебные материалы и проверка знаний отделены от физики автомобиля
#pragma once

#include "CoreMinimal.h"

struct FSchoolTheoryPage
{
    FString Title;
    FString Text;
    FString Source;
};

struct FSchoolTheoryQuestion
{
    FString Text;
    TArray<FString> Choices;
    int32 Correct = 0;
    FString Explanation;
    FString Source;
};

struct FSchoolTheoryModule
{
    int32 Zone = 0;
    FString Title;
    TArray<FSchoolTheoryPage> Pages;
    TArray<FSchoolTheoryQuestion> Questions;
};

const FSchoolTheoryModule* FindSchoolTheory(int32 Zone);

inline bool IsTheoryOnly(int32 Zone)
{
    return Zone == 13 || Zone == 14;
}

inline bool IsDriverAssistLesson(int32 Zone)
{
    return Zone >= 7 && Zone <= 9;
}

const TArray<FSchoolTheoryModule>& GetSchoolTheoryModules();

enum class ESchoolTheoryScreen : uint8
{
    Reading,
    Question,
    Feedback,
    Result
};

struct FSchoolTheorySession
{
    bool bOpen = false;
    bool bSaved = false;
    bool bDriverAssistBriefing = false;
    bool bServerMode = false, bSubmitting = false;
    int32 ServerScore = -1, ReviewIndex = 0;
    TArray<bool> ServerCorrect;
    TArray<FString> ServerExplanations;
    FString ServerNotice;
    bool IsCorrect(int32 I) const;
    int32 Zone = 0, Variant = 1;
    int32 Page = 0, Question = 0, Selected = 0;
    ESchoolTheoryScreen Screen = ESchoolTheoryScreen::Reading;
    FString AttemptId;
    TArray<int32> Answers;

    static constexpr int32 PassCount = 4;
    bool Open(int32 InZone, int32 InVariant);
    bool OpenDriverAssistBriefing();
    void Move(int32 Direction);
    void Confirm();
    int32 CorrectCount() const;
    bool Passed() const;
};
