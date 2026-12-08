// проверка входа и учебной истории при разработке

#include "Vehicle/SchoolVehiclePawn.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"

// проверяем историю и подтверждения сервера при разработке
void ASchoolVehiclePawn::RunOnlineProbe()
{
#if !UE_BUILD_SHIPPING
    auto* N=Network();
    // берём данные тестового входа из настроек запуска
    const FString User=FPlatformMisc::GetEnvironmentVariable(TEXT("AUTOSCHOOL_TEST_USER"));
    const FString Password=FPlatformMisc::GetEnvironmentVariable(TEXT("AUTOSCHOOL_TEST_PASSWORD"));
    auto Finish=[this](bool Ok,int32 TheoryCount,int32 PracticeCount,bool Dedup,bool Isolation,bool Receipt)
    {
        // пишем итог проверки в отдельную папку
        const FString Dir=FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage31");
        IFileManager::Get().MakeDirectory(*Dir,true);
        const FString Report=FString::Printf(
            TEXT("{\"status\":\"%s\",\"client\":\"Unreal HTTP\",\"read_only\":true,\"theory_records\":%d,\"practice_records\":%d,\"deduplication\":%s,\"owner_isolation\":%s,\"theory_receipt\":%s}\n"),
            Ok?TEXT("PASS"):TEXT("FAIL"),TheoryCount,PracticeCount,
            Dedup?TEXT("true"):TEXT("false"),Isolation?TEXT("true"):TEXT("false"),Receipt?TEXT("true"):TEXT("false"));
        FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("OnlineHistoryReport.json")));
        UE_LOG(LogTemp,Display,TEXT("SCHOOL_ONLINE_HISTORY_PROBE %s"),*Report);
        // закрываем тестовый сеанс и даём игре секунду перед выходом
        if (auto* Net=Network()) Net->Logout();
        FTimerHandle H;
        GetWorldTimerManager().SetTimer(H,FTimerDelegate::CreateLambda([](){FPlatformMisc::RequestExit(false);}),1.0f,false);
    };
    if (!N || User.IsEmpty() || Password.IsEmpty()) { Finish(false,0,0,false,false,false); return; }
    TWeakObjectPtr<ASchoolVehiclePawn> Weak(this);
    // входим и проверяем что сервер дал доступ к свободной поездке
    N->Login(User,Password,[Weak,Finish](bool Ok)
    {
        auto* Pawn=Weak.Get();
        if(!Pawn) return;
        auto* Net=Pawn->Network();
        if(!Ok || !Net || !Net->SignedIn() || !Net->AccessReady() || !Net->Allows(1))
        { Finish(false,0,0,false,false,false); return; }
        // загружаем историю в тестовый профиль
        Net->RefreshHistory([Weak,Finish](bool HistoryOk)
        {
            auto* P=Weak.Get();
            if(!P) return;
            auto* N=P->Network();
            if(!N || !HistoryOk) { Finish(false,0,0,false,false,false); return; }
            FSchoolStudentProfile Profile;
            Profile.Id=N->Account(); Profile.Ready=true; Profile.bServerAccount=true;
            const FString Root=N->StorageRoot();
            Profile.Refresh(Root);
            int32 TheoryCount=0,PracticeCount=0;
            bool Receipt=false;
            FString PracticeId;
            // считаем записи и сверяем балл теории с подтверждением сервера
            for(const auto& R:Profile.History)
            {
                if(R.Kind==ESchoolRecordKind::Theory)
                {
                    ++TheoryCount;
                    TSharedPtr<FJsonObject> O;
                    if(N->ReadTheoryReceipt(R.Id,O))
                    {
                        double Score=-1;
                        Receipt=Receipt || (O->TryGetNumberField(TEXT("score"),Score) && Score==R.Score);
                    }
                }
                else if(R.Kind==ESchoolRecordKind::Training || R.Kind==ESchoolRecordKind::Practice)
                { ++PracticeCount; PracticeId=R.Id; }
            }
            const int32 Count=Profile.History.Num();
            bool Dedup=false,Isolation=false;
            // в тестовой папке проверяем что копия того же заезда не добавляет строку
            FString Text;
            TSharedPtr<FJsonObject> Row;
            if(!PracticeId.IsEmpty() && FFileHelper::LoadFileToString(Text,*(Root/TEXT("ServerPracticeResults")/(PracticeId+TEXT(".json")))) &&
               FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Row) && Row.IsValid())
            {
                const FString LocalDir=Root/TEXT("LessonResults");
                IFileManager::Get().MakeDirectory(*LocalDir,true);
                const FString Duplicate=LocalDir/TEXT("QA_DUPLICATE.json");
                FGuid Id;
                if(FGuid::Parse(PracticeId,Id))
                    Row->SetStringField(TEXT("attempt_id"),Id.ToString(EGuidFormats::DigitsWithHyphensLower));
                FString DuplicateText;
                FJsonSerializer::Serialize(Row.ToSharedRef(),TJsonWriterFactory<>::Create(&DuplicateText));
                if(FFileHelper::SaveStringToFile(DuplicateText,*Duplicate,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
                {
                    Profile.Refresh(Root);
                    Dedup=Profile.History.Num()==Count;
                    IFileManager::Get().Delete(*Duplicate,false,true);
                }

                // пробуем чужую учётную запись и убираем тестовый файл после проверки
                const FString Foreign=LocalDir/TEXT("QA_FOREIGN.json");
                Row->SetStringField(TEXT("attempt_id"),FGuid::NewGuid().ToString(EGuidFormats::Digits));
                Row->SetStringField(TEXT("student_id"),FGuid::NewGuid().ToString(EGuidFormats::Digits));
                FString ForeignText;
                FJsonSerializer::Serialize(Row.ToSharedRef(),TJsonWriterFactory<>::Create(&ForeignText));
                if(FFileHelper::SaveStringToFile(ForeignText,*Foreign,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
                {
                    Profile.Refresh(Root);
                    Isolation=Profile.History.Num()==Count;
                    IFileManager::Get().Delete(*Foreign,false,true);
                }
            }
            Finish(TheoryCount>0 && PracticeCount>0 && Dedup && Isolation && Receipt,
                   TheoryCount,PracticeCount,Dedup,Isolation,Receipt);
        });
    });
#endif
}
