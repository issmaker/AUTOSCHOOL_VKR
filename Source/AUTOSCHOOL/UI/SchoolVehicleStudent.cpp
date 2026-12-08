// главное меню и местный профиль курсанта
#include "Vehicle/SchoolVehiclePawn.h"
#include "UI/SchoolMainMenu.h"
#include "SchoolDevelopment.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMisc.h"

FString ASchoolVehiclePawn::StudentStorageRoot() const
{
    // автоматические тесты никогда не добавляют результаты в историю курсанта
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryIntegration")))
        return FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/QATheoryProfile");
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolStudentIntegration")))
        return FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/QAStudentProfile");
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolVehicleSettingsTest")))
        return FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/QAVehicleSettingsProfile");
    if (FParse::Param(SchoolDevelopmentCommandLine(), TEXT("SchoolTheoryUpgradeTest")))
        return FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/QAUpgradeProfile");
    if (OnlineMode())
        if (const auto* N = Network())
            return N->StorageRoot();
    return FPaths::ProjectSavedDir();
}

void ASchoolVehiclePawn::RefreshStudent()
{
    if (OnlineMode())
    {
        if (!Student.bServerAccount) { Student.History.Reset(); return; }
        LoadTheoryProgress();
    }
    Student.Refresh(StudentStorageRoot());
}

void ASchoolVehiclePawn::OpenMainMenu()
{
    RefreshStudent();
    MenuPage = ESchoolMenuPage::Main;
    bLessonSelectorOpen = true;
    MainMenuSelection = 0;
    MenuNotice.Reset();
}

bool ASchoolVehiclePawn::ActivateMainMenuItem()
{
    MenuNotice.Reset();
    switch (static_cast<ESchoolHomeItem>(MainMenuSelection))
    {
    case ESchoolHomeItem::Lessons:
        MenuPage = ESchoolMenuPage::Lessons;
        SelectedLessonZone = Student.NextZone(PassedTheory);
        SelectedLessonVariant = 1;
        break;
    case ESchoolHomeItem::Progress:
        RefreshStudent();
        MenuPage = ESchoolMenuPage::Progress;
        break;
    case ESchoolHomeItem::History:
        RefreshStudent();
        HistorySelection = 0;
        HistoryErrorPage = 0;
        MenuPage = ESchoolMenuPage::History;
        break;
    case ESchoolHomeItem::FreePractice:
        return RequestLessonStart(1, 1);
    case ESchoolHomeItem::Settings:
        SettingsSelection = 0;
        MenuPage = ESchoolMenuPage::Settings;
        break;
    case ESchoolHomeItem::Controls:
        MenuPage = ESchoolMenuPage::Controls;
        break;
    case ESchoolHomeItem::Exit:
        SaveLessonResult();
        if (Lesson.IsFinished() && !Lesson.Saved)
        {
            MenuNotice=TEXT("Не удалось сохранить результат. Проверь диск.");
            return false;
        }
        FPlatformMisc::RequestExit(false);
        break;
    default:
        return false;
    }
    return true;
}
