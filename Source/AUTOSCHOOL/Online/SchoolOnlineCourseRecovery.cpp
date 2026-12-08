// собираем потерянные итоги зачёта и возвращаем их в очередь

#include "Online/SchoolNetworkSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"

// возвращаем в очередь зачёты которые сохранились локально но ещё не подтверждены
bool USchoolNetworkSubsystem::RecoverCourseQueue()
{
    if(!HasAccount()) return false;
    const FString Root=StorageRoot(),Dir=Root/TEXT("CourseResults");
    int32 Recovered=0,Conflicts=0;
    // если итог не успел записаться пробуем собрать его из сохранённых шагов
    bool Good=RebuildCompletedCourses(Root,AccountId,Recovered,Conflicts);
    if(Recovered)
    {
        ++ReceiptRevision;
        Notice=FString::Printf(TEXT("Восстановлено зачётов: %d. Ожидается синхронизация."),Recovered);
    }
    if(Conflicts)
        Notice=TEXT("Обнаружены противоречивые этапы зачёта. Исходные записи сохранены.");
    // смотрим и уже готовые итоги и те что только что удалось восстановить
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
    for(const FString& File:Files)
    {
        TSharedPtr<FJsonObject> R;
        FString Id,Owner,Scope;
        int32 Version=0;
        if(!ReadObjectFile(Dir/File,R) ||
           !ReadInt(*R,TEXT("course_context_version"),1,1,Version) ||
           !R->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
           !R->TryGetStringField(TEXT("profile_scope"),Scope) || Scope!=TEXT("server") ||
           !R->TryGetStringField(TEXT("course_id"),Id)) continue;
        // повторно добавляем только зачёты без подтверждения и без файла в очереди
        const FString Key=NormalId(Id);
        if(Key.IsEmpty() || ConfirmedCourses.Contains(Key) ||
           IFileManager::Get().FileExists(*(Root/TEXT("PendingCourses")/(Key+TEXT(".json")))) ||
           IFileManager::Get().FileExists(*(Root/TEXT("RejectedCourses")/(Key+TEXT(".json"))))) continue;
        if(!QueueCourse(R.ToSharedRef()))
        {
            Good=false;
            Notice=TEXT("Не удалось восстановить очередь зачёта.");
        }
    }
    UpdatePendingCount();
    return Good;
}

// пытаемся восстановить зачёт из десяти сохранённых упражнений
// если записи сходятся пишем итог на диск а в очередь он попадёт при восстановлении
bool USchoolNetworkSubsystem::RebuildCompletedCourses(const FString& Root,const FString& OwnerId,
                                                       int32& Created,int32& Conflicts)
{
    Created=Conflicts=0;
    const FString OwnerKey=NormalId(OwnerId);
    if(OwnerKey.IsEmpty()) return false;
    // в зачёте важно не только какие задания пройдены но и в каком порядке
    constexpr int32 Zones[]={2,3,10,11,4,5,6,8,9,7};
    struct FRun
    {
        TArray<FString> Ids;
        TArray<int32> Grades,Penalties;
        FDateTime Last=FDateTime::MinValue();
        bool Conflict=false;
        FRun() { Ids.SetNum(10); Grades.Init(0,10); Penalties.Init(0,10); }
    };
    // читаем сохранённые попытки и раскладываем их по номерам зачётов
    TMap<FString,FRun> Runs;
    const FString Dir=Root/TEXT("LessonResults");
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
    for(const FString& File:Files)
    {
        TSharedPtr<FJsonObject> R;
        FString Owner,Scope,Course,Id,Mode,Date;
        int32 Version=0;
        if(!ReadObjectFile(Dir/File,R) ||
           !R->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=OwnerKey ||
           !R->TryGetStringField(TEXT("profile_scope"),Scope) || Scope!=TEXT("server") ||
           !ReadInt(*R,TEXT("practice_context_version"),1,1,Version) ||
           !R->TryGetStringField(TEXT("course_id"),Course) || NormalId(Course).IsEmpty()) continue;
        // брошенные попытки не учитываем при сборке итога
        const FString Key=NormalId(Course);
        bool Completed=false;
        if(R->TryGetBoolField(TEXT("completed"),Completed) && !Completed) continue;
        FRun& Run=Runs.FindOrAdd(Key);
        int32 Step=0,Zone=0,Variant=0,Grade=0,Penalty=0;
        TSharedPtr<FJsonObject> Context;
        FDateTime Time;
        double Duration=0;
        const TArray<TSharedPtr<FJsonValue>>* Errors=nullptr;
        // проверяем что шаг завершён и подходит к зачёту по номеру режиму и варианту
        // если шаг повреждён не будем собирать этот зачёт
        if(!Completed || !R->TryGetStringField(TEXT("attempt_id"),Id) || NormalId(Id).IsEmpty() ||
           !ReadInt(*R,TEXT("course_step"),1,10,Step) || !ReadInt(*R,TEXT("lesson_id"),2,11,Zone) ||
           Zone!=Zones[Step-1] || !ReadInt(*R,TEXT("variant"),1,1,Variant) ||
           !R->TryGetStringField(TEXT("mode"),Mode) || Mode!=TEXT("practice") ||
           !ReadInt(*R,TEXT("grade"),2,5,Grade) || !ReadInt(*R,TEXT("penalty"),0,100000,Penalty) ||
           !R->TryGetNumberField(TEXT("duration_s"),Duration) || !FMath::IsFinite(Duration) || Duration<0 || Duration>86400 ||
           !R->TryGetArrayField(TEXT("errors"),Errors) || !Errors || Errors->Num()>200 ||
           !R->TryGetStringField(TEXT("finished_utc"),Date) || !FDateTime::ParseIso8601(*Date,Time) ||
           !BuildPracticeContext(*R,Context) || !Context.IsValid())
        { Run.Conflict=true; continue; }
        // сверяем оценку с суммой штрафов и пересчитываем сумму по списку ошибок
        const int32 Expected=Penalty==0?5:Penalty<=10?4:Penalty<=25?3:2;
        int32 Total=0; bool Valid=Grade==Expected;
        for(const auto& V:*Errors)
        {
            int32 Points=0;
            if(!V.IsValid() || V->Type!=EJson::Object || !ReadInt(*V->AsObject(),TEXT("points"),0,10000,Points))
            { Valid=false; break; }
            Total+=Points;
        }
        // зачёт считается по обычным проездам с включёнными помощниками
        bool Off=false;
        Context->TryGetBoolField(TEXT("systems_off"),Off);
        if(!Valid || Total!=Penalty || Off) { Run.Conflict=true; continue; }
        const FString Attempt=NormalId(Id);
        const int32 Index=Step-1;
        // две записи одного шага допустимы только если данные совпадают
        if(!Run.Ids[Index].IsEmpty())
        {
            if(Run.Ids[Index]!=Attempt || Run.Grades[Index]!=Grade || Run.Penalties[Index]!=Penalty)
                Run.Conflict=true;
            continue;
        }
        // одна и та же попытка не может занять два шага
        if(Run.Ids.Contains(Attempt)) { Run.Conflict=true; continue; }
        Run.Ids[Index]=Attempt; Run.Grades[Index]=Grade; Run.Penalties[Index]=Penalty;
        // время последнего готового шага станет временем всего зачёта
        if(Time>Run.Last) Run.Last=Time;
    }
    bool Good=true;
    for(const auto& Entry:Runs)
    {
        const FString& Id=Entry.Key;
        const FRun& Run=Entry.Value;
        // пропускаем зачёты со спорными данными и те где ещё не хватает шагов
        if(Run.Conflict) { ++Conflicts; continue; }
        if(Run.Ids.Contains(FString())) continue;
        // если итог уже есть или сервер уже принял решение оставляем прежние файлы
        const FString Summary=Root/TEXT("CourseResults")/(Id+TEXT(".json"));
        if(IFileManager::Get().FileExists(*Summary) ||
           IFileManager::Get().FileExists(*(Root/TEXT("ServerCourseResults")/(Id+TEXT(".json")))) ||
           IFileManager::Get().FileExists(*(Root/TEXT("RejectedCourses")/(Id+TEXT(".json"))))) continue;
        // складываем штрафы и округляем среднюю оценку по десяти заданиям
        int32 Sum=0,Penalty=0;
        for(int32 I=0;I<10;++I) { Sum+=Run.Grades[I]; Penalty+=Run.Penalties[I]; }
        auto R=MakeShared<FJsonObject>();
        R->SetStringField(TEXT("course_id"),Id);
        R->SetStringField(TEXT("student_id"),OwnerKey);
        R->SetStringField(TEXT("profile_scope"),TEXT("server"));
        R->SetStringField(TEXT("finished_utc"),Run.Last.ToIso8601());
        R->SetNumberField(TEXT("course_context_version"),1);
        R->SetBoolField(TEXT("recovered_from_steps"),true);
        R->SetNumberField(TEXT("completed_tasks"),10);
        R->SetNumberField(TEXT("grade"),(Sum+5)/10);
        R->SetNumberField(TEXT("penalty"),Penalty);
        // в итог записываем номера попыток в порядке прохождения
        TArray<TSharedPtr<FJsonValue>> A;
        for(const FString& Step:Run.Ids) A.Add(MakeShared<FJsonValueString>(Step));
        R->SetArrayField(TEXT("attempt_ids"),A);
        // проверяем что итог пригоден для отправки и только после этого записываем его на диск
        TSharedPtr<FJsonObject> Payload;
        if(!BuildCoursePayload(*R,Payload) || !WriteAtomic(Summary,Json(R))) Good=false;
        else ++Created;
    }
    return Good;
}
