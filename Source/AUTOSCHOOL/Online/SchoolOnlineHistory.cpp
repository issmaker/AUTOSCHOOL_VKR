// здесь храним результаты на диске и проверяем общую очередь

#include "Online/SchoolNetworkSubsystem.h"
#include "SchoolDevelopment.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

// локальные файлы и номера попыток
// приводим номер попытки к одному виду для имён файлов и сравнений
FString USchoolNetworkSubsystem::NormalId(const FString& Value)
{
    FGuid G;
    return FGuid::Parse(Value, G) && G.IsValid() ? G.ToString(EGuidFormats::Digits) : FString();
}

// разделяем файлы учеников по папкам
// проверочный запуск пишет в свою папку и не трогает обычные результаты
FString USchoolNetworkSubsystem::StorageRoot() const
{
    const FString Root = FParse::Param(SchoolDevelopmentCommandLine(),TEXT("SchoolOnlineProbe"))
        ? FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage31/QAOnlineProbe")
        : FPaths::ProjectSavedDir()/TEXT("Online");
    // если ученик ещё не вошёл используем отдельную папку без владельца
    return Root/(HasAccount()?AccountId:TEXT("Unbound"));
}

// превращаем данные в текст для файла или запроса
FString USchoolNetworkSubsystem::Json(const TSharedPtr<FJsonObject>& Object)
{
    FString Out;
    if (Object.IsValid()) FJsonSerializer::Serialize(Object.ToSharedRef(), TJsonWriterFactory<>::Create(&Out));
    return Out;
}

// сначала сохраняем новый текст во временный файл
// готовым считаем файл только после переименования
bool USchoolNetworkSubsystem::WriteAtomic(const FString& File, const FString& Content)
{
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    const FString Temp = File + TEXT(".tmp");
    return FFileHelper::SaveStringToFile(Content, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
           IFileManager::Get().Move(*File, *Temp, true, true);
}

// берём только целое число в заданных пределах
// так дробь и слишком большие числа не попадут в результат
bool USchoolNetworkSubsystem::ReadInt(const FJsonObject& O, const TCHAR* Key, int32 Min, int32 Max, int32& Out)
{
    double N=0;
    if (!O.TryGetNumberField(Key,N) || !FMath::IsFinite(N) || N<Min || N>Max || N!=int32(N))
        return false;
    Out=int32(N);
    return true;
}

// читаем файл и проверяем что внутри есть данные в ожидаемом виде
bool USchoolNetworkSubsystem::ReadObjectFile(const FString& File,TSharedPtr<FJsonObject>& Out)
{
    FString Text;
    return FFileHelper::LoadFileToString(Text,*File) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Out) && Out.IsValid();
}

// очередь отправки результатов
// считаем сколько всего файлов ещё ждут отправки и сколько уже отклонено
void USchoolNetworkSubsystem::UpdatePendingCount()
{
    CachedPending=CachedRejected=0;
    if (!HasAccount()) return;
    for (const TCHAR* Folder:{TEXT("PendingPractice"),TEXT("PendingTheory"),TEXT("PendingCourses")})
    {
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files,*(StorageRoot()/Folder/TEXT("*.json")),true,false);
        CachedPending+=Files.Num();
    }
    for (const TCHAR* Folder:{TEXT("RejectedPractice"),TEXT("RejectedTheory"),TEXT("RejectedCourses")})
    {
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files,*(StorageRoot()/Folder/TEXT("*.json")),true,false);
        CachedRejected+=Files.Num();
        // номера отклонённых зачётов также нужны экрану результатов
        if(FString(Folder)==TEXT("RejectedCourses"))
        {
            RejectedCourses.Reset();
            for(const FString& F:Files)
                RejectedCourses.Add(FPaths::GetBaseFilename(F));
        }
    }
}

// вызывается регулярно пока идёт игра
// здесь решаем что пора обновить и какой файл пора отправить
void USchoolNetworkSubsystem::Pump()
{
    // отправляем очередь только когда вход уже выполнен и ключ ещё действует
    if (!SignedIn() || bLoginBusy) return;
    const double Now = FPlatformTime::Seconds();
    // список разрешённых заданий обновляем по своему расписанию
    if (Now >= NextAccess)
    {
        NextAccess = Now + 30;
        RefreshAccess([](bool){});
    }
    // историю и зачёты тоже проверяем регулярно и не запускаем два одинаковых запроса сразу
    if(!bHistoryBusy && Now>=NextHistory)
        RefreshHistory([](bool){});
    if(!bCourseHistoryBusy && Now>=NextCourseHistory)
        RefreshCourseHistory();
    PumpCourses(Now);
    PumpTheory(Now);
    PumpPractice(Now);
}

// локальные подтверждения сервера
// считаем подтверждение своим только если совпали ученик и номер попытки
bool USchoolNetworkSubsystem::ReadReceipt(const FString& Folder,const FString& Id,TSharedPtr<FJsonObject>& Out) const
{
    const FString Key=NormalId(Id);
    FString Owner,Stored;
    bool Confirmed=false;
    const FString File=StorageRoot()/Folder/(Key+TEXT(".json"));
    return HasAccount() && !Key.IsEmpty() && IFileManager::Get().FileExists(*File) &&
        ReadObjectFile(File,Out) &&
        Out->TryGetStringField(TEXT("student_id"),Owner) && NormalId(Owner)==AccountId &&
        Out->TryGetStringField(TEXT("attempt_id"),Stored) && NormalId(Stored)==Key &&
        Out->TryGetBoolField(TEXT("server_confirmed"),Confirmed) && Confirmed;
}

// записываем подтверждение под номером попытки чтобы не множить файлы
bool USchoolNetworkSubsystem::StoreReceipt(const FString& Folder,const FString& Id,const TSharedRef<FJsonObject>& Row)
{
    const FString Key=NormalId(Id);
    if(!HasAccount() || Key.IsEmpty()) return false;
    const FString File=StorageRoot()/Folder/(Key+TEXT(".json"));
    const FString Content=Json(Row);
    FString Old;
    // такой же ответ уже на диске поэтому ничего не переписываем
    // если запись поменялась сообщаем профилю что историю пора перечитать
    if(FFileHelper::LoadFileToString(Old,*File) && Old==Content) return true;
    if(!WriteAtomic(File,Content)) return false;
    ++ReceiptRevision;
    return true;
}

// загружаем историю теории и практики чтобы увидеть результаты с другого компьютера
void USchoolNetworkSubsystem::RefreshHistory(FDone Done)
{
    if(!SignedIn() || bHistoryBusy) { Done(false); return; }
    bHistoryBusy=true;
    NextHistory=FPlatformTime::Seconds()+45;
    // запускаем два запроса и сообщаем об общем результате только после обоих ответов
    auto Remaining=MakeShared<int32>(2);
    auto Ok=MakeShared<bool>(true);
    auto Callback=MakeShared<FDone>(MoveTemp(Done));
    auto Finish=[this,Remaining,Ok,Callback](bool Success)
    {
        *Ok=*Ok && Success;
        if(--*Remaining==0)
        {
            bHistoryBusy=false;
            // если история не загрузилась повторяем запрос раньше обычного
            NextHistory=FPlatformTime::Seconds()+(*Ok?45:10);
            (*Callback)(*Ok);
        }
    };
    // в истории теории сохраняем подтверждения только понятной игре версии
    Request(TEXT("GET"),TEXT("/student/theory/results"),nullptr,true,
        [this,Finish](int32 Code,TSharedPtr<FJsonObject> O)
        {
            const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
            bool Good=Code==200 && O.IsValid() && O->TryGetArrayField(TEXT("_items"),Rows) && Rows;
            if(Good) for(const auto& V:*Rows)
            {
                if(!V.IsValid() || V->Type!=EJson::Object) { Good=false; continue; }
                int32 Version=0;
                if(!ReadInt(*V->AsObject(),TEXT("version"),1,100000,Version)) { Good=false; continue; }
                if(Version!=2) continue;
                if(!StoreTheoryReceipt(V->AsObject(),nullptr)) Good=false;
            }
            Finish(Good);
        });
    // сначала читаем историю практики чтобы потом не отправить заново то что уже есть на сервере
    Request(TEXT("GET"),TEXT("/student/results"),nullptr,true,
        [this,Finish](int32 Code,TSharedPtr<FJsonObject> O)
        {
            const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
            bool Good=Code==200 && O.IsValid() && O->TryGetArrayField(TEXT("_items"),Rows) && Rows;
            if(Good) for(const auto& V:*Rows)
                if(!V.IsValid() || V->Type!=EJson::Object || !StorePracticeReceipt(V->AsObject(),true))
                    Good=false;
            if(Good && !bRecoveryDone) bRecoveryDone=RecoverPracticeQueue();
            Finish(Good);
        });
}
