// связь игры с сервером и очередь результатов для своего аккаунта
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Dom/JsonObject.h"
#include "SchoolNetworkSubsystem.generated.h"

UCLASS()
class AUTOSCHOOL_API USchoolNetworkSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    // одну функцию зову с кодом и ответом другую только с признаком успеха
    using FReply = TFunction<void(int32, TSharedPtr<FJsonObject>)>;
    using FDone = TFunction<void(bool)>;

    // проверяю включён ли вход через сервер в этом запуске
    static bool Enabled();
    // собираю потерянный итог зачёта из сохранённых попыток
    static bool RebuildCompletedCourses(const FString& Root,const FString& OwnerId,int32& Created,int32& Conflicts);
    // при закрытии очищаю сеанс и перестаю ждать старые ответы
    virtual void Deinitialize() override;

    // номер профиля может быть известен даже если вход уже закончился
    bool HasAccount() const { return !AccountId.IsEmpty(); }
    bool SignedIn() const { return HasAccount() && !Token.IsEmpty() && !bExpired; }
    // открываю задания только после загрузки допуска
    bool AccessReady() const { return SignedIn() && bAccessReady; }
    bool Allows(int32 Zone) const { return AccessReady() && Allowed.Contains(Zone); }
    // отдельно проверяю опубликована ли тема на сервере
    bool Published(int32 Zone) const { return AccessReady() && PublishedTopics.Contains(Zone); }
    // проверяю умеет ли сервер принимать дополнительные сведения и зачёты
    bool ExtendedReady() const { return SignedIn() && bExtendedReady; }

    // ставлю весь зачёт в очередь а статус и оценку беру из ответов сервера
    bool QueueCourse(const TSharedRef<FJsonObject>& Local);
    bool CourseConfirmed(const FString& Id) const { return ConfirmedCourses.Contains(NormalId(Id)); }
    bool CourseRejected(const FString& Id) const { return RejectedCourses.Contains(NormalId(Id)); }
    bool GetCourseGrade(const FString& Id,int32& Grade,int32& Penalty) const;

    // из полной местной записи беру нужные серверу сведения
    static bool BuildPracticeContext(const FJsonObject& Local,TSharedPtr<FJsonObject>& Out);
    static bool BuildCoursePayload(const FJsonObject& Local,TSharedPtr<FJsonObject>& Out);

    // эти данные нужны меню чтобы показать профиль и состояние связи
    const TSet<int32>& Passed() const { return PassedTopics; }
    const FString& Account() const { return AccountId; }
    const FString& Name() const { return DisplayName; }
    const FString& Status() const { return Notice; }
    bool Busy() const { return bLoginBusy; }

    // у каждого аккаунта своя папка настроек и попыток
    FString StorageRoot() const;
    // открываю или закрываю сеанс и обновляю данные после входа
    void Login(const FString& User, const FString& Password, FDone Done);
    void Logout();
    void RefreshAccess(FDone Done);
    void RefreshHistory(FDone Done);

    // по номеру попытки ищу уже подтверждённую теорию
    bool ReadTheoryReceipt(const FString& Attempt, TSharedPtr<FJsonObject>& Out) const;
    // по счётчику изменений меню понимает что историю надо прочитать заново
    int32 HistoryRevision() const { return ReceiptRevision; }
    int32 RejectedCount() const { return CachedRejected; }

    // получаю тему отправляю ответы и отмечаю сданную теорию
    void GetTopic(int32 Zone, FReply Reply);
    void SubmitTheory(const FString& Attempt, int32 Zone, const TArray<int32>& Answers, FReply Reply);
    bool AcceptTheory(int32 Zone, bool bPassed);

    // законченная практика сначала попадает на диск а затем уходит по сети
    bool QueuePractice(const TSharedRef<FJsonObject>& Local);
    // регулярно проверяю пора ли отправить что то из очереди
    void Pump();
    int32 PendingCount() const { return CachedPending; }
private:
    // ключ нужен для запросов после входа и остаётся только в памяти
    FString Token, AccountId, DisplayName, Notice;
    // здесь храню сданные темы открытые материалы и допущенные упражнения
    TSet<int32> PassedTopics, PublishedTopics, Allowed;

    // номера помогают отбросить ответы от старого сеанса или запроса допуска
    int32 Generation = 0, AccessSerial = 0;
    bool bLoginBusy = false, bAccessReady = false, bExpired = false, bSending = false;

    // сюда записываю когда можно снова отправить результат и запросить допуск
    double NextSend = 0, NextAccess = 0;
    int32 Retry = 0, CachedPending = 0, CachedRejected = 0, ReceiptRevision = 0;

    // история обновляется отдельно от отправки новых результатов
    bool bHistoryBusy = false, bRecoveryDone = false;
    double NextHistory = 0;

    // зачёты имеют свои запросы своё время повтора и свою очередь
    bool bExtendedReady = false, bCourseHistoryBusy = false, bCourseSending = false, bCourseRecoveryDone = false;
    double NextCourseHistory = 0, NextCourseSend = 0;
    // если попытку пока рано отправлять запоминаю до какого времени её отложил
    TMap<FString,double> DeferredPractice, DeferredCourses;
    TSet<FString> ConfirmedCourses, RejectedCourses;
    // по номеру зачёта храню вместе оценку и штрафы
    TMap<FString,FIntPoint> CourseScores;

    // проверяю историю зачётов и ставлю найденные местные итоги обратно в очередь
    void RefreshCourseHistory();
    bool RecoverCourseQueue();
    void PumpCourses(double Now);
    // проверяю ответ по зачёту и сохраняю список его попыток
    bool StoreCourseReceipt(const TSharedPtr<FJsonObject>& Row,const TSharedPtr<FJsonObject>& Submitted);
    static bool ReadCourseIds(const FJsonObject& Row,TArray<FString>& Ids);

    // ответы теории и практики проверяю прежде чем считать запись сохранённой
    bool StoreTheoryReceipt(const TSharedPtr<FJsonObject>& Response, const TSharedPtr<FJsonObject>& Submitted);
    bool StorePracticeReceipt(const TSharedPtr<FJsonObject>& Row, bool bFromServerHistory);
    // подтверждения сервера хранятся на диске вместе с номером попытки
    bool StoreReceipt(const FString& Folder, const FString& Id, const TSharedRef<FJsonObject>& Row);
    bool ReadReceipt(const FString& Folder, const FString& Id, TSharedPtr<FJsonObject>& Out) const;
    // после входа ищу местную практику которая ещё не ушла на сервер
    bool RecoverPracticeQueue();

    // для теории отдельно запоминаю идёт ли отправка и когда можно повторить
    bool bTheorySending = false;
    double NextTheorySend = 0;
    void SendTheoryFile(const FString& File, const TSharedPtr<FJsonObject>& Body, FReply Reply);
    // пересчитываю сколько записей ждут или были отклонены
    void UpdatePendingCount();
    // отдельно проверяю файлы теории и практики
    void PumpTheory(double Now);
    void PumpPractice(double Now);

    // собираю запрос и когда приходит ответ вызываю переданную функцию
    void Request(const FString& Method, const FString& Path, const TSharedPtr<FJsonObject>& Body,
                 bool bAuth, FReply Reply);
    // сбрасываю данные текущего сеанса в памяти
    void Clear();
    // готовлю текст сохраняю его через временный файл и привожу номера к одному виду
    static FString Json(const TSharedPtr<FJsonObject>& Object);
    static bool WriteAtomic(const FString& File, const FString& Content);
    static FString NormalId(const FString& Value);
    // читаю файл и проверяю общие данные ответа
    static bool ReadInt(const FJsonObject& O, const TCHAR* Key, int32 Min, int32 Max, int32& Out);
    static bool ReadObjectFile(const FString& File, TSharedPtr<FJsonObject>& Out);
    static bool IsKnownTheoryTopic(int32 Zone);
};
