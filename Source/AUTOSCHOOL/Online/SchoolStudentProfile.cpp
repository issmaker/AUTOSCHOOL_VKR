// настройки курсанта и результаты которые показываем в меню
#include "Online/SchoolStudentProfile.h"
#include "Vehicle/SchoolVehiclePaints.h"
#include "Training/SchoolTheory.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
// читаю текст из файла и проверяю что из него получилась запись
bool ReadObject(const FString& File, TSharedPtr<FJsonObject>& Object)
{
    FString Json;
    return FFileHelper::LoadFileToString(Json, *File) &&
           FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) && Object.IsValid();
}

// сначала пишу во временный файл чтобы не испортить старую запись при ошибке
bool WriteObject(const FString& File, const TSharedRef<FJsonObject>& Object)
{
    FString Json;
    const auto Writer = TJsonWriterFactory<>::Create(&Json);
    FJsonSerializer::Serialize(Object, Writer);
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    const FString Temp = File + TEXT(".tmp");
    return FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
           IFileManager::Get().Move(*File, *Temp, true, true);
}

// беру только целое число в допустимых границах иначе оставляю запасное значение
int32 Number(const FJsonObject& O, const TCHAR* Key, int32 Default = 0)
{
    double V = 0;
    return O.TryGetNumberField(Key, V) && FMath::IsFinite(V) && V >= MIN_int32 && V <= MAX_int32 &&
                   V == int32(V)
               ? int32(V)
               : Default;
}
}

// выбираю подпись попытки для списка в меню
FString FSchoolStudentRecord::KindName() const
{
    switch (Kind)
    {
    case ESchoolRecordKind::Theory:
        return TEXT("Теория");
    case ESchoolRecordKind::Training:
        return TEXT("Обучение");
    case ESchoolRecordKind::Practice:
        // в коротком ответе сервера может не быть сведений о помощниках
        if (RemoteSummary && Zone >= 7 && Zone <= 9)
            return TEXT("Практика (сервер)");
        return Zone >= 7 && Zone <= 9 ? (SystemsOff ? TEXT("Без систем") : TEXT("С системами"))
                                      : TEXT("Практика");
    case ESchoolRecordKind::Course:
        return CourseUnconfirmed ? TEXT("Зачёт (локально)") : TEXT("Зачёт");
    }
    return FString();
}

// открываю профиль из выбранной папки или создаю его при первом запуске
bool FSchoolStudentProfile::LoadOrCreate(const FString& Root)
{
    // начинаю с обычных настроек на случай если файла ещё нет
    Ready = false;
    Id.Reset();
    Vehicle = FSchoolVehiclePreferences();
    const FString File = Root / TEXT("StudentProfile/Profile.json");
    if (IFileManager::Get().FileExists(*File))
    {
        TSharedPtr<FJsonObject> O;
        FGuid Parsed;
        // без правильного номера нельзя связать профиль с его историей
        if (!ReadObject(File, O) || !O->TryGetStringField(TEXT("student_id"), Id) ||
            !FGuid::ParseExact(Id, EGuidFormats::Digits, Parsed) || !Parsed.IsValid())
        {
            // при битом файле не создаю новый профиль поверх старого
            Id.Reset();
            return false;
        }
        O->TryGetStringField(TEXT("name"), Name);
        O->TryGetStringField(TEXT("created_utc"), CreatedUtc);
        // громкость из файла всё равно держу между нулём и единицей
        double StoredVolume = 0;
        if (O->TryGetNumberField(TEXT("volume"), StoredVolume) && FMath::IsFinite(StoredVolume))
            Volume = float(FMath::Clamp(StoredVolume, 0., 1.));
        const int32 SavedDrive = Number(*O, TEXT("drive"), Vehicle.Drive);
        // передний привод из старой версии мог быть настройкой по умолчанию
        const bool OldDefault = SavedDrive == 0 && Number(*O, TEXT("drive_defaults_version"), 1) < 2;
        if (!OldDefault && SavedDrive >= 0 && SavedDrive <= 2)
            Vehicle.Drive = SavedDrive;
        // если поля в старом файле нет настройка остаётся обычной
        O->TryGetBoolField(TEXT("abs"), Vehicle.ABS);
        O->TryGetBoolField(TEXT("esc"), Vehicle.ESC);
        O->TryGetBoolField(TEXT("tcs"), Vehicle.TCS);
        O->TryGetBoolField(TEXT("steering_assist"), Vehicle.SteeringAssist);
        O->TryGetBoolField(TEXT("rumble"), Vehicle.Rumble);
        O->TryGetBoolField(TEXT("adaptive_triggers"), Vehicle.Triggers);
        const int32 SavedPaint = Number(*O, TEXT("body_paint"), Vehicle.Paint);
        if (SavedPaint >= 0 && SavedPaint < SchoolVehiclePaints::Count)
            Vehicle.Paint = SavedPaint;
    }
    else
    {
        // даю новому профилю свой номер и сразу сохраняю его на диск
        Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        CreatedUtc = FDateTime::UtcNow().ToIso8601();
        Ready = true;
        if (!SavePreferences(Root))
        {
            Ready = false;
            Id.Reset();
            return false;
        }
    }

    Ready = true;
    return true;
}

// сохраняю настройки профиля и машины отдельно от истории
bool FSchoolStudentProfile::SavePreferences(const FString& Root) const
{
    // не пишу файл пока профиль не готов или не получил номер
    if (!Ready || Id.IsEmpty())
        return false;
    const auto O = MakeShared<FJsonObject>();
    O->SetStringField(TEXT("student_id"), Id);
    O->SetStringField(TEXT("name"), Name);
    O->SetStringField(TEXT("scope"), bServerAccount ? TEXT("server") : TEXT("local"));
    O->SetStringField(TEXT("created_utc"), CreatedUtc);
    O->SetNumberField(TEXT("volume"), Volume);
    // по версии настроек потом отличаю сохранённый выбор привода от старого значения
    O->SetNumberField(TEXT("drive_defaults_version"), 2);
    O->SetNumberField(TEXT("drive"), Vehicle.Drive);
    O->SetBoolField(TEXT("abs"), Vehicle.ABS);
    O->SetBoolField(TEXT("esc"), Vehicle.ESC);
    O->SetBoolField(TEXT("tcs"), Vehicle.TCS);
    O->SetBoolField(TEXT("steering_assist"), Vehicle.SteeringAssist);
    O->SetBoolField(TEXT("rumble"), Vehicle.Rumble);
    O->SetBoolField(TEXT("adaptive_triggers"), Vehicle.Triggers);
    O->SetNumberField(TEXT("body_paint"), Vehicle.Paint);
    return WriteObject(Root / TEXT("StudentProfile/Profile.json"), O);
}

// проверяю что попытка принадлежит открытому профилю
bool FSchoolStudentProfile::Accepts(const FString& StudentId) const
{
    // старые попытки без номера владельца читаю только в местном профиле

    return Ready && (StudentId == Id || (!bServerAccount && StudentId.IsEmpty()));
}

// заново собираю список попыток из местных файлов и ответов сервера
void FSchoolStudentProfile::Refresh(const FString& Root)
{
    History.Reset();
    if (!Ready)
        return;

    // папки идут парами а рядом указан тип записи из каждой папки
    const TCHAR* Dirs[] = {TEXT("TheoryResults"), TEXT("ServerTheoryResults"),
                           TEXT("LessonResults"), TEXT("ServerPracticeResults"),
                           TEXT("ServerCourseResults"), TEXT("CourseResults")};
    const int32 Kinds[] = {0,0,1,1,2,2};
    // по номеру попытки не даю показать один и тот же результат два раза
    TSet<FString> Seen;
    for (int32 Folder = 0; Folder < UE_ARRAY_COUNT(Dirs); ++Folder)
    {
        // результаты от сервера нужны только если курсант вошёл в аккаунт
        const bool Remote = Folder==1 || Folder==3 || Folder==4;
        if(Remote && !bServerAccount) continue;
        const int32 I=Kinds[Folder];
        const FString Dir = Root / Dirs[Folder];
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);
        for (const FString& File : Files)
        {
            // битые и чужие записи пропускаю не трогая сами файлы
            TSharedPtr<FJsonObject> O;
            if (!ReadObject(Dir / File, O))
                continue;
            FString Owner;
            O->TryGetStringField(TEXT("student_id"), Owner);
            if (!Accepts(Owner))
                continue;

            // серверную запись показываю только если она уже подтверждена
            bool Confirmed=false;
            if(Remote && (!O->TryGetBoolField(TEXT("server_confirmed"),Confirmed) || !Confirmed))
                continue;
            FSchoolStudentRecord R;
            // отмечаю короткий ответ сервера и записи от старой версии игры
            bool KnownSystems=false;
            R.RemoteSummary = Folder==3 && !O->TryGetBoolField(TEXT("systems_off"),KnownSystems);
            R.CourseUnconfirmed = bServerAccount && I==2 && !Remote;
            R.Legacy = Owner.IsEmpty() || (I == 0 && Number(*O, TEXT("content_version")) < 2);
            R.Zone = Number(*O, TEXT("lesson_id"));
            R.Variant = Number(*O, TEXT("variant"), 1);
            R.Penalty = FMath::Max(0, Number(*O, TEXT("penalty")));
            // не даю неверному времени из файла испортить запись в списке
            double Duration = 0;
            if (O->TryGetNumberField(TEXT("duration_s"), Duration) && FMath::IsFinite(Duration))
                R.Duration = float(FMath::Clamp(Duration, 0.0, 86400.0));
            O->TryGetStringField(TEXT("finished_utc"), R.Date);
            const auto* Module = FindSchoolTheory(R.Zone);
            // для обычной попытки нужно узнать название занятия а у зачёта оно своё
            if (I != 2 && !Module)
                continue;
            R.Title = I == 2 ? TEXT("Комплексный зачёт") : Module->Title;
            if (I == 0)
            {
                // для теории оценка это число правильных ответов
                R.Kind = ESchoolRecordKind::Theory;
                if ((Number(*O, TEXT("content_version")) != 1 && Number(*O, TEXT("content_version")) != 2) ||
                    !O->TryGetStringField(TEXT("theory_attempt_id"), R.Id))
                    continue;
                R.Total = Number(*O, TEXT("total"));
                R.Score = Number(*O, TEXT("correct"), -1);
                if (R.Total != Module->Questions.Num() || R.Score < 0 || R.Score > R.Total)
                    continue;
                R.Completed = true;
                R.Passed = R.Score >= FSchoolTheorySession::PassCount;
                // собираю список вопросов где курсант ответил неправильно
                const TArray<TSharedPtr<FJsonValue>>* Answers = nullptr;
                if (O->TryGetArrayField(TEXT("answers"), Answers) && Answers)
                    for (const auto& Item : *Answers)
                    {
                        if (!Item.IsValid() || Item->Type != EJson::Object)
                            continue;
                        const auto* Answer = Item->AsObject().Get();
                        if (!Answer)
                            continue;
                        // номера вопросов в файле идут с единицы а в списке с нуля
                        const int32 Index = Number(*Answer, TEXT("question_id")) - 1;
                        const int32 Selected = Number(*Answer, TEXT("selected"), -1);
                        bool Correct = Module->Questions.IsValidIndex(Index) && Selected == Module->Questions[Index].Correct;
                        // для входа через сервер беру правильность ответа из сохранённой записи
                        if (bServerAccount && !Answer->TryGetBoolField(TEXT("correct"), Correct))
                            continue;
                        // для старой теории показываю номер вопроса вместо текста новой версии
                        if (Module->Questions.IsValidIndex(Index) && !Correct)
                            R.Errors.Add(
                                R.Legacy ? FString::Printf(TEXT("Вопрос %d (прежняя редакция)"), Index + 1)
                                         : Module->Questions[Index].Text);
                    }
            }
            else
            {
                // по режиму отличаю тренировку от практики а зачёт узнаю по его папке
                FString Mode;
                O->TryGetStringField(TEXT("mode"), Mode);
                O->TryGetBoolField(TEXT("systems_off"), R.SystemsOff);
                O->TryGetStringField(TEXT("assisted_attempt_id"), R.AssistedAttemptId);
                R.Kind = I == 2                     ? ESchoolRecordKind::Course
                         : Mode == TEXT("practice") ? ESchoolRecordKind::Practice
                                                    : ESchoolRecordKind::Training;
                if (!O->TryGetStringField(I == 2 ? TEXT("course_id") : TEXT("attempt_id"), R.Id))
                    continue;
                R.Score = Number(*O, TEXT("grade"));
                if (R.Score < 1 || R.Score > 5)
                    continue;
                // раньше зачёт включал семь заданий а сейчас их десять
                if (I == 2)
                    R.Completed =
                        Number(*O, TEXT("completed_tasks")) == 10 || Number(*O, TEXT("completed_tasks")) == 7;
                else
                    O->TryGetBoolField(TEXT("completed"), R.Completed);
                // зачтена только законченная попытка с оценкой не ниже тройки
                R.Passed = R.Completed && R.Score >= 3;
                // собираю понятные нарушения и дописываю замер если он есть
                const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
                if (O->TryGetArrayField(TEXT("errors"), Errors) && Errors)
                    for (const auto& Item : *Errors)
                    {
                        if (!Item.IsValid() || Item->Type != EJson::Object)
                            continue;
                        const auto E = Item->AsObject();
                        FString Message, Measurement;
                        if (!E.IsValid() || !E->TryGetStringField(TEXT("message"), Message))
                            continue;
                        E->TryGetStringField(TEXT("measurement"), Measurement);
                        R.Errors.Add(Measurement.IsEmpty() ? Message : Message + TEXT(" — ") + Measurement);
                    }
            }
            // привожу номера к одному виду чтобы совпали записи с диска и сервера
            FGuid AttemptGuid, AssistedGuid;
            if(FGuid::Parse(R.Id,AttemptGuid) && AttemptGuid.IsValid())
                R.Id=AttemptGuid.ToString(EGuidFormats::Digits);
            if(FGuid::Parse(R.AssistedAttemptId,AssistedGuid) && AssistedGuid.IsValid())
                R.AssistedAttemptId=AssistedGuid.ToString(EGuidFormats::Digits);
            if (R.Id.IsEmpty() || Seen.Contains(R.Id))
                continue;
            Seen.Add(R.Id);
            // если нет времени окончания беру время самого файла
            if (R.Date.IsEmpty())
                R.Date = IFileManager::Get().GetTimeStamp(*(Dir / File)).ToIso8601();
            History.Add(MoveTemp(R));
        }
    }

    // свежие попытки показываю сверху а при одинаковой дате сравниваю номера
    History.Sort([](const FSchoolStudentRecord& A, const FSchoolStudentRecord& B)
                 { return A.Date == B.Date ? A.Id > B.Id : A.Date > B.Date; });
}

// ищу лучший результат теории для этого занятия
int32 FSchoolStudentProfile::BestTheory(int32 Zone) const
{
    // минус один означает что попыток ещё нет
    int32 Best = -1;
    for (const auto& R : History)
        if (R.Zone == Zone && R.Kind == ESchoolRecordKind::Theory)
            Best = FMath::Max(Best, R.Score);
    return Best;
}

// ищу лучшую оценку за завершённую практику
int32 FSchoolStudentProfile::BestPractice(int32 Zone) const
{
    if (Zone >= 7 && Zone <= 9)
    {
        // в этих упражнениях сравниваем две связанные попытки с помощниками и без
        int32 BestPair = 0;
        for (const auto& Off : History)
        {
            if (Off.Zone != Zone || Off.Kind != ESchoolRecordKind::Practice || !Off.Completed ||
                !Off.SystemsOff || Off.RemoteSummary || Off.AssistedAttemptId.IsEmpty())
                continue;
            // нахожу первую попытку по номеру который записан во второй
            const auto* On = History.FindByPredicate(
                [&](const FSchoolStudentRecord& R)
                {
                    return R.Id == Off.AssistedAttemptId && R.Zone == Zone && R.Completed && !R.SystemsOff && !R.RemoteSummary &&
                           R.Kind == ESchoolRecordKind::Practice;
                });
            // беру меньшую оценку внутри каждой пары и лучшую среди пар
            if (On)
                BestPair = FMath::Max(BestPair, FMath::Min(On->Score, Off.Score));
        }
        return BestPair;
    }
    // в обычном упражнении достаточно самой высокой оценки за законченный заезд
    int32 Best = 0;
    for (const auto& R : History)
        if (R.Zone == Zone && R.Kind == ESchoolRecordKind::Practice && R.Completed)
            Best = FMath::Max(Best, R.Score);
    return Best;
}

// смотрю было ли занятие хотя бы раз доведено до конца в режиме обучения
bool FSchoolStudentProfile::TrainingDone(int32 Zone) const
{
    return History.ContainsByPredicate(
        [Zone](const FSchoolStudentRecord& R)
        { return R.Zone == Zone && R.Kind == ESchoolRecordKind::Training && R.Completed; });
}

// считаю упражнения где лучшая практика сдана хотя бы на тройку
int32 FSchoolStudentProfile::CompletedPracticeCount() const
{
    int32 Count = 0;
    for (const auto& M : GetSchoolTheoryModules())
        Count += BestPractice(M.Zone) >= 3;
    return Count;
}

// выбираю что предложить курсанту следующим
int32 FSchoolStudentProfile::NextZone(const TMap<int32, FString>& PassedTheory) const
{
    // сначала ищу пропущенную тему где есть только теория
    for (int32 Zone : {13, 14})
        if (!PassedTheory.Contains(Zone))
            return Zone;
    // затем ищу упражнение где ещё не сдана теория или практика
    for (const auto& M : GetSchoolTheoryModules())
        if (!IsTheoryOnly(M.Zone) && (!PassedTheory.Contains(M.Zone) || BestPractice(M.Zone) < 3))
            return M.Zone;
    // когда задания сданы предлагаю комплексный зачёт
    return 12;
}
