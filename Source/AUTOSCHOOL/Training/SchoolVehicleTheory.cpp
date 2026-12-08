// связь теоретического урока с выбором задания и сохранением результата
// ввод и физика автомобиля остаются прежними

#include "Vehicle/SchoolVehiclePawn.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"

namespace
{
constexpr int32 TheoryVersion = 2;

}

// загружаем местную историю, после входа проверяем доступ к урокам на сервере
void ASchoolVehiclePawn::LoadTheoryProgress()
{
    PassedTheory.Reset();
    if (OnlineMode())
    {
        if (const auto* N = Network(); N && N->AccessReady())
            for (int32 Zone : N->Passed())
                PassedTheory.Add(Zone, FString());
        return;
    }
    const FString Dir = StudentStorageRoot() / TEXT("TheoryResults");
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);

    TMap<int32, FString> Latest;
    for (const FString& File : Files)
    {
        FString Json;
        if (!FFileHelper::LoadFileToString(Json, *(Dir / File)))
            continue;

        TSharedPtr<FJsonObject> R;
        const auto Reader = TJsonReaderFactory<>::Create(Json);
        if (!FJsonSerializer::Deserialize(Reader, R) || !R.IsValid())
            continue;

        FString RecordStudentId;
        R->TryGetStringField(TEXT("student_id"), RecordStudentId);
        if (!Student.Accepts(RecordStudentId))
            continue;

        double Version = 0, ZoneNumber = 0, Correct = 0, Total = 0;
        bool Passed = false;
        FString Id, Date;
        if (!R->TryGetNumberField(TEXT("content_version"), Version) || Version != TheoryVersion ||
            !R->TryGetNumberField(TEXT("lesson_id"), ZoneNumber) ||
            !R->TryGetNumberField(TEXT("correct"), Correct) || !R->TryGetNumberField(TEXT("total"), Total) ||
            !R->TryGetBoolField(TEXT("passed"), Passed) || !Passed ||
            !R->TryGetStringField(TEXT("theory_attempt_id"), Id) || Id.IsEmpty() ||
            !R->TryGetStringField(TEXT("finished_utc"), Date))
            continue;

        const int32 Zone = int32(ZoneNumber);
        const auto* Module = FindSchoolTheory(Zone);
        if (!Module || ZoneNumber != Zone || Total != Module->Questions.Num() ||
            Correct < FSchoolTheorySession::PassCount || Correct > Total || Correct != int32(Correct))
            continue;

        if (!Latest.Contains(Zone) || Date > Latest[Zone])
        {
            Latest.Add(Zone, Date);
            PassedTheory.Add(Zone, Id);
        }
    }
}

bool ASchoolVehiclePawn::SaveTheoryResult()
{
#if UE_BUILD_SHIPPING
    if(!Theory.bServerMode || !Student.bServerAccount) return false;
#endif
    if (Theory.bSaved)
        return true;
    if (!Student.Ready)
        return false;
    const auto* Module = FindSchoolTheory(Theory.Zone);
    if (!Module || Theory.Screen != ESchoolTheoryScreen::Result ||
        Theory.Answers.Num() != Module->Questions.Num())
        return false;

    if (Theory.bServerMode && Theory.ServerScore < 0)
        return SubmitOnlineTheory();

    const auto R = MakeShared<FJsonObject>();
    R->SetNumberField(TEXT("content_version"), TheoryVersion);
    R->SetStringField(TEXT("theory_attempt_id"), Theory.AttemptId);
    R->SetStringField(TEXT("student_id"), Student.Id);
    R->SetStringField(TEXT("profile_scope"), Theory.bServerMode ? TEXT("server") : TEXT("local"));
    R->SetNumberField(TEXT("lesson_id"), Theory.Zone);
    R->SetStringField(TEXT("lesson"), Module->Title);
    R->SetNumberField(TEXT("variant"), Theory.Variant);
    R->SetStringField(TEXT("finished_utc"), FDateTime::UtcNow().ToIso8601());
    R->SetNumberField(TEXT("correct"), Theory.CorrectCount());
    R->SetNumberField(TEXT("total"), Module->Questions.Num());
    R->SetBoolField(TEXT("passed"), Theory.Passed());

    // сохраняем выбранный ответ и правильность отдельно для каждого вопроса
    TArray<TSharedPtr<FJsonValue>> Items;
    for (int32 I = 0; I < Theory.Answers.Num(); ++I)
    {
        const auto A = MakeShared<FJsonObject>();
        A->SetNumberField(TEXT("question_id"), I + 1);
        A->SetNumberField(TEXT("selected"), Theory.Answers[I]);
        A->SetBoolField(TEXT("correct"), Theory.IsCorrect(I));
        Items.Add(MakeShared<FJsonValueObject>(A));
    }
    R->SetArrayField(TEXT("answers"), Items);

    FString Json;
    const auto Writer = TJsonWriterFactory<>::Create(&Json);
    FJsonSerializer::Serialize(R, Writer);
    const FString Dir = StudentStorageRoot() / TEXT("TheoryResults");
    IFileManager::Get().MakeDirectory(*Dir, true);
    const FString Path = Dir / (Theory.AttemptId + TEXT(".json"));
    const FString Temporary = Path + TEXT(".tmp");
    // сначала пишем временный файл, затем заменяем конечный, чтобы не оставить
    // незаконченный JSON при выключении игры во время записи
    Theory.bSaved =
        FFileHelper::SaveStringToFile(Json, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
        IFileManager::Get().Move(*Path, *Temporary, true, true);

    if (Theory.bSaved)
    {
        if (Theory.Passed() && !Theory.bServerMode)
            PassedTheory.Add(Theory.Zone, Theory.AttemptId);
        RefreshStudent();
    }
    return Theory.bSaved;
}

bool ASchoolVehiclePawn::RequestLessonStart(int32 Zone, int32 Variant)
{
    if (!CourseRules)
        return false;

    MenuNotice.Reset();
    if (OnlineMode())
    {
        const auto* N = Network();
        if (!N || !N->AccessReady() || !Student.bServerAccount)
        {
            MenuNotice = TEXT("Нет связи с сервером или требуется вход.");
            bLessonSelectorOpen = true;
            return false;
        }
        if (Zone==12 && !N->ExtendedReady())
        {
            MenuNotice=TEXT("Для зачёта необходимо обновление сервера (этап 33).");
            bLessonSelectorOpen=true;
            return false;
        }
        if (Zone == 12 && !N->Allows(12))
        {
            MenuNotice = TEXT("Для зачёта нужно сдать все 12 тем.");
            bLessonSelectorOpen = true;
            return false;
        }
        if (FindSchoolTheory(Zone))
            return OpenOnlineTopic(Zone, Variant);
    }
    if ((Zone == 12 || FindSchoolTheory(Zone)) && !Student.Ready)
    {
        MenuNotice = TEXT("Не удалось открыть локальный профиль. Проверь сохранения.");
        bLessonSelectorOpen = true;
        return false;
    }
    if (Zone == 12)
    {
        for (const auto& Module : GetSchoolTheoryModules())
        {
            if (!PassedTheory.Contains(Module.Zone))
            {
                MenuNotice = TEXT("Сначала пройди теорию: ") + Module.Title;
                bLessonSelectorOpen = true;
                return false;
            }
        }
        return BeginFullCourse();
    }

    if (FindSchoolTheory(Zone))
    {
        if (Variant < 1 || Variant > CourseRules->LessonVariantCount(Zone) || !Theory.Open(Zone, Variant))
            return false;

        bLessonSelectorOpen = false;
        SelectedLessonZone = Zone;
        SelectedLessonVariant = Variant;
        return true;
    }

    SaveLessonResult();
    if (Lesson.IsFinished() && !Lesson.Saved)
    {
        MenuNotice=TEXT("Не удалось сохранить текущую попытку.");
        return false;
    }
    bFullCourse = false;
    bFullCourseFinished = false;
    return SelectTrainingZone(Zone, Variant);
}

void ASchoolVehiclePawn::ConfirmTheory()
{
    if (Theory.Screen != ESchoolTheoryScreen::Result)
    {
        Theory.Confirm();
        if (Theory.Screen == ESchoolTheoryScreen::Result)
            SaveTheoryResult();
        return;
    }

    // не допускаем к практике, если результат не удалось сохранить
    if (!SaveTheoryResult())
        return;

    const int32 Zone = Theory.Zone;
    const int32 Variant = Theory.Variant;
    if (!Theory.Passed())
    {
        if (Theory.bServerMode)
        {
            Theory.bOpen = false;
            bLessonSelectorOpen = true;
            OpenOnlineTopic(Zone, Variant);
            return;
        }
        Theory.Open(Zone, Variant);
        return;
    }

    if (IsTheoryOnly(Zone))
    {
        Theory.bOpen = false;
        OpenMainMenu();
        return;
    }

    if (Theory.OpenDriverAssistBriefing())
        return;

    SaveLessonResult();
    if (Lesson.IsFinished() && !Lesson.Saved)
    {
        Theory.ServerNotice=TEXT("Не удалось сохранить предыдущую попытку.");
        return;
    }
    bFullCourse = false;
    bFullCourseFinished = false;
    if (SelectTrainingZone(Zone, Variant))
        Theory.bOpen = false;
    else if (Theory.bDriverAssistBriefing)
        Theory.ServerNotice = MenuNotice.IsEmpty() ? TEXT("Стартовая площадка недоступна.") : MenuNotice;
    else if (Theory.bServerMode && !MenuNotice.IsEmpty())
        Theory.ServerNotice = MenuNotice;
}
