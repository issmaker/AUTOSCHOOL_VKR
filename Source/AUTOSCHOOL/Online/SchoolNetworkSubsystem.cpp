// подключаемся к серверу и узнаём какие задания доступны ученику

#include "Online/SchoolNetworkSubsystem.h"
#include "SchoolDevelopment.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Parse.h"
#include "Serialization/JsonSerializer.h"

namespace
{
// выбираем адрес сервера когда игра отправляет запрос
const TCHAR* ApiBaseUrl()
{
#if !UE_BUILD_SHIPPING
    // без флага прямого входа тесты разработки используют туннель
    if (!FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolOnlinePublic")))
        return TEXT("http://127.0.0.1:18081/api/v1");
#endif
    return TEXT("https://autoshoolvkr.ru/api/v1");
}
// эти номера относятся к темам теории которые понимает игра
const TArray<int32> Topics = {2,3,4,5,6,7,8,9,10,11,13,14};

// читаем список тем и проверяем каждый номер
// если номер повторяется в списке он добавится только один раз
bool ReadSet(const FJsonObject& O, const TCHAR* Key, TSet<int32>& Out)
{
    const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
    if (!O.TryGetArrayField(Key, Items) || !Items) return false;
    for (const auto& Item : *Items)
    {
        if (!Item.IsValid() || Item->Type != EJson::Number) return false;
        const double N = Item->AsNumber();
        if (!FMath::IsFinite(N) || N < 2 || N > 14 || N != int32(N) || !Topics.Contains(int32(N)))
            return false;
        Out.Add(int32(N));
    }
    return true;
}
}

// проверяем входит ли номер темы в список игры
bool USchoolNetworkSubsystem::IsKnownTheoryTopic(int32 Zone)
{
    return Topics.Contains(Zone);
}

// в готовой игре сервер включён всегда
// при разработке его включаем отдельно при запуске
bool USchoolNetworkSubsystem::Enabled()
{
#if UE_BUILD_SHIPPING
    return true;
#else
    return FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolOnline"));
#endif
}

// подготовка запроса и обработка ответа
void USchoolNetworkSubsystem::Request(const FString& Method, const FString& Path,
    const TSharedPtr<FJsonObject>& Body, bool bAuth, FReply Reply)
{
    // запросы к данным ученика не отправляем пока он не вошёл
    if (bAuth && !SignedIn()) { Reply(401, nullptr); return; }
    // собираем адрес и даём серверу пятнадцать секунд на ответ
    auto Req = FHttpModule::Get().CreateRequest();
    Req->SetURL(FString(ApiBaseUrl()) + Path);
    Req->SetVerb(Method);
    Req->SetTimeout(15.f);
    Req->SetHeader(TEXT("Accept"), TEXT("application/json"));
    // к запросу ученика прикладываем ключ который получили при входе
    if (bAuth) Req->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
    // если отправляем данные то указываем в каком виде серверу их читать
    if (Body.IsValid())
    {
        Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
        Req->SetContentAsString(Json(Body));
    }
    // запоминаем номер текущего входа чтобы потом узнать чей пришёл ответ
    const int32 Epoch = Generation;
    auto Callback = MakeShared<FReply>(MoveTemp(Reply));
    Req->OnProcessRequestComplete().BindWeakLambda(this,
        [this, Epoch, bAuth, Callback](FHttpRequestPtr, FHttpResponsePtr Response, bool Connected)
        {
            // ответ от предыдущего входа игнорируем чтобы не перепутать учеников
            if (Epoch != Generation) return;
            // ноль означает что нормального ответа от сервера не было
            int32 Code = Connected && Response.IsValid() ? Response->GetResponseCode() : 0;
            TSharedPtr<FJsonObject> O;
            if (Code)
            {
                // сервер может вернуть одну запись или целый список
                // список кладём в отдельное поле чтобы дальше читать всё одинаково
                const FString Text=Response->GetContentAsString().TrimStartAndEnd();
                if (Text.StartsWith(TEXT("[")))
                {
                    TArray<TSharedPtr<FJsonValue>> Items;
                    if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Items))
                    {
                        O=MakeShared<FJsonObject>();
                        O->SetArrayField(TEXT("_items"),Items);
                    }
                }
                else if (Text.StartsWith(TEXT("{")))
                    FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O);
            }
            // если вместо данных пришла страница с отказом считаем сбой временным
            // так попытка остаётся в очереди до нормального ответа сервера
            if (bAuth && Code >= 400 && Code < 500 && Code != 425 && Code != 429 && !O.IsValid())
                Code=503;
            // если сервер больше не принимает ключ входа просим ученика войти снова
            if (bAuth && Code == 401)
            {
                bExpired = true;
                bAccessReady = false;
                Notice = TEXT("Сессия истекла. В меню нажми F8 и войди снова.");
            }
            (*Callback)(Code, O);
        });
    // если запрос вообще не запустился сообщаем об этом сразу
    if (!Req->ProcessRequest())
    {
        Req->OnProcessRequestComplete().Unbind();
        (*Callback)(0, nullptr);
    }
}

// вход и выход ученика
// сбрасываем данные текущего входа в памяти
// файлы с результатами остаются на диске
void USchoolNetworkSubsystem::Clear()
{
    // меняем номер входа чтобы ответы от старых запросов больше не приняли
    ++Generation;
    Token.Reset(); AccountId.Reset(); DisplayName.Reset();
    PassedTopics.Reset(); PublishedTopics.Reset(); Allowed.Reset();
    bAccessReady = bLoginBusy = bExpired = bSending = false;
    // новый вход начнёт обновлять допуск и отправлять файлы без прежних пауз
    NextSend = NextAccess = NextTheorySend = NextHistory = 0;
    Retry = CachedPending = CachedRejected = ReceiptRevision = 0;
    bTheorySending = bHistoryBusy = bRecoveryDone = false;
    // отдельно сбрасываем состояние зачётов чтобы новый ученик не увидел прежние оценки
    bExtendedReady=bCourseHistoryBusy=bCourseSending=bCourseRecoveryDone=false;
    NextCourseHistory=NextCourseSend=0;
    DeferredPractice.Reset(); DeferredCourses.Reset();
    ConfirmedCourses.Reset(); RejectedCourses.Reset(); CourseScores.Reset();
}

// при закрытии игры сбрасываем текущий вход перед выключением сетевой части
void USchoolNetworkSubsystem::Deinitialize()
{
    Clear();
    Super::Deinitialize();
}

// вход состоит из двух шагов
// сначала получаем ключ затем узнаём к каким заданиям можно допустить ученика
void USchoolNetworkSubsystem::Login(const FString& User, const FString& Password, FDone Done)
{
    // не начинаем второй вход пока первый ещё идёт или уже есть учётная запись
    if (bLoginBusy || HasAccount()) { Done(false); return; }
    bLoginBusy = true;
    Notice = TEXT("Подключение...");
    // при первом входе отправляем имя и пароль без ключа доступа
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("username"), User);
    Body->SetStringField(TEXT("password"), Password);
    Request(TEXT("POST"), TEXT("/auth/login"), Body, false,
        [this, Done=MoveTemp(Done)](int32 Code, TSharedPtr<FJsonObject> O) mutable
        {
            // из ответа ждём ключ номер учётной записи и роль ученика
            const TSharedPtr<FJsonObject>* U = nullptr;
            FString T, Id, Role, N;
            if (Code != 200 || !O.IsValid() || !O->TryGetStringField(TEXT("access_token"), T) || T.IsEmpty() ||
                !O->TryGetObjectField(TEXT("user"), U) || !U || !U->IsValid() ||
                !(*U)->TryGetStringField(TEXT("role"), Role) ||
                !(*U)->TryGetStringField(TEXT("id"), Id) || NormalId(Id).IsEmpty())
            {
                // при ошибке снимаем ожидание и показываем понятную причину
                bLoginBusy = false;
                if(Code==401) Notice=TEXT("Неверный логин или пароль.");
                else if(Code==429) Notice=TEXT("Слишком много попыток входа. Повтори позже.");
                else if(Code==403) Notice=TEXT("Доступ с этой сети ограничен. Обратись к администратору.");
                else if(Code==502 || Code==503 || Code==504)
                    Notice=TEXT("Учебный сервер временно недоступен.");
                else Notice=TEXT("Не удалось подключиться к серверу. Проверь интернет и дату на ПК.");
                Done(false); return;
            }
            if (Role != TEXT("student"))
            {
                // в игру пускаем только ученика поэтому закрываем вход преподавателя
                Token = T; AccountId = NormalId(Id);
                Request(TEXT("POST"), TEXT("/auth/logout"), nullptr, true, [](int32, TSharedPtr<FJsonObject>){});
                Clear();
                Notice = TEXT("В симулятор могут входить только курсанты.");
                Done(false); return;
            }
            // ключ входа держим в памяти а имя показываем в игре
            (*U)->TryGetStringField(TEXT("display_name"), N);
            Token = MoveTemp(T); AccountId = NormalId(Id); DisplayName = N.IsEmpty() ? TEXT("Курсант") : N;
            RefreshAccess([this, Done=MoveTemp(Done)](bool Ok) mutable
            {
                // после ответа о допуске считаем сколько результатов осталось на диске
                bLoginBusy = false;
                UpdatePendingCount();
                // если допуск получить не удалось закрываем частично открытый вход
                if (!Ok)
                {
                    Logout();
                    Notice = TEXT("Не удалось получить учебный допуск. Повтори вход.");
                }
                Done(Ok);
            });
        });
}

// сообщаем серверу о выходе и очищаем данные текущего входа
void USchoolNetworkSubsystem::Logout()
{
    if (SignedIn())
        Request(TEXT("POST"), TEXT("/auth/logout"), nullptr, true, [](int32, TSharedPtr<FJsonObject>){});
    Clear();
    Notice = TEXT("Вход в учётную запись");
}

// обновляем с сервера список доступных занятий
void USchoolNetworkSubsystem::RefreshAccess(FDone Done)
{
    // назначаем номер запроса чтобы принять только самый свежий ответ о допуске
    const int32 Serial=++AccessSerial;
    Request(TEXT("GET"), TEXT("/student/access"), nullptr, true,
        [this, Serial, Done=MoveTemp(Done)](int32 Code, TSharedPtr<FJsonObject> O) mutable
        {
            if (Serial!=AccessSerial) { Done(AccessReady()); return; }
            // отдельно читаем опубликованные темы пройденные темы и разрешённые задания
            TSet<int32> Pub, Pass, Permit;
            const TArray<TSharedPtr<FJsonValue>>* Lessons = nullptr;
            double Version = 0;
            // вместе с версией теории ждём весь список из двенадцати заданий
            bool Ok = Code == 200 && O.IsValid() &&
                O->TryGetNumberField(TEXT("theory_version"), Version) && Version == 2 &&
                ReadSet(*O, TEXT("published_topics"), Pub) && ReadSet(*O, TEXT("passed_topics"), Pass) &&
                O->TryGetArrayField(TEXT("lessons"), Lessons) && Lessons && Lessons->Num() == 12;
            // проверяем что каждый номер задания встретился один раз
            TSet<int32> Seen;
            if (Ok) for (const auto& V : *Lessons)
            {
                if (!V.IsValid() || V->Type != EJson::Object) { Ok = false; break; }
                double Z = 0; bool A = false;
                if (!V->AsObject()->TryGetNumberField(TEXT("lesson_id"), Z) || !FMath::IsFinite(Z) ||
                    Z < 1 || Z > 12 || Z != int32(Z) || Seen.Contains(int32(Z)) ||
                    !V->AsObject()->TryGetBoolField(TEXT("allowed"), A)) { Ok = false; break; }
                Seen.Add(int32(Z));
                if (A) Permit.Add(int32(Z));
            }
            // заменяем старые списки только если весь ответ прочитан успешно
            if (Ok)
            {
                PublishedTopics = MoveTemp(Pub); PassedTopics = MoveTemp(Pass); Allowed = MoveTemp(Permit);
                Notice = TEXT("Подключено к серверу");
            }
            else if (!bExpired) Notice = TEXT("Не удалось обновить допуск. Проверь соединение.");
            // после ошибки пробуем снова раньше чем после обычного обновления
            bAccessReady = Ok;
            NextAccess = FPlatformTime::Seconds() + (Ok ? 30.0 : 5.0);
            Done(Ok);
        });
}
