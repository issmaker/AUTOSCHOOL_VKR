// отправляем общий итог зачёта после подтверждения всех упражнений

#include "Online/SchoolNetworkSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// результаты комплексного зачёта
// читаем десять разных номеров попыток в порядке прохождения зачёта
bool USchoolNetworkSubsystem::ReadCourseIds(const FJsonObject& Row,TArray<FString>& Ids)
{
    Ids.Reset();
    const TArray<TSharedPtr<FJsonValue>>* Items=nullptr;
    if(!Row.TryGetArrayField(TEXT("attempt_ids"),Items) || !Items || Items->Num()!=10) return false;
    TSet<FString> Seen;
    for(const auto& V:*Items)
    {
        if(!V.IsValid() || V->Type!=EJson::String) return false;
        const FString Id=NormalId(V->AsString());
        if(Id.IsEmpty() || Seen.Contains(Id)) return false;
        Seen.Add(Id); Ids.Add(Id);
    }
    return true;
}

// готовим данные зачёта для отправки
// серверу нужны его номер и список попыток по порядку
bool USchoolNetworkSubsystem::BuildCoursePayload(const FJsonObject& Local,TSharedPtr<FJsonObject>& Out)
{
    Out.Reset();
    FString Id;
    int32 Version=0,Count=0;
    TArray<FString> Ids;
    // итог отправляется только когда указаны все десять выполненных заданий
    if(!ReadInt(Local,TEXT("course_context_version"),1,1,Version) ||
       !ReadInt(Local,TEXT("completed_tasks"),10,10,Count) ||
       !Local.TryGetStringField(TEXT("course_id"),Id) || NormalId(Id).IsEmpty() ||
       !ReadCourseIds(Local,Ids)) return false;
    Out=MakeShared<FJsonObject>();
    Out->SetStringField(TEXT("course_id"),NormalId(Id));
    TArray<TSharedPtr<FJsonValue>> Values;
    for(const FString& A:Ids) Values.Add(MakeShared<FJsonValueString>(A));
    Out->SetArrayField(TEXT("attempt_ids"),Values);
    return true;
}

// проверяем владельца зачёта и кладём готовые данные в очередь на диске
bool USchoolNetworkSubsystem::QueueCourse(const TSharedRef<FJsonObject>& Local)
{
    FString Id,Owner;
    TSharedPtr<FJsonObject> B,Receipt;
    if(!HasAccount() || !Local->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
       !Local->TryGetStringField(TEXT("course_id"),Id) || !BuildCoursePayload(*Local,B)) return false;
    const FString Key=NormalId(Id);
    // если сервер уже подтвердил зачёт проверяем что список его попыток не поменялся
    if(ReadReceipt(TEXT("ServerCourseResults"),Id,Receipt))
    {
        TArray<FString> A,D;
        return ReadCourseIds(*Receipt,A) && ReadCourseIds(*B,D) && A==D;
    }
    // если запись уже в очереди оставляем тот же список вместо перезаписи
    const FString File=StorageRoot()/TEXT("PendingCourses")/(Key+TEXT(".json"));
    const FString Body=Json(B);
    FString Old;
    if(IFileManager::Get().FileExists(*File))
        return FFileHelper::LoadFileToString(Old,*File) && Old==Body;
    const bool Ok=WriteAtomic(File,Body);
    UpdatePendingCount();
    if(!Ok) Notice=TEXT("Не удалось записать зачёт в очередь.");
    return Ok;
}

// проверяем ответ сервера по зачёту и сохраняем подтверждённый итог
bool USchoolNetworkSubsystem::StoreCourseReceipt(const TSharedPtr<FJsonObject>& Row,
                                                  const TSharedPtr<FJsonObject>& Submitted)
{
    if(!HasAccount() || !Row.IsValid()) return false;
    FString Id,Owner,Date;
    int32 Grade=0,Penalty=0,Count=0;
    TArray<FString> Ids;
    // в подтверждении должны быть ученик оценка штраф дата и все десять заданий
    if(!Row->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
       !Row->TryGetStringField(TEXT("course_id"),Id) || NormalId(Id).IsEmpty() ||
       !ReadInt(*Row,TEXT("grade"),2,5,Grade) || !ReadInt(*Row,TEXT("penalty"),0,1000000,Penalty) ||
       !ReadInt(*Row,TEXT("completed_tasks"),10,10,Count) ||
       !Row->TryGetStringField(TEXT("received_at"),Date) || Date.IsEmpty() ||
       !ReadCourseIds(*Row,Ids)) return false;
    // после отправки дополнительно сверяем ответ с номером зачёта и попытками которые послали
    if(Submitted.IsValid())
    {
        FString Expected,Status;
        TArray<FString> ExpectedIds;
        if(!Submitted->TryGetStringField(TEXT("course_id"),Expected) || NormalId(Expected)!=NormalId(Id) ||
           !ReadCourseIds(*Submitted,ExpectedIds) || ExpectedIds!=Ids ||
           !Row->TryGetStringField(TEXT("status"),Status) || Status!=TEXT("saved")) return false;
    }
    // переводим ответ в вид который читает локальная история
    auto R=MakeShared<FJsonObject>();
    R->SetBoolField(TEXT("server_confirmed"),true);
    R->SetStringField(TEXT("student_id"),AccountId);
    R->SetStringField(TEXT("profile_scope"),TEXT("server"));
    R->SetStringField(TEXT("attempt_id"),NormalId(Id));
    R->SetStringField(TEXT("course_id"),NormalId(Id));
    R->SetStringField(TEXT("finished_utc"),Date);
    R->SetNumberField(TEXT("grade"),Grade);
    R->SetNumberField(TEXT("penalty"),Penalty);
    R->SetNumberField(TEXT("completed_tasks"),Count);
    TArray<TSharedPtr<FJsonValue>> Values;
    for(const FString& A:Ids) Values.Add(MakeShared<FJsonValueString>(A));
    R->SetArrayField(TEXT("attempt_ids"),Values);
    // после записи на диск обновляем оценку которую показывает меню
    if(!StoreReceipt(TEXT("ServerCourseResults"),Id,R)) return false;
    ConfirmedCourses.Add(NormalId(Id));
    CourseScores.Add(NormalId(Id),FIntPoint(Grade,Penalty));
    return true;
}

// скачиваем историю зачётов и узнаём поддерживает ли сервер эту часть игры
void USchoolNetworkSubsystem::RefreshCourseHistory()
{
    if(!SignedIn() || bCourseHistoryBusy) return;
    bCourseHistoryBusy=true;
    NextCourseHistory=FPlatformTime::Seconds()+15;
    Request(TEXT("GET"),TEXT("/student/course/results"),nullptr,true,
        [this](int32 Code,TSharedPtr<FJsonObject> O)
        {
            bCourseHistoryBusy=false;
            // ответ 404 пока считаем признаком что зачёты на сервере недоступны
            if(Code==404)
            {
                bExtendedReady=false;
                NextCourseHistory=FPlatformTime::Seconds()+20;
                return;
            }
            const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
            bool Good=Code==200 && O.IsValid() && O->TryGetArrayField(TEXT("_items"),Rows) && Rows;
            if(Good)
            {
                bExtendedReady=true;
                for(const auto& V:*Rows)
                    if(!V.IsValid() || V->Type!=EJson::Object || !StoreCourseReceipt(V->AsObject(),nullptr))
                        Good=false;
                // когда история проверена восстанавливаем очередь только один раз за вход
                if(Good && !bCourseRecoveryDone)
                {
                    bCourseRecoveryDone=RecoverCourseQueue();
                }
            }
            NextCourseHistory=FPlatformTime::Seconds()+(Good?45:10);
        });
}

// по очереди отправляем готовые зачёты и не мешаем отправке их упражнений
void USchoolNetworkSubsystem::PumpCourses(double Now)
{
    // ждём пока сервер подтвердит поддержку зачётов и не шлём два зачёта одновременно
    if(!ExtendedReady() || bCourseSending || Now<NextCourseSend) return;
    NextCourseSend=Now+3;
    const FString Root=StorageRoot(),Dir=Root/TEXT("PendingCourses");
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
    Files.Sort();
    FString File,Id;
    TSharedPtr<FJsonObject> B;
    bool Valid=false;
    // берём первый файл который уже можно послать и сверяем его номер и список упражнений
    for(const FString& Candidate:Files)
    {
        const FString Key=FPaths::GetBaseFilename(Candidate);
        if(const double* Until=DeferredCourses.Find(Key); Until && Now<*Until) continue;
        FString PayloadId;
        TArray<FString> Ids;
        TSharedPtr<FJsonObject> C;
        const bool Good=!NormalId(Key).IsEmpty() && ReadObjectFile(Dir/Candidate,C) &&
            C->TryGetStringField(TEXT("course_id"),PayloadId) && NormalId(PayloadId)==Key &&
            ReadCourseIds(*C,Ids);
        // если хоть одно упражнение этого зачёта ещё в очереди пока не отправляем итог
        if(Good && Ids.ContainsByPredicate([&](const FString& A){
            return IFileManager::Get().FileExists(*(Root/TEXT("PendingPractice")/(A+TEXT(".json"))));
        })) continue;
        File=Dir/Candidate; Id=Key; B=C; Valid=Good;
        break;
    }
    if(File.IsEmpty()) return;
    // если зачёт отклонён оставляем копию файла отдельно
    // при ошибке переноса откладываем его чтобы очередь могла идти дальше
    auto Reject=[this,File,Id]()
    {
        const FString Target=StorageRoot()/TEXT("RejectedCourses")/FPaths::GetCleanFilename(File);
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target),true);
        if(!IFileManager::Get().Move(*Target,*File,false,true))
            DeferredCourses.Add(Id,FPlatformTime::Seconds()+30);
        UpdatePendingCount();
        Notice=TEXT("Зачёт отклонён. Локальная копия сохранена.");
    };
    if(!Valid) { Reject(); return; }
    bCourseSending=true;
    Request(TEXT("POST"),TEXT("/student/course/results"),B,true,
        [this,File,Id,B,Reject](int32 Code,TSharedPtr<FJsonObject> O)
        {
            bCourseSending=false;
            // сначала проверяем и сохраняем подтверждение зачёта и только потом убираем его из очереди
            if(Code==200 && StoreCourseReceipt(O,B))
            {
                IFileManager::Get().Delete(*File,false,true);
                DeferredCourses.Remove(Id);
                UpdatePendingCount();
                Notice=TEXT("Зачёт подтверждён сервером.");
                NextCourseHistory=FPlatformTime::Seconds();
                return;
            }
            // если сервер вернул 404 заново проверим доступны ли зачёты
            if(Code==404) { bExtendedReady=false; NextCourseHistory=0; }
            if(Code==400 || Code==403 || Code==409 || Code==422)
            { Reject(); return; }
            // если сервер ещё ждёт задания или связь подвела пробуем снова позже
            DeferredCourses.Add(Id,FPlatformTime::Seconds()+10);
            if(!bExpired) Notice=Code==425 ? TEXT("Зачёт ожидает подтверждения заданий.") :
                TEXT("Зачёт сохранён локально. Повторим синхронизацию.");
        });
}

// возвращаем подтверждённые сервером оценку и штраф для показа ученику
bool USchoolNetworkSubsystem::GetCourseGrade(const FString& Id,int32& Grade,int32& Penalty) const
{
    if(const FIntPoint* Value=CourseScores.Find(NormalId(Id)))
    {
        Grade=Value->X; Penalty=Value->Y;
        return true;
    }
    return false;
}
