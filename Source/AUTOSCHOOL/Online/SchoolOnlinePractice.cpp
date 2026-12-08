// ставим законченный заезд в очередь и сохраняем подтверждение сервера

#include "Online/SchoolNetworkSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
// в очередь практики берём только попытку с явной отметкой что она закончена
bool IsCompletedPractice(const FJsonObject& Result)
{
    const auto Completed = Result.TryGetField(TEXT("completed"));
    return Completed.IsValid() && Completed->Type == EJson::Boolean && Completed->AsBool();
}
// перекладываем отклонённую попытку в отдельную папку
// файл с тем же именем там не перезаписываем
bool MoveRejectedPractice(const FString& Root, const FString& File)
{
    auto& Files = IFileManager::Get();
    const FString Dir = Root / TEXT("RejectedPractice");
    Files.MakeDirectory(*Dir, true);
    return Files.Move(*(Dir / FPaths::GetCleanFilename(File)), *File, false, true);
}
}

// подготовка результата практики для сервера
// добавляем к практике данные зачёта или упражнения на безопасность
bool USchoolNetworkSubsystem::BuildPracticeContext(const FJsonObject& Local,TSharedPtr<FJsonObject>& Out)
{
    Out.Reset();
    // у старых попыток нет номера формата поэтому отправляем их без новых полей
    if(!Local.HasField(TEXT("practice_context_version"))) return true;
    int32 Version=0,Zone=0;
    if(!ReadInt(Local,TEXT("practice_context_version"),1,1,Version) ||
       !ReadInt(Local,TEXT("lesson_id"),2,11,Zone)) return false;
    auto C=MakeShared<FJsonObject>();
    C->SetNumberField(TEXT("version"),1);
    FString Course;
    const bool HasCourse=Local.TryGetStringField(TEXT("course_id"),Course) && !Course.IsEmpty();
    // для зачёта сверяем номер шага с заданием которое должно идти на этом месте
    if(HasCourse)
    {
        int32 Step=0;
        static constexpr int32 Zones[]={2,3,10,11,4,5,6,8,9,7};
        if(NormalId(Course).IsEmpty() || !ReadInt(Local,TEXT("course_step"),1,10,Step) ||
           Zones[Step-1]!=Zone) return false;
        C->SetStringField(TEXT("course_id"),NormalId(Course));
        C->SetNumberField(TEXT("course_step"),Step);
    }
    else if(Local.HasField(TEXT("course_step"))) return false;
    // для упражнений на безопасность дополнительно передаём замеры проезда
    if(Zone>=7 && Zone<=9)
    {
        bool Off=false;
        if(!Local.TryGetBoolField(TEXT("systems_off"),Off)) return false;
        C->SetBoolField(TEXT("systems_off"),Off);
        FString Pair;
        Local.TryGetStringField(TEXT("assisted_attempt_id"),Pair);
        // заезд без помощников привязываем к прошлой попытке с помощниками
        // так сервер сравнит два проезда одного упражнения
        if(Off)
        {
            if(HasCourse || NormalId(Pair).IsEmpty()) return false;
            C->SetStringField(TEXT("assisted_attempt_id"),NormalId(Pair));
        }
        else if(!Pair.IsEmpty()) return false;
        // проверяем скорости отклонения и время работы помощников перед отправкой
        auto M=MakeShared<FJsonObject>();
        for(const TCHAR* K:{TEXT("entry_speed_kmh"),TEXT("peak_beta_deg"),TEXT("peak_yaw_rad_s"),
            TEXT("max_deviation_cm"),TEXT("peak_steering_input"),TEXT("esc_seconds"),TEXT("abs_seconds"),
            TEXT("tcs_seconds"),TEXT("wet_seconds"),TEXT("impulse_ns"),TEXT("recovery_seconds"),TEXT("lap_degrees")})
        {
            double V=0;
            if(!Local.TryGetNumberField(K,V) || !FMath::IsFinite(V) || V<0) return false;
            M->SetNumberField(K,V);
        }
        // отдельно записываем события которые либо случились во время проезда либо нет
        for(const TCHAR* K:{TEXT("rear_impulse_applied"),TEXT("recovered"),TEXT("gate_passed")})
        {
            bool V=false;
            if(!Local.TryGetBoolField(K,V)) return false;
            M->SetBoolField(K,V);
        }
        C->SetObjectField(TEXT("metrics"),M);
    }
    // у обычной практики дополнительные данные нужны только для шага зачёта
    else if(!HasCourse) return false;
    Out=C;
    return true;
}

// кладём итог законченного заезда в очередь на диске
bool USchoolNetworkSubsystem::QueuePractice(const TSharedRef<FJsonObject>& Local)
{
    if (!HasAccount() || !IsCompletedPractice(*Local)) return false;
    // номер попытки нужен для повтора а номер ученика защищает от отправки чужого результата
    FString Id, Mode, Owner;
    if (!Local->TryGetStringField(TEXT("attempt_id"), Id) || NormalId(Id).IsEmpty() ||
        !Local->TryGetStringField(TEXT("student_id"), Owner) || NormalId(Owner) != AccountId ||
        !Local->TryGetStringField(TEXT("mode"), Mode)) return false;
    // в запрос берём только поля которые нужны серверу
    auto B = MakeShared<FJsonObject>();
    B->SetStringField(TEXT("attempt_id"), Id); B->SetStringField(TEXT("mode"), Mode);
    for (const TCHAR* K : {TEXT("lesson_id"),TEXT("variant"),TEXT("grade"),TEXT("penalty"),TEXT("duration_s")})
    {
        double V = 0;
        if (!Local->TryGetNumberField(K,V) || !FMath::IsFinite(V)) return false;
        B->SetNumberField(K,V);
    }
    // эту отметку ставим только после проверки что заезд действительно закончился
    B->SetBoolField(TEXT("completed"), true);
    // к результату добавляем короткие записи об ошибках и времени каждой ошибки
    TArray<TSharedPtr<FJsonValue>> Clean;
    const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
    if (!Local->TryGetArrayField(TEXT("errors"),Errors) || !Errors) return false;
    for (const auto& V : *Errors)
    {
        auto O = V->AsObject(); auto E = MakeShared<FJsonObject>();
        if (!O.IsValid()) return false;
        // название и описание ошибки передаём как текст а баллы и время как число
        for (const TCHAR* K : {TEXT("code"),TEXT("message")})
        {
            FString S; if (!O->TryGetStringField(K,S)) return false; E->SetStringField(K,S);
        }
        for (const TCHAR* K : {TEXT("points"),TEXT("time_s")})
        {
            double N=0; if (!O->TryGetNumberField(K,N) || !FMath::IsFinite(N)) return false;
            E->SetNumberField(K,N);
        }
        Clean.Add(MakeShared<FJsonValueObject>(E));
    }
    B->SetArrayField(TEXT("errors"),Clean);
    // для некоторых упражнений прикладываем дополнительные данные для проверки
    TSharedPtr<FJsonObject> Context;
    if(!BuildPracticeContext(*Local,Context))
    {
        Notice=TEXT("Не удалось проверить данные учебной попытки.");
        return false;
    }
    if(Context.IsValid()) B->SetObjectField(TEXT("context"),Context);
    // если уже есть подтверждение сервера повторно ставить попытку в очередь не нужно
    const FString Key=NormalId(Id);
    TSharedPtr<FJsonObject> Confirmed;
    if(ReadReceipt(TEXT("ServerPracticeResults"),Id,Confirmed)) return true;
    // если попытка уже ждёт отправки проверяем что файл совпадает с новым результатом
    const FString Path = StorageRoot()/TEXT("PendingPractice")/(Key+TEXT(".json"));
    const FString Content = Json(B);
    FString Old;
    if (IFileManager::Get().FileExists(*Path))
        return FFileHelper::LoadFileToString(Old,*Path) && Old == Content;
    const bool Ok = WriteAtomic(Path,Content);
    UpdatePendingCount();
    if (!Ok) Notice = TEXT("Не удалось записать очередь результатов на диск.");
    return Ok;
}

// отправляем одну попытку практики за раз
void USchoolNetworkSubsystem::PumpPractice(double Now)
{
    // практику отправляем по одной попытке и ждём назначенного времени
    if (bSending || Now < NextSend) return;
    NextSend = Now + 2;
    TArray<FString> Files;
    const FString Root = StorageRoot();
    const FString Dir = Root / TEXT("PendingPractice");
    IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
    if (Files.IsEmpty()) return;
    Files.Sort();
    FString File,Id;
    TSharedPtr<FJsonObject> B;
    bool Valid=false;
    bool bArchivedIncomplete = false;
    // ищем готовую к отправке попытку среди файлов практики
    for(const FString& Candidate:Files)
    {
        const FString Key=FPaths::GetBaseFilename(Candidate);
        // если пауза для этого файла ещё не кончилась смотрим следующий
        if(const double* Until=DeferredPractice.Find(Key); Until && Now<*Until) continue;
        TSharedPtr<FJsonObject> CandidateBody;
        FString PayloadId;
        // у файла должен быть читаемый итог с тем же номером что и в имени
        const bool Good=!NormalId(Key).IsEmpty() && ReadObjectFile(Dir/Candidate,CandidateBody) &&
            CandidateBody->TryGetStringField(TEXT("attempt_id"),PayloadId) && NormalId(PayloadId)==Key;
        // старые незаконченные заезды не отправляем
        // если получится переносим их в папку отклонённых
        if (Good && !IsCompletedPractice(*CandidateBody))
        {
            if (MoveRejectedPractice(Root, Dir / Candidate))
                bArchivedIncomplete = true;
            continue;
        }
        // если сервер ещё не подтвердил поддержку новых полей ждём и смотрим дальше
        if(Good && CandidateBody->HasField(TEXT("context")) && !ExtendedReady()) continue;
        File=Dir/Candidate; Id=Key; B=CandidateBody; Valid=Good;
        break;
    }
    if (bArchivedIncomplete) UpdatePendingCount();
    if(File.IsEmpty()) return;
    // для окончательно отклонённой попытки сохраняем файл отдельно
    // если запись не удалось перенести даём диску паузу перед повтором
    auto Reject = [this,Root,File]()
    {
        if (!MoveRejectedPractice(Root,File)) NextSend=FPlatformTime::Seconds()+30;
        UpdatePendingCount();
        Notice=TEXT("Один результат отклонён. Локальная копия сохранена.");
    };
    if (!Valid) { Reject(); return; }
    // пока запрос в пути новый файл практики не отправляем
    bSending = true;
    Request(TEXT("POST"),TEXT("/student/results"),B,true,
        [this,File,Id,Reject,B](int32 Code,TSharedPtr<FJsonObject> O)
        {
            bSending=false;
            FString Status, Returned;
            // проверяем сообщение о сохранении и сверяем номер принятой попытки с отправленной
            if (Code==200 && O.IsValid() && O->TryGetStringField(TEXT("status"),Status) &&
                Status==TEXT("saved") && O->TryGetStringField(TEXT("attempt_id"),Returned) && NormalId(Returned)==Id)
            {
                // сначала сохраняем своё подтверждение на диске
                // без него попытка остаётся в очереди даже если сервер принял её
                if(!StorePracticeReceipt(B,false))
                {
                    Notice=TEXT("Не удалось сохранить подтверждение практики. Повторим отправку.");
                    NextSend=FPlatformTime::Seconds()+5;
                    return;
                }
                // только теперь можно удалить файл из очереди и обновить историю
                if (!IFileManager::Get().Delete(*File,false,true))
                    Notice=TEXT("Сервер сохранил результат, но очередь не удалось очистить.");
                else Notice=TEXT("Результаты синхронизированы");
                UpdatePendingCount();
                NextHistory=FPlatformTime::Seconds();
                DeferredPractice.Remove(Id);
                Retry=0; NextSend=FPlatformTime::Seconds()+1; return;
            }
            // ответ 425 означает что сервер пока ждёт другую связанную попытку
            // текущий файл откладываем а другие можем отправлять
            if(Code==425)
            {
                DeferredPractice.Add(Id,FPlatformTime::Seconds()+10);
                NextSend=FPlatformTime::Seconds()+1;
                Notice=TEXT("Ожидаем связанную попытку. Остальные результаты отправляются.");
                return;
            }
            // при постоянном отказе переносим файл в папку отклонённых
            if (Code==400 || Code==403 || Code==409 || Code==422)
            { Reject(); DeferredPractice.Remove(Id); Retry=0; return; }
            // если связь сорвалась или нет подтверждения оставляем файл
            // с каждым повтором пауза становится длиннее
            Retry=FMath::Min(5,Retry+1);
            NextSend=FPlatformTime::Seconds()+FMath::Min(60,1<<Retry);
            if (!bExpired) Notice=TEXT("Нет подтверждения сервера. Результат в очереди.");
        });
}

// сохраняем подтверждённую практику после отправки или при чтении истории
bool USchoolNetworkSubsystem::StorePracticeReceipt(const TSharedPtr<FJsonObject>& O,bool bFromServerHistory)
{
    if(!HasAccount() || !O.IsValid()) return false;
    FString Id,Owner,Mode,Date;
    int32 Zone=0,Variant=0,Grade=0,Penalty=0;
    double Duration=0;
    bool Completed=false;
    const TArray<TSharedPtr<FJsonValue>>* Errors=nullptr;
    // проверяем режим оценку штраф время и список ошибок перед записью
    if(!O->TryGetStringField(TEXT("attempt_id"),Id) || NormalId(Id).IsEmpty() ||
       !O->TryGetStringField(TEXT("mode"),Mode) || (Mode!=TEXT("training") && Mode!=TEXT("practice")) ||
       !ReadInt(*O,TEXT("lesson_id"),2,11,Zone) || !ReadInt(*O,TEXT("variant"),0,10000,Variant) ||
       !ReadInt(*O,TEXT("grade"),1,5,Grade) || !ReadInt(*O,TEXT("penalty"),0,100000,Penalty) ||
       !O->TryGetNumberField(TEXT("duration_s"),Duration) || !FMath::IsFinite(Duration) || Duration<0 || Duration>86400 ||
       !O->TryGetBoolField(TEXT("completed"),Completed) ||
       !O->TryGetArrayField(TEXT("errors"),Errors) || !Errors || Errors->Num()>200)
        return false;
    // в полученной истории сверяем владельца и берём дату с сервера
    if(bFromServerHistory &&
       (!O->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
        !O->TryGetStringField(TEXT("received_at"),Date) || Date.IsEmpty()))
        return false;
    // для каждой ошибки проверяем код описание баллы и время
    for(const auto& V:*Errors)
    {
        if(!V.IsValid() || V->Type!=EJson::Object) return false;
        auto E=V->AsObject();
        FString Code,Message;
        int32 Points=0;
        double Time=0;
        if(!E.IsValid() || !E->TryGetStringField(TEXT("code"),Code) || Code.IsEmpty() || Code.Len()>80 ||
           !E->TryGetStringField(TEXT("message"),Message) || Message.Len()>500 ||
           !ReadInt(*E,TEXT("points"),0,10000,Points) ||
           !E->TryGetNumberField(TEXT("time_s"),Time) || !FMath::IsFinite(Time) || Time<0 || Time>86400)
            return false;
    }
    // если это повторное подтверждение берём уже сохранённое время попытки
    TSharedPtr<FJsonObject> Existing;
    if(Date.IsEmpty() && ReadReceipt(TEXT("ServerPracticeResults"),Id,Existing))
        Existing->TryGetStringField(TEXT("finished_utc"),Date);
    if(Date.IsEmpty()) Date=FDateTime::UtcNow().ToIso8601();
    // для истории помечаем итог как подтверждённый и сохраняем список нарушений
    auto R=MakeShared<FJsonObject>();
    R->SetBoolField(TEXT("server_confirmed"),true);
    R->SetStringField(TEXT("student_id"),AccountId);
    R->SetStringField(TEXT("profile_scope"),TEXT("server"));
    R->SetStringField(TEXT("attempt_id"),NormalId(Id));
    R->SetStringField(TEXT("mode"),Mode);
    R->SetNumberField(TEXT("lesson_id"),Zone);
    R->SetNumberField(TEXT("variant"),Variant);
    R->SetNumberField(TEXT("grade"),Grade);
    R->SetNumberField(TEXT("penalty"),Penalty);
    R->SetNumberField(TEXT("duration_s"),Duration);
    R->SetBoolField(TEXT("completed"),Completed);
    R->SetStringField(TEXT("finished_utc"),Date);
    R->SetArrayField(TEXT("errors"),*Errors);
    // поле с подробностями в истории и в отправленном результате называется по разному
    // в нашей истории оставляем один вид записи
    const TSharedPtr<FJsonObject>* Context=nullptr;
    if(O->TryGetObjectField(bFromServerHistory?TEXT("practice_context"):TEXT("context"),Context) &&
       Context && Context->IsValid())
    {
        R->SetObjectField(TEXT("practice_context"),*Context);
        bool Off=false;
        // выносим отметку и номер прошлого проезда чтобы оба результата можно было связать
        if((*Context)->TryGetBoolField(TEXT("systems_off"),Off))
        {
            R->SetBoolField(TEXT("systems_off"),Off);
            FString Pair;
            if((*Context)->TryGetStringField(TEXT("assisted_attempt_id"),Pair))
                R->SetStringField(TEXT("assisted_attempt_id"),NormalId(Pair));
        }
        FString Course;
        if((*Context)->TryGetStringField(TEXT("course_id"),Course))
            R->SetStringField(TEXT("course_id"),NormalId(Course));
    }
    // если сервер указал версию правил оценки сохраняем и её
    int32 Grading=0;
    if(ReadInt(*O,TEXT("grading_version"),0,32767,Grading))
        R->SetNumberField(TEXT("grading_version"),Grading);
    return StoreReceipt(TEXT("ServerPracticeResults"),Id,R);
}

// восстановление очереди и истории
// восстанавливаем очередь из итогов которые игра успела сохранить до сбоя
bool USchoolNetworkSubsystem::RecoverPracticeQueue()
{
    if(!HasAccount()) return false;
    bool Good=true;
    const FString Root=StorageRoot(),Dir=Root/TEXT("LessonResults");
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
    // берём только законченные попытки этого ученика из режима с сервером
    for(const FString& File:Files)
    {
        TSharedPtr<FJsonObject> R,Confirmed;
        FString Id,Owner,Scope;
        if(!ReadObjectFile(Dir/File,R) || !IsCompletedPractice(*R) ||
           !R->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
           !R->TryGetStringField(TEXT("profile_scope"),Scope) || Scope!=TEXT("server") ||
           !R->TryGetStringField(TEXT("attempt_id"),Id))
            continue;
        // не добавляем то что уже подтверждено уже ждёт отправки или было отклонено
        const FString Key=NormalId(Id);
        if(Key.IsEmpty() || ReadReceipt(TEXT("ServerPracticeResults"),Id,Confirmed) ||
           IFileManager::Get().FileExists(*(Root/TEXT("PendingPractice")/(Key+TEXT(".json")))) ||
           IFileManager::Get().FileExists(*(Root/TEXT("RejectedPractice")/(Key+TEXT(".json")))))
            continue;
        // если один файл не получилось поставить в очередь пробуем остальные
        if(!QueuePractice(R.ToSharedRef()))
        {
            Good=false;
            Notice=TEXT("Один локальный результат не удалось восстановить в очереди.");
        }
    }
    UpdatePendingCount();
    return Good;
}
