// проверяем новые темы и тишину в меню на тестовых данных
#include "Vehicle/SchoolVehiclePawn.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

void ASchoolVehiclePawn::RunTheoryUpgradeTest()
{
    bool Before = Student.Ready && bLessonSelectorOpen && Student.NextZone(PassedTheory) == 13;
    // имитируем работающий мотор и проверяем громкость при переходе в меню
    bEngineRunning = true;
    EngineRPM = 2300;
    Throttle = .5f;
    TurnSignal = -1;
    bLessonSelectorOpen = false;
    for (int I = 0; I < 90; ++I)
        UpdateVehicleAudio(1.f / 60.f);
    bool Sound = false;
    for (float G : AudioState.Gain)
        Sound |= G > .001f;
    bLessonSelectorOpen = true;
    UpdateVehicleAudio(1.f / 60.f);
    bool MenuSilent = AudioState.Events == 0;
    for (float G : AudioState.Gain)
        MenuSilent &= G == 0;
    const FString Id = Lesson.AttemptId;
    bool Both = true, NoDriving = true;
    for (int32 Zone : {13, 14})
    {
        Both &= RequestLessonStart(Zone, 1) && Theory.bOpen;
        UpdateVehicleAudio(1.f / 60.f);
        for (float G : AudioState.Gain)
            MenuSilent &= G == 0;
        const auto* M = FindSchoolTheory(Zone);
        if (!M || !Theory.bOpen)
        {
            Both = false;
            break;
        }
        for (int I = 0; I < M->Pages.Num(); ++I)
            Theory.Confirm();
        for (const auto& Q : M->Questions)
        {
            Theory.Selected = Q.Correct;
            Theory.Confirm();
            Theory.Confirm();
        }
        ConfirmTheory();
        Both &= PassedTheory.Contains(Zone) && !Theory.bOpen && bLessonSelectorOpen;
        NoDriving &= Lesson.AttemptId == Id && !Lesson.IsGraded();
    }
    LoadTheoryProgress();
    const bool Reload = PassedTheory.Contains(13) && PassedTheory.Contains(14);
    const bool Next = Student.NextZone(PassedTheory) == 2;
    const bool Pass = Before && Sound && MenuSilent && Both && NoDriving && Reload && Next;
    const FString Report = FString::Printf(
        TEXT(
            "{\"status\":\"%s\",\"foundations_first\":%d,\"driving_sound\":%d,\"menu_and_theory_silent\":%d,\"both_themes\":%d,\"no_driving_reset\":%d,\"reload\":%d,\"next_driving\":%d}\n"),
        Pass ? TEXT("PASS") : TEXT("FAIL"), Before, Sound, MenuSilent, Both, NoDriving, Reload, Next);
    FFileHelper::SaveStringToFile(
        Report, *(FPaths::ProjectDir() / TEXT("Verification/Vehicle/Stage29/TheoryUpgradeReport.json")));
    UE_LOG(LogTemp, Display, TEXT("SCHOOL_THEORY_UPGRADE %s"), *Report);
    FPlatformMisc::RequestExit(false);
}
