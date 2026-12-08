// профиль курсанта и история занятий

#pragma once

#include "CoreMinimal.h"

// какой раздел меню сейчас открыт
enum class ESchoolMenuPage : uint8
{
    Lessons,
    Main,
    Progress,
    History,
    Settings,
    Controls,
    Profile,
    Vehicle
};

// какой результат я читаю из истории
enum class ESchoolRecordKind : uint8
{
    Theory,
    Training,
    Practice,
    Course
};

// что нужно запомнить об одной попытке для списка в меню
struct FSchoolStudentRecord
{
    // номер попытки и связанного заезда нужны для сравнения и поиска дублей
    ESchoolRecordKind Kind = ESchoolRecordKind::Theory;
    FString Id, Date, Title, AssistedAttemptId;
    int32 Zone = 0, Variant = 1;

    // оценка урока или число правильных ответов по теории
    int32 Score = 0, Total = 5, Penalty = 0;
    float Duration = 0.f;

    // отдельно храню факт окончания и факт сдачи
    bool Completed = false, Passed = false, Legacy = false, SystemsOff = false, RemoteSummary = false;
    TArray<FString> Errors;
    bool CourseUnconfirmed = false;

    // подпись попытки в меню
    FString KindName() const;
};

// настройки для свободной практики
struct FSchoolVehiclePreferences
{
    static constexpr int32 PaintRow = 7;
    static constexpr int32 ResetRow = 8;
    static constexpr int32 RowCount = 9;

    int32 Paint = 0;
    int32 Drive = 1; // ноль это передний привод один задний два полный
    // помощники машины
    bool ABS = true;
    bool ESC = true;
    bool TCS = true;
    bool SteeringAssist = false;

    // обратная связь геймпада
    bool Rumble = true;
    bool Triggers = true;
};

// настройки и история того курсанта который сейчас выбран
struct FSchoolStudentProfile
{
    // номер и имя профиля и откуда берутся его результаты
    FString Id;
    FString Name = TEXT("Локальный курсант");
    bool Ready = false;
    bool bServerAccount = false;

    // настройки которые курсант может поменять в меню
    float Volume = .60f;
    FSchoolVehiclePreferences Vehicle;

    // когда создан профиль и какие попытки прочитаны с диска
    FString CreatedUtc;
    TArray<FSchoolStudentRecord> History;

    // папку сохранения даёт вызывающий код и у тестов она отдельная
    bool LoadOrCreate(const FString& Root);
    bool SavePreferences(const FString& Root) const;

    // историю читаем только для своего курсанта
    bool Accepts(const FString& StudentId) const;
    void Refresh(const FString& Root);

    // собираю показатели для прогресса и предлагаю следующий урок
    int32 BestTheory(int32 Zone) const;
    int32 BestPractice(int32 Zone) const;
    bool TrainingDone(int32 Zone) const;
    int32 CompletedPracticeCount() const;
    int32 NextZone(const TMap<int32, FString>& PassedTheory) const;
};
