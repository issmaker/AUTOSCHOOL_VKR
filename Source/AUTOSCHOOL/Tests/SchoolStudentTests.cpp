// проверяем историю отдельно от настоящих записей курсанта
#include "Vehicle/SchoolVehiclePawn.h"
#include "UI/SchoolMainMenu.h"
#include "Vehicle/SchoolSonyPad.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Online/SchoolStudentProfile.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"

namespace
{
void Fixture(const FString& Root, const TCHAR* Folder, const TCHAR* Name, const FString& Json)
{
    const FString Dir = Root / Folder;
    IFileManager::Get().MakeDirectory(*Dir, true);
    FFileHelper::SaveStringToFile(Json, *(Dir / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}

void RunSchoolStudentUnits()
{
    const FString Root = FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/QAStudentUnits") /
                         FGuid::NewGuid().ToString(EGuidFormats::Digits);
    FSchoolStudentProfile P;
    const bool Created = P.LoadOrCreate(Root) && P.Ready && !P.Id.IsEmpty();
    const FString Id = P.Id;
    P.Volume = .35f;
    const bool Saved = P.SavePreferences(Root);
    FSchoolStudentProfile Q;
    const bool Reload = Q.LoadOrCreate(Root) && Q.Id == Id && FMath::IsNearlyEqual(Q.Volume, .35f);
    const FString Owner = FString::Printf(TEXT("\"student_id\":\"%s\","), *Id);
    Fixture(
        Root, TEXT("TheoryResults"), TEXT("theory.json"),
        TEXT("{") + Owner +
            TEXT(
                "\"content_version\":1,\"theory_attempt_id\":\"theory1\",\"lesson_id\":2,\"correct\":4,\"total\":5,\"passed\":true,\"finished_utc\":\"2026-12-01T10:00:00Z\"}"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("training.json"),
        TEXT("{") + Owner +
            TEXT(
                "\"attempt_id\":\"training1\",\"lesson_id\":2,\"mode\":\"training\",\"grade\":5,\"completed\":true,\"penalty\":0,\"duration_s\":40,\"finished_utc\":\"2026-12-01T10:01:00Z\"}"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("practice.json"),
        TEXT("{") + Owner +
            TEXT(
                "\"attempt_id\":\"practice1\",\"lesson_id\":2,\"mode\":\"practice\",\"grade\":4,\"completed\":true,\"penalty\":5,\"duration_s\":42,\"finished_utc\":\"2026-12-01T10:02:00Z\",\"errors\":[{\"message\":\"Слишком быстро\",\"measurement\":\"Было 15 · лимит 12\"}]}"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("incomplete.json"),
        TEXT("{") + Owner +
            TEXT(
                "\"attempt_id\":\"incomplete1\",\"lesson_id\":2,\"mode\":\"practice\",\"grade\":1,\"completed\":false,\"finished_utc\":\"2026-12-01T10:03:00Z\"}"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("legacy.json"),
        TEXT(
            "{\"attempt_id\":\"legacy1\",\"lesson_id\":3,\"grade\":5,\"completed\":true,\"finished_utc\":\"2026-12-01T09:00:00Z\"}"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("foreign.json"),
        TEXT(
            "{\"student_id\":\"other\",\"attempt_id\":\"foreign1\",\"lesson_id\":2,\"mode\":\"practice\",\"grade\":5,\"completed\":true}"));
    Fixture(Root, TEXT("LessonResults"), TEXT("broken.json"), TEXT("{broken"));
    Fixture(
        Root, TEXT("LessonResults"), TEXT("duplicate.json"),
        TEXT("{") + Owner +
            TEXT(
                "\"attempt_id\":\"practice1\",\"lesson_id\":2,\"mode\":\"practice\",\"grade\":4,\"completed\":true,\"penalty\":5,\"duration_s\":42,\"finished_utc\":\"2026-12-01T10:02:00Z\",\"errors\":[{\"message\":\"Слишком быстро\",\"measurement\":\"Было 15 · лимит 12\"}]}"));

    Q.Refresh(Root);
    const bool History = Q.History.Num() == 5;
    const bool Sort = History && Q.History[0].Id == TEXT("incomplete1");
    const bool Scores = Q.BestTheory(2) == 4 && Q.BestPractice(2) == 4 && Q.TrainingDone(2) &&
                        Q.CompletedPracticeCount() == 1;
    const bool Legacy = Q.History.ContainsByPredicate([](const FSchoolStudentRecord& R)
                                                      { return R.Id == TEXT("legacy1") && R.Legacy; });
    const bool Error = Q.History.ContainsByPredicate(
        [](const FSchoolStudentRecord& R)
        {
            return R.Id == TEXT("practice1") && R.Errors.Num() == 1 && R.Errors[0].Contains(TEXT("лимит 12"));
        });
    TMap<int32, FString> Passed;
    Passed.Add(2, TEXT("theory1"));
    Passed.Add(13, TEXT("signs"));
    Passed.Add(14, TEXT("situations"));
    const bool Next = Q.NextZone(Passed) == 3;
    const bool Scope = Q.Accepts(Id) && Q.Accepts(FString()) && !Q.Accepts(TEXT("other"));

    // повреждение файла профиля не должно уничтожить прежнюю историю
    const FString BrokenRoot = Root / TEXT("BrokenProfile");
    Fixture(BrokenRoot, TEXT("StudentProfile"), TEXT("Profile.json"), TEXT("{invalid"));
    FSchoolStudentProfile Broken;
    const bool Reject = !Broken.LoadOrCreate(BrokenRoot) && !Broken.Ready;
    const bool Pass =
        Created && Saved && Reload && History && Sort && Scores && Legacy && Error && Next && Scope && Reject;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"create\":%d,\"save\":%d,\"reload\":%d,\"history\":%d,\"sort\":%d,\"scores\":%d,\"legacy\":%d,\"errors\":%d,\"next\":%d,\"scope\":%d,\"reject_corrupt\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Created, Saved, Reload, History, Sort, Scores, Legacy, Error,
        Next, Scope, Reject);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/StudentUnitReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_STUDENT_UNITS %s"), *Report);
    FPlatformMisc::RequestExit(false);
}

void ASchoolVehiclePawn::RunStudentIntegrationTest()
{
    const bool Startup =
        Student.Ready && bLessonSelectorOpen && !bHasDrivingSession && MenuPage == ESchoolMenuPage::Main;
    MainMenuSelection = static_cast<int32>(ESchoolHomeItem::Progress);
    ActivateMainMenuItem();
    const bool Progress = MenuPage == ESchoolMenuPage::Progress;
    OpenMainMenu();
    MainMenuSelection = static_cast<int32>(ESchoolHomeItem::History);
    ActivateMainMenuItem();
    const bool History = MenuPage == ESchoolMenuPage::History;
    OpenMainMenu();
    MainMenuSelection = static_cast<int32>(ESchoolHomeItem::Settings);
    ActivateMainMenuItem();
    const bool Settings = MenuPage == ESchoolMenuPage::Settings;
    OpenMainMenu();
    RequestLessonStart(12, 1);
    const bool Gate = bLessonSelectorOpen && !MenuNotice.IsEmpty();

    PassedTheory.Add(13, TEXT("qa_signs"));
    PassedTheory.Add(14, TEXT("qa_situations"));
    OpenMainMenu();
    MainMenuSelection = 0;
    ActivateMainMenuItem();
    const bool Catalog = MenuPage == ESchoolMenuPage::Lessons && SelectedLessonZone == 2;
    RequestLessonStart(SelectedLessonZone, SelectedLessonVariant);
    const bool TheoryOpen = Catalog && Theory.bOpen && Theory.Zone == 2 && !Lesson.IsGraded();
    const auto* M = FindSchoolTheory(Theory.Zone);
    if (M && Theory.bOpen)
    {
        for (int32 I = 0; I < M->Pages.Num(); ++I)
            Theory.Confirm();
        for (const auto& Q : M->Questions)
        {
            Theory.Selected = Q.Correct;
            Theory.Confirm();
            Theory.Confirm();
        }
        ConfirmTheory();
    }
    const bool Drive = bHasDrivingSession && !bLessonSelectorOpen && !Theory.bOpen && Lesson.Zone == 2 &&
                       !Lesson.TheoryAttemptId.IsEmpty();
    const FString Id = Lesson.AttemptId;
    OpenMainMenu();
    FSchoolSonyFrame Pad;
    Pad.bConnected = true;
    Pad.PressedFace = 0x40;
    bNativeWasConnected = true;
    if (auto* PC = GetWorld()->GetFirstPlayerController())
        HandleLessonSelector(PC, Pad, 1.f / 60.f);
    const bool Resume = !bLessonSelectorOpen && Lesson.AttemptId == Id;

    const FString Results = StudentStorageRoot() / TEXT("LessonResults");
    auto& Files = IFileManager::Get();
    const FString AbandonedPath = Results / (Id + TEXT(".json"));
    Lesson.Add(TEXT("light"), TEXT("Движение без света"), 5, TEXT("ПДД 19.5"));
    SaveLessonResult();
    const bool Ongoing = Lesson.Penalty == 5 && !Lesson.Saved && !Files.FileExists(*AbandonedPath);
    RestartTrainingAttempt();
    const FString FinishedId = Lesson.AttemptId;
    const bool Restart = !FinishedId.IsEmpty() && FinishedId != Id && Lesson.Penalty == 0;
    RefreshStudent();
    const bool Abandoned = !Files.FileExists(*AbandonedPath) &&
        !Student.History.ContainsByPredicate([&](const FSchoolStudentRecord& R) { return R.Id == Id; });

    Lesson.Add(TEXT("light"), TEXT("Движение без света"), 5, TEXT("ПДД 19.5"));
    Lesson.Phase = ESchoolLessonPhase::Finished;
    const FString FinishedPath = Results / (FinishedId + TEXT(".json"));
    const FString BlockedTemp = FinishedPath + TEXT(".tmp");
    const bool Blocked = Files.MakeDirectory(*BlockedTemp, true);
    SaveLessonResult();
    const bool Waiting = Blocked && !Lesson.Saved && !Files.FileExists(*FinishedPath);
    const bool Unblocked = Blocked && Files.DeleteDirectory(*BlockedTemp, true, false);
    SaveLessonResult();
    RefreshStudent();
    const bool Link = Student.History.ContainsByPredicate(
        [&](const FSchoolStudentRecord& R) {
            return R.Id == FinishedId && R.Kind == ESchoolRecordKind::Training && R.Completed && !R.Legacy &&
                   R.Score == 4 && R.Penalty == 5 && R.Errors.Num() == 1;
        });
    const bool Retry = Waiting && Unblocked && Lesson.Saved && Files.FileExists(*FinishedPath);
    const bool Pass = Startup && Progress && History && Settings && Gate && TheoryOpen && Drive && Resume &&
                      Ongoing && Restart && Abandoned && Retry && Link;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"startup\":%d,\"progress\":%d,\"history\":%d,\"settings\":%d,\"course_gate\":%d,\"theory\":%d,\"driving\":%d,\"resume\":%d,\"ongoing_unsaved\":%d,\"restart\":%d,\"abandoned_unsaved\":%d,\"save_retry\":%d,\"identity_link\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Startup, Progress, History, Settings, Gate, TheoryOpen, Drive,
        Resume, Ongoing, Restart, Abandoned, Retry, Link);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/StudentIntegrationReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_STUDENT_INTEGRATION %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
