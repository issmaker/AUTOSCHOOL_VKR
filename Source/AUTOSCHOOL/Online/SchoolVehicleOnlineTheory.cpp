// загрузка темы с сервера и отправка выбранных ответов

#include "Vehicle/SchoolVehiclePawn.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Dom/JsonObject.h"

// сверяем выбранную тему с сервером перед показом теории
bool ASchoolVehiclePawn::OpenOnlineTopic(int32 Zone,int32 Variant)
{
    auto* N=Network();
    const auto* M=FindSchoolTheory(Zone);
    // проверяем есть ли такая тема и можно ли открыть этот вариант площадки
    if (!N || !M || !CourseRules || Variant<1 || Variant>CourseRules->LessonVariantCount(Zone) ||
        bOnlineTopicPending)
        return false;
    if (!N->Published(Zone))
    {
        MenuNotice=TEXT("Учебная тема ещё не опубликована на сервере.");
        bLessonSelectorOpen=true;
        return false;
    }

    // оставляем меню открытым пока загружается тема
    bOnlineTopicPending=true;
    bLessonSelectorOpen=true;
    MenuNotice=TEXT("Проверяем учебные материалы...");
    TWeakObjectPtr<ASchoolVehiclePawn> Weak(this);
    N->GetTopic(Zone,[Weak,Zone,Variant](int32 Code,TSharedPtr<FJsonObject> O)
    {
        auto* P=Weak.Get();
        if (!P) return;
        P->bOnlineTopicPending=false;

        // проверяем формат темы и сколько вопросов и страниц пришло
        const auto* M=FindSchoolTheory(Zone);
        double Version=0, Topic=0, Passing=0;
        const TArray<TSharedPtr<FJsonValue>> *Questions=nullptr,*Sections=nullptr;
        bool Ok=Code==200 && O.IsValid() && M &&
            O->TryGetNumberField(TEXT("version"),Version) && Version==2 &&
            O->TryGetNumberField(TEXT("topic_id"),Topic) && Topic==Zone &&
            O->TryGetNumberField(TEXT("passing_score"),Passing) && Passing==4 &&
            O->TryGetArrayField(TEXT("questions"),Questions) && Questions && Questions->Num()==M->Questions.Num() &&
            O->TryGetArrayField(TEXT("sections"),Sections) && Sections && Sections->Num()==M->Pages.Num();
        // сверяем номера и тексты вопросов и вариантов ответов по порядку
        if (Ok) for (int32 I=0;I<Questions->Num();++I)
        {
            if (!(*Questions)[I].IsValid() || (*Questions)[I]->Type!=EJson::Object) { Ok=false; break; }
            auto Q=(*Questions)[I]->AsObject();
            double Num=0; FString Text;
            const TArray<TSharedPtr<FJsonValue>>* Options=nullptr;
            const auto& Local=M->Questions[I];
            if (!Q.IsValid() || !Q->TryGetNumberField(TEXT("question_no"),Num) || Num!=I+1 ||
                !Q->TryGetStringField(TEXT("question"),Text) || Text!=Local.Text ||
                !Q->TryGetArrayField(TEXT("options"),Options) || !Options || Options->Num()!=Local.Choices.Num())
            { Ok=false; break; }
            for (int32 J=0;J<Options->Num();++J)
                if (!(*Options)[J].IsValid() || (*Options)[J]->Type!=EJson::String || (*Options)[J]->AsString()!=Local.Choices[J])
                    Ok=false;
        }

        // открываем тему из игры только если она совпала с ответом сервера
        if (!Ok || !P->Theory.Open(Zone,Variant))
        {
            P->MenuNotice=Code==200 ? TEXT("Версии учебных материалов не совпадают.") : TEXT("Не удалось получить тему с сервера.");
            return;
        }

        // отмечаем что итог этой темы будет проверять сервер
        P->Theory.bServerMode=true;
        P->SelectedLessonZone=Zone;
        P->SelectedLessonVariant=Variant;
        P->MenuNotice.Reset();
        P->bLessonSelectorOpen=false;
    });
    return true;
}

// передаём ответы на теорию и ждём подтверждённый итог
bool ASchoolVehiclePawn::SubmitOnlineTheory()
{
    auto* N=Network();
    // держим только одну отправку за раз и привязываем её к учётной записи
    if (!N || Theory.bSubmitting) return false;
    if (!N->HasAccount())
    {
        Theory.ServerNotice=TEXT("Требуется повторный вход. Результат не подтверждён.");
        return false;
    }

    // запоминаем номер попытки и темы чтобы ответ не перешёл к другому тесту
    Theory.bSubmitting=true;
    Theory.ServerNotice=TEXT("Сервер проверяет ответы...");
    const FString Id=Theory.AttemptId;
    const int32 Zone=Theory.Zone;
    TWeakObjectPtr<ASchoolVehiclePawn> Weak(this);
    N->SubmitTheory(Id,Zone,Theory.Answers,[Weak,Id,Zone](int32 Code,TSharedPtr<FJsonObject> O)
    {
        auto* P=Weak.Get();
        if (!P || P->Theory.AttemptId!=Id) return;
        auto& S=P->Theory;
        S.bSubmitting=false;

        // ждём подтверждение той же попытки и проверяем оценку и порог прохождения
        double Score=0, Total=0, Version=0, Topic=0;
        FString Returned,Status;
        FGuid A,B;
        bool Passed=false;
        const TArray<TSharedPtr<FJsonValue>>* Feedback=nullptr;
        bool Ok=Code==200 && O.IsValid() &&
            O->TryGetStringField(TEXT("status"),Status) && Status==TEXT("saved") &&
            O->TryGetStringField(TEXT("attempt_id"),Returned) && FGuid::Parse(Id,A) && FGuid::Parse(Returned,B) && A==B &&
            O->TryGetNumberField(TEXT("topic_id"),Topic) && Topic==Zone &&
            O->TryGetNumberField(TEXT("version"),Version) && Version==2 &&
            O->TryGetNumberField(TEXT("score"),Score) && FMath::IsFinite(Score) && Score>=0 && Score<=5 && Score==int32(Score) &&
            O->TryGetNumberField(TEXT("total"),Total) && Total==5 &&
            O->TryGetBoolField(TEXT("passed"),Passed) && Passed==(Score>=4) &&
            O->TryGetArrayField(TEXT("feedback"),Feedback) && Feedback && Feedback->Num()==5 &&
            S.Answers.Num()==5;

        // проверяем что разбор пришёл для тех вариантов которые выбрал курсант
        TArray<bool> Correct;
        TArray<FString> Explanations;
        if (Ok) for (int32 I=0;I<5;++I)
        {
            if (!(*Feedback)[I].IsValid() || (*Feedback)[I]->Type!=EJson::Object) { Ok=false; break; }
            auto F=(*Feedback)[I]->AsObject();
            double Num=0,Selected=0; bool C=false; FString Explanation;
            if (!F.IsValid() || !F->TryGetNumberField(TEXT("question_no"),Num) || Num!=I+1 ||
                !F->TryGetNumberField(TEXT("selected_option"),Selected) || Selected!=S.Answers[I] ||
                !F->TryGetBoolField(TEXT("correct"),C) || !F->TryGetStringField(TEXT("explanation"),Explanation))
            { Ok=false; break; }
            Correct.Add(C); Explanations.Add(Explanation);
        }

        // число правильных ответов должно сходиться с итоговым баллом
        int32 Count=0; for (bool C:Correct) Count+=C;
        Ok=Ok && Count==int32(Score);
        if (!Ok)
        {
            // выбираем подсказку по связи по входу или по повторной отправке
            S.ServerNotice=Code==0 ? TEXT("Ответы сохранены в очереди. Ждём восстановления связи.") :
                Code==401 ? TEXT("Сессия истекла. Вернись в меню и войди снова (F8).") :
                FString::Printf(TEXT("Нет подтверждения результата (HTTP %d). Enter — повторить."),Code);
            return;
        }

        // показываем подтверждённый балл и пояснения к ответам
        S.ServerScore=int32(Score);
        S.ServerCorrect=MoveTemp(Correct);
        S.ServerExplanations=MoveTemp(Explanations);
        S.ServerNotice=TEXT("Результат подтверждён сервером.");
        if (auto* N=P->Network())
        {
            // после теории заново узнаём к каким упражнениям допущен курсант
            N->AcceptTheory(Zone,Passed);
            N->RefreshAccess([Weak](bool Ok)
            {
                if (auto* Pawn=Weak.Get())
                {
                    Pawn->LoadTheoryProgress();
                    if (!Ok) Pawn->Theory.ServerNotice=TEXT("Результат сохранён. Допуск пока не обновлён.");
                }
            });
        }
        // оставляем подтверждённый результат в локальной истории
        P->SaveTheoryResult();
    });
    return false;
}

