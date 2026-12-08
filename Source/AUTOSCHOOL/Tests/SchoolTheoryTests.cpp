// проверки учебных примеров
#include "Vehicle/SchoolVehiclePawn.h"
#include "Training/SchoolTheory.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

namespace
{
// проходим учебный экран теми же методами, которые вызывает игрок
void ReadAll(FSchoolTheorySession& S)
{
    const auto* M = FindSchoolTheory(S.Zone);
    for (int32 I = 0; I < M->Pages.Num(); ++I)
        S.Confirm();
}

void AnswerAll(FSchoolTheorySession& S, int32 CorrectCount)
{
    const auto* M = FindSchoolTheory(S.Zone);
    for (int32 I = 0; I < M->Questions.Num(); ++I)
    {
        const auto& Q = M->Questions[I];
        S.Selected = I < CorrectCount ? Q.Correct : (Q.Correct + 1) % Q.Choices.Num();
        S.Confirm();
        S.Confirm();
    }
}
}

void RunSchoolTheoryUnits()
{
    int32 Modules = 0, Pages = 0, Questions = 0, Checks = 0, Failures = 0;
    auto Check = [&](bool Ok)
    {
        ++Checks;
        Failures += !Ok;
    };
    for (const auto& M : GetSchoolTheoryModules())
    {
        ++Modules;
        Pages += M.Pages.Num();
        Questions += M.Questions.Num();
        Check(M.Pages.Num() == 3 && M.Questions.Num() == 5 && !M.Title.IsEmpty());
        for (const auto& P : M.Pages)
            Check(!P.Title.IsEmpty() && !P.Text.IsEmpty() && !P.Source.IsEmpty());
        for (const auto& Q : M.Questions)
            Check(Q.Choices.Num() == 3 && Q.Choices.IsValidIndex(Q.Correct) && !Q.Text.IsEmpty() &&
                  !Q.Explanation.IsEmpty() && !Q.Source.IsEmpty());

        FSchoolTheorySession S;
        Check(S.Open(M.Zone, 1) && !S.Passed() && S.Answers.IsEmpty());
        S.Move(-1);
        Check(S.Page == 0);
        ReadAll(S);
        Check(S.Screen == ESchoolTheoryScreen::Question && S.Question == 0);
        S.Move(-1);
        S.Move(99);
        Check(S.Selected == 2);
        S.Selected = M.Questions[0].Correct;
        S.Confirm();
        Check(S.Screen == ESchoolTheoryScreen::Feedback && S.Answers.Num() == 1);
        S.Move(1);
        Check(S.Selected == M.Questions[0].Correct && S.Answers.Num() == 1);
        // новый тест не переносит ответы и идентификатор старого
        const FString Id = S.AttemptId;
        Check(S.Open(M.Zone, 1) && S.AttemptId != Id && S.Answers.IsEmpty());
        ReadAll(S);
        AnswerAll(S, 3);
        Check(!S.Passed() && S.CorrectCount() == 3 && S.Screen == ESchoolTheoryScreen::Result);
        S.bSaved = true;
        Check(!S.OpenDriverAssistBriefing());
        S.Open(M.Zone, 2);
        ReadAll(S);
        AnswerAll(S, 4);
        Check(S.Passed() && S.CorrectCount() == 4 && S.Variant == 2);
        const bool AssistLesson = M.Zone == 7 || M.Zone == 8 || M.Zone == 9;
        Check(!S.OpenDriverAssistBriefing());
        S.bSaved = true;
        Check(S.OpenDriverAssistBriefing() == AssistLesson && S.bDriverAssistBriefing == AssistLesson);
        Check(S.Passed() && !S.OpenDriverAssistBriefing() && S.Answers.Num() == 5);
        S.Open(M.Zone, 1);
        Check(!S.bDriverAssistBriefing);
        ReadAll(S);
        AnswerAll(S, 5);
        Check(S.Passed() && S.CorrectCount() == 5);
        const int32 Count = S.Answers.Num();
        S.Confirm();
        Check(S.Answers.Num() == Count);
    }
    FSchoolTheorySession Unknown;
    Check(!Unknown.Open(1, 1) && !Unknown.Open(15, 1) && !Unknown.Open(12, 1));
    Check(Modules == 12 && Pages == 36 && Questions == 60);

    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"modules\":%d,\"pages\":%d,\"questions\":%d,\"checks\":%d,\"failures\":%d}\n"),
        Failures ? TEXT("FAIL") : TEXT("PASS"), Modules, Pages, Questions, Checks, Failures);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/TheoryUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_THEORY_UNITS %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

void ASchoolVehiclePawn::RunTheoryIntegrationTest()
{
    // проверяем переходы между уроками на учебной карте
    // тестовые записи хранятся отдельно от истории курсанта
    PassedTheory.Reset();
    const bool GateCourse = !RequestLessonStart(12, 1) && !MenuNotice.IsEmpty();
    const FString InitialAttempt = Lesson.AttemptId;
    const bool Open = RequestLessonStart(2, 1) && Theory.bOpen && !Lesson.IsGraded();
    ReadAll(Theory);
    AnswerAll(Theory, 3);
    const FString FailedId = Theory.AttemptId;
    ConfirmTheory(); // сохраняем неудачную попытку и читаем запись снова
    const bool FailDenied = Theory.bOpen && Theory.Screen == ESchoolTheoryScreen::Reading &&
                            Theory.AttemptId != FailedId && !PassedTheory.Contains(2) &&
                            Lesson.AttemptId == InitialAttempt && !Lesson.IsGraded();

    ReadAll(Theory);
    AnswerAll(Theory, 4);
    const FString PassedId = Theory.AttemptId;
    ConfirmTheory(); // сохраняем успешную попытку и открываем выбранную парковку
    const bool PassAllowed = !Theory.bOpen && Lesson.Zone == 2 && !Lesson.bPractice &&
                             Lesson.TheoryAttemptId == PassedId && PassedTheory.FindRef(2) == PassedId;
    LoadTheoryProgress();
    const bool Reload = PassedTheory.FindRef(2) == PassedId;
    // повторная попытка использует новую запись вождения, сохраняя связь с теорией
    const FString DrivingId = Lesson.AttemptId;
    RestartTrainingAttempt();
    const bool Repeat = Lesson.AttemptId != DrivingId && Lesson.TheoryAttemptId == PassedId;
    const bool GateCourseAgain = !RequestLessonStart(12, 1);
    const bool EmergencyOpen = RequestLessonStart(7, 1);
    ReadAll(Theory);
    AnswerAll(Theory, 4);
    const FString BeforeBriefing = Lesson.AttemptId;
    ConfirmTheory();
    const bool Briefing = EmergencyOpen && Theory.bOpen && Theory.bSaved && Theory.bDriverAssistBriefing &&
                          Lesson.AttemptId == BeforeBriefing;
    ConfirmTheory();
    const bool AssistedTraining = !Theory.bOpen && Lesson.Zone == 7 && !Lesson.bPractice &&
                                  bABSEnabled && bESCEnabled && bTCSEnabled;
    Lesson.Phase = ESchoolLessonPhase::Finished;
    Lesson.Saved = true;
    const FString TrainingId = Lesson.AttemptId;
    const bool AssistedPractice = SelectTrainingZone(7, 1, true) && Lesson.bPractice &&
                                  Lesson.TrainingAttemptId == TrainingId && Lesson.WantsComparison() &&
                                  bABSEnabled && bESCEnabled && bTCSEnabled;
    Lesson.Phase = ESchoolLessonPhase::Finished;
    Lesson.Saved = true;
    Lesson.Emergency.EntrySpeed = 38.f;
    const FString Baseline = Lesson.AttemptId;
    const bool NoAssists = SelectTrainingZone(7, 1, true, true) && Lesson.bPractice && Lesson.bSystemsOff &&
                           !bABSEnabled && !bESCEnabled && !bTCSEnabled && Lesson.AssistedAttemptId == Baseline &&
                           Lesson.AssistedMetrics.EntrySpeed == 38.f && Lesson.AttemptId != Baseline &&
                           !Lesson.WantsComparison();
    const bool RestoredAssists = SelectTrainingZone(7, 1) && bABSEnabled && bESCEnabled && bTCSEnabled;
    const bool Pass = GateCourse && Open && FailDenied && PassAllowed && Reload && Repeat && GateCourseAgain &&
                      Briefing && AssistedTraining && AssistedPractice && NoAssists && RestoredAssists;
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_DRIVER_ASSIST_LESSON briefing=%d guided=%d practice=%d off=%d restored=%d"),
           Briefing, AssistedTraining, AssistedPractice, NoAssists, RestoredAssists);
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"course_gate\":%d,\"open_before_driving\":%d,\"fail_denied\":%d,\"pass_allowed\":%d,\"reload\":%d,\"repeat_link\":%d,\"course_gate_again\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), GateCourse, Open, FailDenied, PassAllowed, Reload, Repeat,
        GateCourseAgain);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/TheoryIntegrationReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_THEORY_INTEGRATION %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

#include "Training/SchoolTheory.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"

void RunSchoolOnlineUnits()
{
    int32 Tests=0,Failures=0;
    auto Check=[&](bool Ok,const TCHAR* Name)
    {
        ++Tests;
        if(!Ok) ++Failures;
        UE_LOG(LogTemp,Display,TEXT("SCHOOL_ONLINE_UNIT %s %s"),Name,Ok?TEXT("PASS"):TEXT("FAIL"));
    };
    FSchoolTheorySession S;
    Check(S.Open(2,1),TEXT("open"));
    S.bServerMode=true;
    for(int32 I=0;I<3;++I) S.Confirm();
    Check(S.Screen==ESchoolTheoryScreen::Question,TEXT("reading_to_exam"));
    for(int32 I=0;I<5;++I)
    {
        S.Selected=0;
        S.Confirm();
        Check(S.Screen==(I<4?ESchoolTheoryScreen::Question:ESchoolTheoryScreen::Result),TEXT("no_local_feedback"));
    }
    Check(S.Answers.Num()==5,TEXT("five_answers"));
    Check(S.CorrectCount()==0 && !S.Passed() && !S.IsCorrect(0),TEXT("no_client_grade"));
    S.ServerScore=3;
    S.ServerCorrect={true,true,true,false,false};
    Check(!S.Passed() && S.CorrectCount()==3,TEXT("server_fail"));
    S.ServerScore=4;
    S.ServerCorrect={true,true,true,true,false};
    Check(S.Passed() && S.CorrectCount()==4 && S.IsCorrect(0) && !S.IsCorrect(4),TEXT("server_pass"));
    Check(S.Open(3,1) && !S.bServerMode && S.ServerScore==-1,TEXT("new_attempt_reset"));
    const FString Dir=FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage30");
    IFileManager::Get().MakeDirectory(*Dir,true);
    const FString Report=FString::Printf(TEXT("{\"status\":\"%s\",\"tests\":%d,\"failed\":%d}\n"),Failures?TEXT("FAIL"):TEXT("PASS"),Tests,Failures);
    FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("OnlineUnitReport.json")));
    UE_LOG(LogTemp,Display,TEXT("SCHOOL_ONLINE_UNITS %s"),*Report);
    FPlatformMisc::RequestExit(false);
}
