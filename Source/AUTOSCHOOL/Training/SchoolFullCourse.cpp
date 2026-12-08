// храним этапы курса и отправляем результаты на сервер

#include "Vehicle/SchoolVehiclePawn.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"

namespace
{
// порядок упражнений в зачёте
constexpr int32 CourseZones[] = {2, 3, 10, 11, 4, 5, 6, 8, 9, 7};
}

// допуск и запуск зачёта
bool ASchoolVehiclePawn::BeginFullCourse()
{
    if (!CourseRules || !CourseRules->FindRoad(10) || !CourseRules->FindRoad(11))
        return false;

    if (OnlineMode() && (!Network() || !Network()->ExtendedReady() || !Network()->Allows(12)))
    {
        MenuNotice = TEXT("Зачёт пока недоступен: проверь допуск и обновление сервера.");
        return false;
    }

    SaveLessonResult();
    if (Lesson.IsFinished() && !Lesson.Saved)
    {
        MenuNotice = TEXT("Сначала сохрани текущую попытку.");
        return false;
    }

    // готовим состояние нового зачёта
    bFullCourse = true;
    bFullCourseFinished = false;
    CourseIndex = CourseGrade = CoursePenalty = 0;
    NextCourseAdvanceAt = 0;
    CourseGrades.Reset();
    CourseAttempts.Reset();
    CourseRunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);

    if (SelectTrainingZone(CourseZones[0], 1, true))
        return true;
    bFullCourse = false;
    return false;
}

// учёт результата одного упражнения
bool ASchoolVehiclePawn::RecordFullCourseStep()
{
    if (CourseIndex < 0 || CourseIndex >= UE_ARRAY_COUNT(CourseZones) || !Lesson.IsFinished() ||
        !Lesson.Saved || !Lesson.bPractice || Lesson.bSystemsOff || Lesson.Zone != CourseZones[CourseIndex] ||
        Lesson.AttemptId.IsEmpty() || Lesson.CourseRunId != CourseRunId || Lesson.CourseStep != CourseIndex + 1)
        return false;
    if (CourseAttempts.Num() == CourseIndex + 1)
        return CourseAttempts.Last() == Lesson.AttemptId && CourseGrades.Num() == CourseAttempts.Num();
    if (CourseAttempts.Num() != CourseIndex || CourseGrades.Num() != CourseIndex ||
        CourseAttempts.Contains(Lesson.AttemptId))
        return false;

    CourseAttempts.Add(Lesson.AttemptId);
    CourseGrades.Add(Lesson.Grade());
    CoursePenalty += Lesson.Penalty;
    return true;
}

// переход между упражнениями и сохранение итога
void ASchoolVehiclePawn::AdvanceFullCourse()
{
    if (!bFullCourse || bFullCourseFinished || !Lesson.IsFinished() || !Lesson.Saved)
        return;

    const double Now = FPlatformTime::Seconds();
    if (Now < NextCourseAdvanceAt)
        return;
    NextCourseAdvanceAt = Now + 1;

    if (!RecordFullCourseStep())
    {
        MenuNotice = TEXT("Нарушена последовательность зачёта. Результат сохранён.");
        return;
    }

    // открываем следующее упражнение после сохранения оценки
    if (CourseIndex + 1 < UE_ARRAY_COUNT(CourseZones))
    {
        const int32 Previous = CourseIndex;
        ++CourseIndex;
        if (!SelectTrainingZone(CourseZones[CourseIndex], 1, true))
        {
            CourseIndex = Previous;
            ApplyMenuControlHold(true);
            if (MenuNotice.IsEmpty())
                MenuNotice = TEXT("Ожидаем доступность следующего задания.");
        }
        else
            MenuNotice.Reset();
        return;
    }

    // считаем общую оценку и собираем результат зачёта
    int32 Sum = 0;
    for (int32 G : CourseGrades)
        Sum += G;
    CourseGrade = FMath::RoundToInt(float(Sum) / CourseGrades.Num());

    auto Result = MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("course_id"), CourseRunId);
    Result->SetStringField(TEXT("student_id"), Student.Id);
    Result->SetStringField(TEXT("profile_scope"), OnlineMode() ? TEXT("server") : TEXT("local"));
    Result->SetStringField(TEXT("finished_utc"), FDateTime::UtcNow().ToIso8601());
    Result->SetNumberField(TEXT("grade"), CourseGrade);
    Result->SetNumberField(TEXT("penalty"), CoursePenalty);
    Result->SetNumberField(TEXT("completed_tasks"), CourseGrades.Num());
    if (OnlineMode())
        Result->SetNumberField(TEXT("course_context_version"), 1);
    TArray<TSharedPtr<FJsonValue>> Attempts;
    for (const FString& Id : CourseAttempts)
        Attempts.Add(MakeShared<FJsonValueString>(Id));
    Result->SetArrayField(TEXT("attempt_ids"), Attempts);

    // сохраняем итог на диск и ставим его в очередь
    FString Json;
    FJsonSerializer::Serialize(Result, TJsonWriterFactory<>::Create(&Json));
    const FString Dir = StudentStorageRoot() / TEXT("CourseResults");
    IFileManager::Get().MakeDirectory(*Dir, true);
    const FString Path = Dir / (CourseRunId + TEXT(".json")), Temp = Path + TEXT(".tmp");
    bool Saved = FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
                 IFileManager::Get().Move(*Path, *Temp, true, true);
    if (Saved && OnlineMode())
        Saved = Network() && Network()->QueueCourse(Result);
    if (!Saved)
    {
        MenuNotice = TEXT("Не удалось сохранить зачёт. Повторяем запись.");
        UE_LOG(LogTemp, Error, TEXT("SCHOOL_COURSE_SAVE_FAILED"));
        return;
    }
    bFullCourseFinished = true;
    MenuNotice.Reset();
    RefreshStudent();
}

// автоматические проверки зачёта
void ASchoolVehiclePawn::RunCourseContextUnits()
{
    int32 Tests=0,Failures=0;
    auto Check=[&](bool Ok,const TCHAR* Name)
    {
        ++Tests;
        if(!Ok) ++Failures;
        UE_LOG(LogTemp,Display,TEXT("SCHOOL_COURSE_CONTEXT %s %s"),Name,Ok?TEXT("PASS"):TEXT("FAIL"));
    };
    const FString Run=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const FString Pair=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    auto L=MakeShared<FJsonObject>();
    TSharedPtr<FJsonObject> C;
    Check(USchoolNetworkSubsystem::BuildPracticeContext(*L,C) && !C.IsValid(),TEXT("legacy_payload_unchanged"));
    L->SetNumberField(TEXT("practice_context_version"),1);
    L->SetNumberField(TEXT("lesson_id"),2);
    L->SetStringField(TEXT("course_id"),Run);
    L->SetNumberField(TEXT("course_step"),1);
    Check(USchoolNetworkSubsystem::BuildPracticeContext(*L,C) && C.IsValid(),TEXT("valid_course_step"));
    L->SetNumberField(TEXT("course_step"),2);
    Check(!USchoolNetworkSubsystem::BuildPracticeContext(*L,C),TEXT("wrong_course_step"));
    L->RemoveField(TEXT("course_id")); L->RemoveField(TEXT("course_step"));
    L->SetNumberField(TEXT("lesson_id"),8);
    L->SetBoolField(TEXT("systems_off"),true);
    L->SetStringField(TEXT("assisted_attempt_id"),Pair);
    for(const TCHAR* K:{TEXT("entry_speed_kmh"),TEXT("peak_beta_deg"),TEXT("peak_yaw_rad_s"),
        TEXT("max_deviation_cm"),TEXT("peak_steering_input"),TEXT("esc_seconds"),TEXT("abs_seconds"),
        TEXT("tcs_seconds"),TEXT("wet_seconds"),TEXT("impulse_ns"),TEXT("recovery_seconds"),TEXT("lap_degrees")})
        L->SetNumberField(K,0);
    for(const TCHAR* K:{TEXT("rear_impulse_applied"),TEXT("recovered"),TEXT("gate_passed")})
        L->SetBoolField(K,false);
    Check(USchoolNetworkSubsystem::BuildPracticeContext(*L,C) && C.IsValid() &&
        C->HasField(TEXT("metrics")) && C->HasField(TEXT("assisted_attempt_id")),TEXT("emergency_link_serialized"));
    L->RemoveField(TEXT("assisted_attempt_id"));
    Check(!USchoolNetworkSubsystem::BuildPracticeContext(*L,C),TEXT("missing_baseline"));
    L->SetBoolField(TEXT("systems_off"),false);
    Check(USchoolNetworkSubsystem::BuildPracticeContext(*L,C),TEXT("assisted_run"));
    L->SetNumberField(TEXT("peak_beta_deg"),-1);
    Check(!USchoolNetworkSubsystem::BuildPracticeContext(*L,C),TEXT("negative_metric"));
    L->RemoveField(TEXT("peak_beta_deg"));
    Check(!USchoolNetworkSubsystem::BuildPracticeContext(*L,C),TEXT("missing_metric"));

    bFullCourse=true; bFullCourseFinished=false; CourseRunId=Run;
    CourseIndex=CoursePenalty=0; CourseGrades.Reset(); CourseAttempts.Reset();
    for(int32 I=0;I<10;++I)
    {
        CourseIndex=I;
        Lesson.Begin(CourseZones[I]);
        Lesson.bPractice=true; Lesson.Saved=true;
        Lesson.CourseRunId=Run; Lesson.CourseStep=I+1;
        Lesson.Phase=ESchoolLessonPhase::Finished;
        Lesson.Penalty=I<5?10:0;
        Check(RecordFullCourseStep(),TEXT("record_ordered_step"));
        int32 OldPenalty=CoursePenalty;
        Check(RecordFullCourseStep() && CoursePenalty==OldPenalty && CourseAttempts.Num()==I+1,
              TEXT("retry_step_idempotent"));
    }
    Check(CourseAttempts.Num()==10 && CoursePenalty==50,TEXT("ten_steps_total"));
    Lesson.AttemptId=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    Check(!RecordFullCourseStep(),TEXT("completed_slot_conflict"));
    auto Result=MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("course_id"),Run);
    Result->SetNumberField(TEXT("course_context_version"),1);
    Result->SetNumberField(TEXT("completed_tasks"),10);
    TArray<TSharedPtr<FJsonValue>> A;
    for(const FString& Id:CourseAttempts) A.Add(MakeShared<FJsonValueString>(Id));
    Result->SetArrayField(TEXT("attempt_ids"),A);
    Check(USchoolNetworkSubsystem::BuildCoursePayload(*Result,C) && C.IsValid() && C->Values.Num()==2,
          TEXT("minimal_course_payload"));
    A[9]=A[0];
    Result->SetArrayField(TEXT("attempt_ids"),A);
    Check(!USchoolNetworkSubsystem::BuildCoursePayload(*Result,C),TEXT("duplicate_attempt_rejected"));
    const FString Dir=FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage34");
    IFileManager::Get().MakeDirectory(*Dir,true);
    const FString Report=FString::Printf(TEXT("{\"status\":\"%s\",\"tests\":%d,\"failed\":%d}\n"),
        Failures?TEXT("FAIL"):TEXT("PASS"),Tests,Failures);
    FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("CourseContextReport.json")));
    UE_LOG(LogTemp,Display,TEXT("SCHOOL_COURSE_CONTEXT_REPORT %s"),*Report);
    // при завершении теста пропускаем запись пробной попытки
    Lesson.Begin(1); bFullCourse=false;
    FPlatformMisc::RequestExit(false);
}


void ASchoolVehiclePawn::RunCourseRecoveryUnits()
{
#if WITH_EDITOR
    const FString Dir=FPaths::ProjectDir()/TEXT("Verification/Vehicle/Stage36");
    const FString Root=Dir/TEXT("QARecoveryUnits")/FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const FString OwnerId=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    int32 Tests=0,Failures=0,Created=0,Conflicts=0;
    auto Check=[&](bool Ok,const TCHAR* Label)
    {
        ++Tests;
        if(!Ok) ++Failures;
        UE_LOG(LogTemp,Display,TEXT("SCHOOL_COURSE_RECOVERY %s %s"),Label,Ok?TEXT("PASS"):TEXT("FAIL"));
    };
    auto Write=[](const FString& File,const TSharedRef<FJsonObject>& O)
    {
        FString Text;
        FJsonSerializer::Serialize(O,TJsonWriterFactory<>::Create(&Text));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
        return FFileHelper::SaveStringToFile(Text,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    };
    auto MakeRow=[&](const FString& Course,int32 Step)
    {
        const int32 Zone=CourseZones[Step-1],Penalty=Step<=5?10:0;
        auto O=MakeShared<FJsonObject>();
        O->SetStringField(TEXT("attempt_id"),FGuid::NewGuid().ToString(EGuidFormats::Digits));
        O->SetStringField(TEXT("student_id"),OwnerId);
        O->SetStringField(TEXT("profile_scope"),TEXT("server"));
        O->SetStringField(TEXT("course_id"),Course);
        O->SetNumberField(TEXT("course_step"),Step);
        O->SetNumberField(TEXT("lesson_id"),Zone);
        O->SetNumberField(TEXT("variant"),1);
        O->SetStringField(TEXT("mode"),TEXT("practice"));
        O->SetBoolField(TEXT("completed"),true);
        O->SetNumberField(TEXT("grade"),Penalty?4:5);
        O->SetNumberField(TEXT("penalty"),Penalty);
        O->SetNumberField(TEXT("duration_s"),40);
        O->SetNumberField(TEXT("practice_context_version"),1);
        O->SetStringField(TEXT("finished_utc"),FDateTime::UtcNow().ToIso8601());
        TArray<TSharedPtr<FJsonValue>> E;
        if(Penalty)
        {
            auto V=MakeShared<FJsonObject>();
            V->SetStringField(TEXT("code"),TEXT("belt"));
            V->SetStringField(TEXT("message"),TEXT("QA only"));
            V->SetNumberField(TEXT("points"),10);
            V->SetNumberField(TEXT("time_s"),1);
            E.Add(MakeShared<FJsonValueObject>(V));
        }
        O->SetArrayField(TEXT("errors"),E);
        if(Zone>=7 && Zone<=9)
        {
            O->SetBoolField(TEXT("systems_off"),false);
            for(const TCHAR* K:{TEXT("entry_speed_kmh"),TEXT("peak_beta_deg"),TEXT("peak_yaw_rad_s"),
                TEXT("max_deviation_cm"),TEXT("peak_steering_input"),TEXT("esc_seconds"),TEXT("abs_seconds"),
                TEXT("tcs_seconds"),TEXT("wet_seconds"),TEXT("impulse_ns"),TEXT("recovery_seconds"),TEXT("lap_degrees")})
                O->SetNumberField(K,0);
            for(const TCHAR* K:{TEXT("rear_impulse_applied"),TEXT("recovered"),TEXT("gate_passed")})
                O->SetBoolField(K,false);
        }
        return O;
    };
    auto NewRun=[](){return FGuid::NewGuid().ToString(EGuidFormats::Digits);};
    auto Summary=[&](const FString& Id){return Root/TEXT("CourseResults")/(Id+TEXT(".json"));};
    auto Rebuild=[&](){return USchoolNetworkSubsystem::RebuildCompletedCourses(Root,OwnerId,Created,Conflicts);};
    const FString Local=Root/TEXT("LessonResults");
    const FString Complete=NewRun(),Partial=NewRun(),Conflict=NewRun(),Foreign=NewRun(),Invalid=NewRun();
    const FString Legacy=NewRun(),Already=NewRun(),WrongZone=NewRun(),Repeated=NewRun(),Incomplete=NewRun();
    bool Fixtures=true;
    for(const FString& Run:{Complete,Partial,Conflict,Foreign,Invalid,Legacy,Already,WrongZone,Repeated,Incomplete})
    {
        FString FirstId;
        for(int32 Step=1;Step<=10;++Step)
        {
            if(Run==Partial && Step==10) continue;
            auto O=MakeRow(Run,Step);
            if(Step==1) FirstId=O->GetStringField(TEXT("attempt_id"));
            if(Run==Foreign) O->SetStringField(TEXT("student_id"),NewRun());
            if(Run==Legacy) O->RemoveField(TEXT("practice_context_version"));
            if(Run==Invalid && Step==4) O->SetNumberField(TEXT("penalty"),20);
            if(Run==WrongZone && Step==5) O->SetNumberField(TEXT("lesson_id"),3);
            if(Run==Repeated && Step==10) O->SetStringField(TEXT("attempt_id"),FirstId);
            if(Run==Incomplete && Step==10) O->SetBoolField(TEXT("completed"),false);
            Fixtures=Write(Local/(Run+TEXT("_")+FString::FromInt(Step)+TEXT(".json")),O)&&Fixtures;
            if(Run==Complete && Step==3)
                Fixtures=Write(Local/TEXT("identical_duplicate.json"),O)&&Fixtures;
        }
    }
    Fixtures=Write(Local/TEXT("conflicting_step.json"),MakeRow(Conflict,4))&&Fixtures;
    auto Existing=MakeShared<FJsonObject>();
    Existing->SetStringField(TEXT("marker"),TEXT("untouched"));
    Fixtures=Write(Summary(Already),Existing)&&Fixtures;
    Check(Fixtures,TEXT("isolated_fixtures_written"));
    Check(Rebuild() && Created==1 && Conflicts==4,TEXT("only_unambiguous_complete_run_restored"));
    Check(IFileManager::Get().FileExists(*Summary(Complete)),TEXT("summary_recovered"));
    FString Text;TSharedPtr<FJsonObject> R;
    const bool Read=FFileHelper::LoadFileToString(Text,*Summary(Complete)) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),R) && R.IsValid();
    Check(Read && R->GetNumberField(TEXT("grade"))==5 && R->GetNumberField(TEXT("penalty"))==50,
          TEXT("round_half_up_and_penalty"));
    TSharedPtr<FJsonObject> B;
    Check(Read && USchoolNetworkSubsystem::BuildCoursePayload(*R,B),TEXT("recovered_payload_valid"));
    for(const FString& Run:{Partial,Conflict,Foreign,Invalid,Legacy,WrongZone,Repeated,Incomplete})
        Check(!IFileManager::Get().FileExists(*Summary(Run)),TEXT("invalid_or_partial_not_promoted"));
    FString Before,After;
    FFileHelper::LoadFileToString(Before,*Summary(Already));
    Check(Before.Contains(TEXT("untouched")),TEXT("existing_summary_preserved"));
    Check(Rebuild() && Created==0 && Conflicts==4,TEXT("rebuild_idempotent"));
    FFileHelper::LoadFileToString(After,*Summary(Already));
    Check(Before==After,TEXT("existing_bytes_unchanged"));
    const FString Report=FString::Printf(TEXT("{\"status\":\"%s\",\"tests\":%d,\"failed\":%d}\n"),
        Failures?TEXT("FAIL"):TEXT("PASS"),Tests,Failures);
    FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("CourseRecoveryUnitReport.json")));
    UE_LOG(LogTemp,Display,TEXT("SCHOOL_COURSE_RECOVERY_REPORT %s"),*Report);
    Lesson.Begin(1);bFullCourse=false;
    FPlatformMisc::RequestExit(false);
#endif
}
