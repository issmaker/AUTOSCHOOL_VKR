// вход и выход из учётной записи в окне игры

#include "Vehicle/SchoolVehiclePawn.h"
#include "Online/SchoolNetworkSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

// берём сетевую часть из общего объекта игры
USchoolNetworkSubsystem* ASchoolVehiclePawn::Network() const
{
    const auto* World = GetWorld();
    UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
    return GI ? GI->GetSubsystem<USchoolNetworkSubsystem>() : nullptr;
}

// проверяем пользуется ли игра сервером в этом режиме
bool ASchoolVehiclePawn::OnlineMode() const
{
    return USchoolNetworkSubsystem::Enabled();
}

// собираем сообщение для меню и показываем сколько записей ждёт отправки
FString ASchoolVehiclePawn::OnlineStatus() const
{
    const auto* N = Network();
    if (!OnlineMode()) return FString();
    if (!N) return TEXT("Сервер недоступен");
    FString Status=N->Status();
    if(N->PendingCount()) Status+=FString::Printf(TEXT(" · В очереди: %d"),N->PendingCount());
    if(N->RejectedCount()) Status+=FString::Printf(TEXT(" · Отклонено: %d"),N->RejectedCount());
    return Status;
}

// строим окно входа поверх игры
void ASchoolVehiclePawn::OpenOnlineLogin()
{
    // открываем окно один раз и только у игрока на этом компьютере
    if (!OnlineMode() || OnlineLoginWidget.IsValid() || !GEngine || !GEngine->GameViewport) return;
    auto* PC = Cast<APlayerController>(Controller);
    if (!PC || !PC->IsLocalController()) return;
    bLessonSelectorOpen = true;
    MenuPage = ESchoolMenuPage::Main;

    // логин виден при вводе а пароль скрыт
    TSharedRef<SEditableTextBox> LoginBox =
        SNew(SEditableTextBox).Font(FCoreStyle::GetDefaultFontStyle("Regular",20)).Padding(FMargin(12,10))
        .HintText(FText::FromString(TEXT("Логин автошколы")));
    TSharedRef<SEditableTextBox> PassBox =
        SNew(SEditableTextBox).IsPassword(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",20)).Padding(FMargin(12,10));

    // оставляем ссылку по которой можно проверить существует ли ещё машина
    TWeakObjectPtr<ASchoolVehiclePawn> Weak(this);
    TSharedRef<SWidget> W =
        SNew(SOverlay)
        // первый слой закрывает игру фоном
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(FLinearColor(.025f,.045f,.055f,.99f))
        ]
        // второй слой держит форму по центру экрана
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(620)
            [
                SNew(SBorder)
                .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                .BorderBackgroundColor(FLinearColor(.075f,.13f,.16f,1))
                .Padding(40)
                [
                    // в колонке идут заголовки поля и кнопка входа
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
                    [
                        SNew(STextBlock).Text(FText::FromString(TEXT("АВТОШКОЛА")))
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold",36))
                        .ColorAndOpacity(FLinearColor(.33f,.83f,.73f,1))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)
                    [
                        SNew(STextBlock).Text(FText::FromString(TEXT("Вход курсанта")))
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold",26))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Логин"))).Font(FCoreStyle::GetDefaultFontStyle("Regular",18)) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,16)
                    [
                        LoginBox
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Пароль"))).Font(FCoreStyle::GetDefaultFontStyle("Regular",18)) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)
                    [
                        PassBox
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SButton)
                        .HAlign(HAlign_Center)
                        .ContentPadding(FMargin(12,14))
                        .ButtonColorAndOpacity(FLinearColor(.14f,.47f,.40f,1))
                        // пока идёт запрос второй раз нажать кнопку нельзя
                        .IsEnabled_Lambda([Weak]()
                        {
                            auto* P=Weak.Get();
                            return P && P->Network() && !P->Network()->Busy();
                        })
                        .OnClicked_Lambda([Weak,LoginBox,PassBox]()
                        {
                            auto* P=Weak.Get();
                            if (!P || !P->Network()) return FReply::Handled();
                            // у логина убираем пробелы по краям а пароль читаем как ввели
                            const FString User=LoginBox->GetText().ToString().TrimStartAndEnd();
                            const FString Password=PassBox->GetText().ToString();
                            // после чтения очищаем поле пароля и старую подсказку
                            PassBox->SetText(FText::GetEmpty());
                            P->MenuNotice.Reset();
                            if (User.IsEmpty() || Password.IsEmpty())
                            {
                                P->MenuNotice=TEXT("Введи логин и пароль.");
                                return FReply::Handled();
                            }
                            // продолжаем вход только если сервер его подтвердил
                            P->Network()->Login(User,Password,[Weak](bool Ok)
                            {
                                if (auto* Pawn=Weak.Get(); Pawn && Ok)
                                    Pawn->OnlineLoginAccepted();
                            });
                            return FReply::Handled();
                        })
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("Войти")))
                            .Font(FCoreStyle::GetDefaultFontStyle("Bold",20))
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,16,0,0)
                    [
                        // сначала показываем подсказку меню потом ответ сетевой части
                        SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",16))
                        .Text_Lambda([Weak]()
                        {
                            const auto* P=Weak.Get();
                            const FString Status=P ? (P->MenuNotice.IsEmpty() ? P->OnlineStatus() : P->MenuNotice) : FString();
                            return FText::FromString(Status.IsEmpty() ? TEXT("Введи учётные данные, выданные автошколой.") : Status);
                        })
                    ]
                ]
            ]
        ];
    OnlineLoginWidget=W;
    GEngine->GameViewport->AddViewportWidgetContent(W,100);
    // направляем ввод в форму и сразу ставим курсор в поле логина
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(LoginBox);
    PC->SetInputMode(Mode);
    PC->bShowMouseCursor=true;
}

// убираем форму и возвращаем управление игрой
void ASchoolVehiclePawn::CloseOnlineLogin()
{
    if (!OnlineLoginWidget.IsValid()) return;
    if (GEngine && GEngine->GameViewport)
        GEngine->GameViewport->RemoveViewportWidgetContent(OnlineLoginWidget.ToSharedRef());
    OnlineLoginWidget.Reset();
    if (auto* PC=Cast<APlayerController>(Controller))
    {
        PC->SetInputMode(FInputModeGameOnly());
        PC->bShowMouseCursor=false;
    }
}

// готовим профиль после того как сервер подтвердил вход и прислал доступ
void ASchoolVehiclePawn::OnlineLoginAccepted()
{
    auto* N=Network();
    if (!N || !N->AccessReady()) return;

    // открываем папку этой учётной записи или создаём профиль при первом входе
    Student=FSchoolStudentProfile();
    if (!Student.LoadOrCreate(StudentStorageRoot()))
    {
        N->Logout();
        MenuNotice=TEXT("Не удалось открыть папку профиля.");
        return;
    }

    // имя и номер курсанта берём из ответа сервера
    Student.Id=N->Account();
    Student.Name=N->Name();
    Student.bServerAccount=true;
    SeenHistoryRevision=-1;
    if (!Student.SavePreferences(StudentStorageRoot()))
    {
        Student=FSchoolStudentProfile();
        N->Logout();
        MenuNotice=TEXT("Не удалось записать профиль.");
        return;
    }

    // применяем громкость и показываем меню с данными нового профиля
    VehicleAudioVolume=Student.Volume;
    bHasDrivingSession=false;
    RefreshStudent();
    OpenMainMenu();
    CloseOnlineLogin();
}

// выходим из учётной записи и снова показываем форму входа
void ASchoolVehiclePawn::OnlineLogout()
{
    auto* N=Network();
    // ждём пока закончится загрузка темы или отправка ответов
    if (!N || bOnlineTopicPending || Theory.bSubmitting) return;

    // завершённый заезд сначала сохраняем чтобы его итог не потерялся
    SaveLessonResult();
    if (Lesson.IsFinished() && !Lesson.Saved)
    {
        MenuNotice=TEXT("Сначала сохрани текущий результат.");
        return;
    }

    // закрываем зачёт и теорию и возвращаем машину в свободный режим
    bFullCourse=false;
    bFullCourseFinished=false;
    Theory=FSchoolTheorySession();
    if(!SelectTrainingZone(1,1))
    {
        MenuNotice=TEXT("Не удалось безопасно завершить текущую сессию.");
        return;
    }

    // оставляем машину на ручнике с нейтральной передачей и выключенным двигателем
    bParkingBrakeLatched=true;
    ParkingBrakeAmount=1.f;
    Gear=0;
    bIgnition=bEngineRunning=false;
    bHasDrivingSession=false;

    // очищаем активный профиль чтобы следующий курсант не увидел чужой прогресс
    N->Logout();
    Student=FSchoolStudentProfile();
    PassedTheory.Reset();
    OpenMainMenu();
    OpenOnlineLogin();
}

