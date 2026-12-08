// загружаем тему и отправляем ответы ученика на проверку

#include "Online/SchoolNetworkSubsystem.h"
#include "Training/SchoolTheory.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

// теория и отправка ответов
// получаем материалы одной темы по её номеру
void USchoolNetworkSubsystem::GetTopic(int32 Zone, FReply Reply)
{
    Request(TEXT("GET"), FString::Printf(TEXT("/student/theory/topics/%d"), Zone), nullptr, true, MoveTemp(Reply));
}

// готовим ответы теории и сохраняем их на диске перед отправкой
void USchoolNetworkSubsystem::SubmitTheory(const FString& Attempt, int32 Zone, const TArray<int32>& Answers, FReply Reply)
{
    // номер попытки остаётся тем же при всех повторах отправки
    auto B = MakeShared<FJsonObject>();
    B->SetStringField(TEXT("attempt_id"), Attempt);
    B->SetNumberField(TEXT("topic_id"), Zone); B->SetNumberField(TEXT("version"), 2);
    TArray<TSharedPtr<FJsonValue>> Items;
    for (int32 A : Answers) Items.Add(MakeShared<FJsonValueNumber>(A));
    B->SetArrayField(TEXT("answers"), Items);
    if (!HasAccount() || NormalId(Attempt).IsEmpty()) { Reply(401,nullptr); return; }
    // если сервер уже подтвердил попытку сверяем тему и каждый ответ
    // это не даёт отправить другие ответы под прежним номером
    TSharedPtr<FJsonObject> Receipt;
    if (ReadTheoryReceipt(Attempt,Receipt))
    {
        int32 ConfirmedTopic=0;
        const TArray<TSharedPtr<FJsonValue>>* Feedback=nullptr;
        bool Match=ReadInt(*Receipt,TEXT("topic_id"),2,14,ConfirmedTopic) && ConfirmedTopic==Zone &&
            Receipt->TryGetArrayField(TEXT("feedback"),Feedback) && Feedback && Feedback->Num()==Answers.Num();
        if(Match) for(int32 I=0;I<Answers.Num();++I)
        {
            int32 Selected=0;
            const auto& V=(*Feedback)[I];
            if(!V.IsValid() || V->Type!=EJson::Object ||
               !ReadInt(*V->AsObject(),TEXT("selected_option"),0,5,Selected) || Selected!=Answers[I])
            { Match=false; break; }
        }
        // при совпадении отдаём уже готовый итог а при расхождении сообщаем о конфликте
        Reply(Match?200:409,Match?Receipt:nullptr);
        return;
    }
    // складываем одну попытку в один файл с её номером
    const FString Id=NormalId(Attempt);
    const FString File=StorageRoot()/TEXT("PendingTheory")/(Id+TEXT(".json"));
    // отклонённую ранее попытку нельзя заново отправить с тем же номером
    if(IFileManager::Get().FileExists(*(StorageRoot()/TEXT("RejectedTheory")/(Id+TEXT(".json")))))
    { Reply(409,nullptr); return; }
    // если файл уже ждёт отправки проверяем что его содержимое не поменялось
    const FString Content=Json(B);
    FString Old;
    const bool Ok=IFileManager::Get().FileExists(*File)
        ? FFileHelper::LoadFileToString(Old,*File) && Old==Content
        : WriteAtomic(File,Content);
    UpdatePendingCount();
    if (!Ok) { Reply(0,nullptr); return; }
    // если сейчас нельзя отправить файл остаётся ждать в очереди
    if (!SignedIn() || bTheorySending) { Reply(0,nullptr); return; }
    SendTheoryFile(File,B,MoveTemp(Reply));
}

// отправляем один файл теории и разбираем ответ сервера
void USchoolNetworkSubsystem::SendTheoryFile(const FString& File,const TSharedPtr<FJsonObject>& Body,FReply Reply)
{
    bTheorySending=true;
    Request(TEXT("POST"),TEXT("/student/theory/results"),Body,true,
        [this,File,Body,Reply=MoveTemp(Reply)](int32 Code,TSharedPtr<FJsonObject> O) mutable
        {
            bTheorySending=false;
            const bool Saved=Code==200 && StoreTheoryReceipt(O,Body);
            if (Saved)
            {
                // убираем файл из очереди только после записи подтверждения на диск
                IFileManager::Get().Delete(*File,false,true);
                NextAccess=NextHistory=FPlatformTime::Seconds();
                Notice=TEXT("Экзамен сохранён сервером");
            }
            else if(Code==200)
            {
                // сервер мог уже сохранить ответы поэтому при повторе номер попытки не меняем
                Code=0;
                Notice=TEXT("Не удалось сохранить подтверждение. Попытка осталась в очереди.");
            }
            // эти ответы означают что ждать повторной отправки бесполезно
            // оставляем отдельную копию для разбора ошибки
            else if (Code==400 || Code==403 || Code==404 || Code==409 || Code==422)
            {
                const FString Target=StorageRoot()/TEXT("RejectedTheory")/FPaths::GetCleanFilename(File);
                IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target),true);
                IFileManager::Get().Move(*Target,*File,false,true);
                Notice=TEXT("Попытка теории отклонена. Локальная копия сохранена.");
            }
            // при временном сбое файл остаётся ждать следующей отправки
            // после каждого ответа также обновляем число файлов для меню
            NextTheorySend=FPlatformTime::Seconds()+5;
            UpdatePendingCount();
            Reply(Code,O);
        });
}

// отмечаем пройденную тему в памяти после принятого итога
bool USchoolNetworkSubsystem::AcceptTheory(int32 Zone, bool bPassed)
{
    if (!SignedIn() || !IsKnownTheoryTopic(Zone)) return false;
    if (bPassed) PassedTopics.Add(Zone);
    return true;
}

// проверяем когда можно взять следующую теорию из очереди
void USchoolNetworkSubsystem::PumpTheory(double Now)
{
    // теорию проверяем раз в пять секунд если прошлый запрос уже закончился
    if (!bTheorySending && Now>=NextTheorySend)
    {
        NextTheorySend=Now+5;
        const FString Dir=StorageRoot()/TEXT("PendingTheory");
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files,*(Dir/TEXT("*.json")),true,false);
        if (!Files.IsEmpty())
        {
            // берём первый файл в списке и сверяем его имя с номером попытки внутри
            Files.Sort();
            const FString File=Dir/Files[0];
            FString Content,Id;
            TSharedPtr<FJsonObject> B;
            if (FFileHelper::LoadFileToString(Content,*File) &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content),B) && B.IsValid() &&
                B->TryGetStringField(TEXT("attempt_id"),Id) && NormalId(Id)==FPaths::GetBaseFilename(File))
                SendTheoryFile(File,B,[](int32,TSharedPtr<FJsonObject>){});
            // битый файл теории оставляем отдельно чтобы он не мешал остальным
            else
            {
                const FString Target=StorageRoot()/TEXT("RejectedTheory")/Files[0];
                IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target),true);
                IFileManager::Get().Move(*Target,*File,false,true);
                UpdatePendingCount();
            }
        }
    }
}

// ищем сохранённое подтверждение теории в её отдельной папке
bool USchoolNetworkSubsystem::ReadTheoryReceipt(const FString& Attempt,TSharedPtr<FJsonObject>& Out) const
{
    return ReadReceipt(TEXT("ServerTheoryResults"),Attempt,Out);
}

// сверяем ответы и балл по теории прежде чем сохранить подтверждение
bool USchoolNetworkSubsystem::StoreTheoryReceipt(const TSharedPtr<FJsonObject>& O,const TSharedPtr<FJsonObject>& Submitted)
{
    if(!HasAccount() || !O.IsValid()) return false;
    FString Id,Owner,Status,Date;
    int32 Zone=0,Version=0,Score=0;
    bool Passed=false;
    const TArray<TSharedPtr<FJsonValue>> *Feedback=nullptr,*Answers=nullptr;
    // проверяем тему число верных ответов и проходной балл
    if(!O->TryGetStringField(TEXT("attempt_id"),Id) || NormalId(Id).IsEmpty() ||
       !ReadInt(*O,TEXT("topic_id"),2,14,Zone) || !IsKnownTheoryTopic(Zone) ||
       !ReadInt(*O,TEXT("version"),2,2,Version) ||
       !ReadInt(*O,TEXT("score"),0,5,Score) ||
       !O->TryGetBoolField(TEXT("passed"),Passed) || Passed!=(Score>=4) ||
       !O->TryGetArrayField(TEXT("feedback"),Feedback) || !Feedback || Feedback->Num()!=5)
        return false;
    const auto* M=FindSchoolTheory(Zone);
    if(!M || M->Questions.Num()!=5) return false;
    // после отправки берём ответы из нашего запроса
    // при загрузке старого результата берём их из истории сервера
    const auto Source=Submitted.IsValid()?Submitted:O;
    if(!Source->TryGetArrayField(TEXT("answers"),Answers) || !Answers || Answers->Num()!=5)
        return false;
    // на свежий запрос ждём подтверждение именно той попытки которую послали
    if(Submitted.IsValid())
    {
        FString Expected;
        int32 ExpectedZone=0,ExpectedVersion=0,Total=0;
        if(!O->TryGetStringField(TEXT("status"),Status) || Status!=TEXT("saved") ||
           !ReadInt(*O,TEXT("total"),5,5,Total) ||
           !Submitted->TryGetStringField(TEXT("attempt_id"),Expected) || NormalId(Expected)!=NormalId(Id) ||
           !ReadInt(*Submitted,TEXT("topic_id"),2,14,ExpectedZone) || ExpectedZone!=Zone ||
           !ReadInt(*Submitted,TEXT("version"),2,2,ExpectedVersion))
            return false;
    }
    // из готовой истории берём только записи нашего ученика с датой получения
    else if(!O->TryGetStringField(TEXT("student_id"),Owner) || NormalId(Owner)!=AccountId ||
            !O->TryGetStringField(TEXT("received_at"),Date) || Date.IsEmpty())
        return false;
    // проверяем все пять вопросов и собираем короткий список для истории
    int32 Count=0;
    TArray<TSharedPtr<FJsonValue>> LocalAnswers;
    for(int32 I=0;I<5;++I)
    {
        const auto& F=(*Feedback)[I];
        const auto& A=(*Answers)[I];
        const int32 Max=M->Questions[I].Choices.Num()-1;
        if(!F.IsValid() || F->Type!=EJson::Object || !A.IsValid() || A->Type!=EJson::Number) return false;
        int32 Num=0,Selected=0,CorrectOption=0;
        bool Correct=false;
        FString Explanation;
        const auto Item=F->AsObject();
        // номер вопроса должен совпасть с порядком а выбранный ответ с тем что отправляли
        if(!Item.IsValid() || !ReadInt(*Item,TEXT("question_no"),I+1,I+1,Num) ||
           !ReadInt(*Item,TEXT("selected_option"),0,Max,Selected) || A->AsNumber()!=Selected ||
           !ReadInt(*Item,TEXT("correct_option"),0,Max,CorrectOption) ||
           !Item->TryGetBoolField(TEXT("correct"),Correct) || Correct!=(Selected==CorrectOption) ||
           !Item->TryGetStringField(TEXT("explanation"),Explanation))
            return false;
        // сами пересчитываем число верных ответов чтобы сверить его с оценкой сервера
        Count+=Correct;
        auto L=MakeShared<FJsonObject>();
        L->SetNumberField(TEXT("question_id"),I+1);
        L->SetNumberField(TEXT("selected"),Selected);
        L->SetBoolField(TEXT("correct"),Correct);
        LocalAnswers.Add(MakeShared<FJsonValueObject>(L));
    }
    if(Count!=Score) return false;
    // не меняем дату при повторном подтверждении если она уже есть на диске
    TSharedPtr<FJsonObject> Existing;
    if(Date.IsEmpty() && ReadTheoryReceipt(Id,Existing))
        Existing->TryGetStringField(TEXT("finished_utc"),Date);
    if(Date.IsEmpty()) Date=FDateTime::UtcNow().ToIso8601();
    // сохраняем итог и подробный разбор чтобы потом показать их ученику
    auto R=MakeShared<FJsonObject>();
    R->SetStringField(TEXT("status"),TEXT("saved"));
    R->SetBoolField(TEXT("server_confirmed"),true);
    R->SetStringField(TEXT("student_id"),AccountId);
    R->SetStringField(TEXT("profile_scope"),TEXT("server"));
    R->SetStringField(TEXT("attempt_id"),NormalId(Id));
    R->SetStringField(TEXT("theory_attempt_id"),NormalId(Id));
    R->SetNumberField(TEXT("topic_id"),Zone);
    R->SetNumberField(TEXT("lesson_id"),Zone);
    R->SetNumberField(TEXT("version"),2);
    R->SetNumberField(TEXT("content_version"),2);
    R->SetStringField(TEXT("lesson"),M->Title);
    R->SetNumberField(TEXT("score"),Score);
    R->SetNumberField(TEXT("correct"),Score);
    R->SetNumberField(TEXT("total"),5);
    R->SetBoolField(TEXT("passed"),Passed);
    R->SetStringField(TEXT("finished_utc"),Date);
    R->SetArrayField(TEXT("answers"),LocalAnswers);
    R->SetArrayField(TEXT("feedback"),*Feedback);
    return StoreReceipt(TEXT("ServerTheoryResults"),Id,R);
}
