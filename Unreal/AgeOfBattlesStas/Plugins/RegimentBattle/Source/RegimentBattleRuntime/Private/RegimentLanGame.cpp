#include "RegimentLanGame.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "IPAddress.h"
#include "Misc/Parse.h"
#include "RegimentLanRules.h"
#include "RegimentOnlineSession.h"
#include "SocketSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RegimentLan"
DEFINE_LOG_CATEGORY_STATIC(LogRegimentLan, Log, All);

namespace
{
constexpr TCHAR RegimentFieldMap[] = TEXT("/Game/Battle/Maps/RegimentField");
constexpr TCHAR RoomFull[] = TEXT("Room full");
constexpr double JoinTimeoutSeconds = 12.0;
constexpr float PeerTimeoutSeconds = 10.0f;

bool IsRegimentField(const UWorld& World)
{
    return UWorld::RemovePIEPrefix(World.GetOutermost()->GetName()) == RegimentFieldMap;
}
}

ARegimentLanGameMode::ARegimentLanGameMode()
{
    DefaultPawnClass = nullptr;
}

bool ARegimentLanGameMode::CheckCapacity(FString& ErrorMessage)
{
    if (RegimentLan::CanAdmitPlayer(GetNumPlayers() + GetNumSpectators()))
        return true;
    ErrorMessage = RoomFull;
    UE_LOG(LogRegimentLan, Log, TEXT("LAN trial rejected: %s"), RoomFull);
    return false;
}

void ARegimentLanGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId,
    FString& ErrorMessage)
{
    if (!RegimentAuth::CanPlay())
        ErrorMessage = TEXT("Host admission required");
    else if (CheckCapacity(ErrorMessage))
        Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
}

APlayerController* ARegimentLanGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
    const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
    if (Cast<UNetConnection>(NewPlayer) && !RegimentAuth::CanPlay())
    {
        ErrorMessage = TEXT("Host admission required");
        return nullptr;
    }

    // Two network handshakes can both clear PreLogin before either spawns a controller.
    if (!CheckCapacity(ErrorMessage))
        return nullptr;
    return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
}

void URegimentLanGameInstance::Init()
{
    Super::Init();
    FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &URegimentLanGameInstance::OnMapLoaded);
    GEngine->OnNetworkFailure().AddUObject(this, &URegimentLanGameInstance::OnNetworkFailure);
    GEngine->OnTravelFailure().AddUObject(this, &URegimentLanGameInstance::OnTravelFailure);
    RoomTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &URegimentLanGameInstance::UpdateRoom), 0.2f);
}

void URegimentLanGameInstance::Shutdown()
{
    FTSTicker::RemoveTicker(RoomTicker);
    FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
    GEngine->OnNetworkFailure().RemoveAll(this);
    GEngine->OnTravelFailure().RemoveAll(this);
    RemovePanel();
    Super::Shutdown();
}

AGameModeBase* URegimentLanGameInstance::CreateGameModeForURL(FURL InURL, UWorld* InWorld)
{
    if (InWorld && IsRegimentField(*InWorld) && InURL.HasOption(TEXT("listen")))
        InURL.AddOption(*FString::Printf(TEXT("game=%s"), *ARegimentLanGameMode::StaticClass()->GetPathName()));
    return Super::CreateGameModeForURL(MoveTemp(InURL), InWorld);
}

#if WITH_EDITOR && UE_ALLOW_EXEC_COMMANDS
bool URegimentLanGameInstance::Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Out)
{
    if (FParse::Command(&Cmd, TEXT("LanTrialHost")))
    {
        OpenLanMenu();
        Host();
        return true;
    }
    if (FParse::Command(&Cmd, TEXT("LanTrialJoin")))
    {
        OpenLanMenu();
        Join(FText::FromString(Cmd));
        return true;
    }
    if (FParse::Command(&Cmd, TEXT("LanTrialLeave")))
    {
        Leave();
        return true;
    }
    return Super::Exec(InWorld, Cmd, Out);
}
#endif

void URegimentLanGameInstance::OpenLanMenu()
{
    if (!RegimentAuth::CanPlay() || Screen != EScreen::Closed || !GetWorld() || GetWorld()->GetNetMode() != NM_Standalone)
        return;
    Message = FText::GetEmpty();
    Screen = EScreen::Menu;
    if (FSlateApplication::IsInitialized())
        MenuFocus = FSlateApplication::Get().GetKeyboardFocusedWidget();
    ShowPanel();
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetKeyboardFocus(PanelFocus.Pin());
}

void URegimentLanGameInstance::Host()
{
    if (!RegimentAuth::CanPlay() || Screen != EScreen::Menu || !GetWorld())
        return;
    Message = FText::GetEmpty();
    Screen = EScreen::Hosting;
    GEngine->SetClientTravel(GetWorld(), *FString::Printf(TEXT("%s?listen"), RegimentFieldMap), TRAVEL_Absolute);
}

void URegimentLanGameInstance::Join(const FText& Address)
{
    if (!RegimentAuth::CanPlay() || Screen != EScreen::Menu || !GetWorld())
        return;
    LastAddress = Address.ToString().TrimStartAndEnd();
    const FTCHARToUTF8 Input(*LastAddress);
    const auto Endpoint = RegimentLan::ParseEndpoint(std::string_view(Input.Get(), Input.Length()));
    if (!Endpoint)
    {
        Message = LOCTEXT("InvalidAddress", "Введите IPv4-адрес. Порт можно указать через двоеточие, например 192.168.1.20:7777.");
        UE_LOG(LogRegimentLan, Log, TEXT("LAN trial invalid endpoint"));
        return;
    }
    Message = FText::GetEmpty();
    Screen = EScreen::Joining;
    JoinDeadline = FPlatformTime::Seconds() + JoinTimeoutSeconds;
    const FString Url = FString::Printf(TEXT("%s:%d"), *LastAddress.Left(int32(Endpoint->Address.size())), Endpoint->Port);
    GEngine->SetClientTravel(GetWorld(), *Url, TRAVEL_Absolute);
}

void URegimentLanGameInstance::Leave()
{
    if (Screen == EScreen::Menu)
    {
        Screen = EScreen::Closed;
        RemovePanel();
        if (auto* Controller = GetFirstLocalPlayerController())
        {
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            if (const auto Focus = MenuFocus.Pin())
                Mode.SetWidgetToFocus(Focus);
            Controller->SetInputMode(Mode);
            Controller->SetShowMouseCursor(true);
        }
        MenuFocus.Reset();
        return;
    }
    if (Screen == EScreen::Joining || Screen == EScreen::Room)
    {
        Message = FText::GetEmpty();
        ReturnToMenu();
    }
}

void URegimentLanGameInstance::ReturnToMenu()
{
    Screen = EScreen::Leaving;
    JoinDeadline = 0.0;
    if (UWorld* World = GetWorld())
    {
        GEngine->CancelPending(World);
        GEngine->SetClientTravel(World, RegimentFieldMap, TRAVEL_Absolute);
    }
}

void URegimentLanGameInstance::OnMapLoaded(UWorld* World)
{
    if (!World || World->GetGameInstance() != this || !IsRegimentField(*World))
        return;

    RemovePanel();
    MenuFocus.Reset();
    LocalAddresses = FText::GetEmpty();
    PlayerCount = INDEX_NONE;
    bLoggedRole = false;
    switch (World->GetNetMode())
    {
    case NM_ListenServer:
    case NM_Client:
        Screen = EScreen::Room;
        Message = FText::GetEmpty();
        JoinDeadline = 0.0;
        if (World->GetNetMode() == NM_ListenServer)
            LocalAddresses = GetLocalAddresses();
        if (auto* Driver = World->GetNetDriver())
        {
            Driver->InitialConnectTimeout = float(JoinTimeoutSeconds);
            Driver->ConnectionTimeout = PeerTimeoutSeconds;
        }
        break;
    case NM_Standalone:
        if (Screen == EScreen::Closed && !World->URL.HasOption(TEXT("listen")))
            return;
        if (Screen == EScreen::Hosting || World->URL.HasOption(TEXT("listen")))
            Message = LOCTEXT("HostFailed", "Не удалось открыть комнату. Проверьте, доступен ли сетевой порт.");
        Screen = EScreen::Menu;
        JoinDeadline = 0.0;
        UE_LOG(LogRegimentLan, Log, TEXT("LAN trial returned to standalone"));
        break;
    default:
        return;
    }
    ShowPanel();
}

void URegimentLanGameInstance::OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type,
    const FString& Error)
{
    const bool bPendingDriver = Driver && Driver->NetDriverName == NAME_PendingNetDriver;
    if (World && World->GetGameInstance() != this)
        return;
    if (!World && !bPendingDriver)
        return;
    if (!World && Screen == EScreen::Closed && (!GetWorldContext() || GetWorldContext()->WorldType != EWorldType::Game))
        return;
    if (Screen == EScreen::Leaving)
        return;

    const bool bListenFailure = Type == ENetworkFailure::NetDriverListenFailure
        || Type == ENetworkFailure::NetDriverCreateFailure;
    if (Screen == EScreen::Closed && !bPendingDriver && !(bListenFailure && World && IsRegimentField(*World)
        && World->URL.HasOption(TEXT("listen"))))
        return;
    const bool bWasHost = World && World->GetNetMode() == NM_ListenServer;
    if (bWasHost && !bListenFailure)
        return;
    if (Screen != EScreen::Room && Screen != EScreen::Joining && Screen != EScreen::Hosting && !bListenFailure && !bPendingDriver)
        return;

    if (bListenFailure && !bPendingDriver)
        Message = LOCTEXT("HostFailed", "Не удалось открыть комнату. Проверьте, доступен ли сетевой порт.");
    else if (Error.Contains(RoomFull))
        Message = LOCTEXT("Full", "Комната уже занята. В ней могут находиться два игрока.");
    else if (Screen == EScreen::Room && bLoggedRole)
        Message = LOCTEXT("HostDisconnected", "Связь с ведущим потеряна. Комната закрыта.");
    else
        Message = LOCTEXT("JoinFailed", "Не удалось подключиться. Проверьте IPv4-адрес, порт и доступность ведущего.");

    UE_LOG(LogRegimentLan, Log, TEXT("LAN trial failure=%s detail=%s"), ENetworkFailure::ToString(Type), *Error);
    // Unreal performs failure travel or cancels pending join. Let it finish before offering another attempt.
    Screen = EScreen::Menu;
    JoinDeadline = 0.0;
    ShowPanel();
}

void URegimentLanGameInstance::OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
    if (!World || World->GetGameInstance() != this || Screen == EScreen::Closed || Screen == EScreen::Menu)
        return;
    Message = LOCTEXT("TravelFailed", "Не удалось загрузить комнату. Повторите попытку.");
    Screen = EScreen::Menu;
    JoinDeadline = 0.0;
    ShowPanel();
    UE_LOG(LogRegimentLan, Log, TEXT("LAN trial travel failure=%s detail=%s"), ETravelFailure::ToString(Type), *Error);
}

bool URegimentLanGameInstance::UpdateRoom(float DeltaSeconds)
{
    if (!RegimentAuth::CanPlay())
    {
        RemovePanel();
        if (Screen == EScreen::Room || Screen == EScreen::Joining || Screen == EScreen::Hosting)
            ReturnToMenu();
        return true;
    }
    if (Screen != EScreen::Closed)
        ShowPanel();
    if (JoinDeadline > 0.0 && FPlatformTime::Seconds() >= JoinDeadline)
    {
        Message = LOCTEXT("JoinTimedOut", "Ведущий не ответил. Проверьте адрес и порт комнаты.");
        ReturnToMenu();
        return true;
    }
    if (Panel && Screen != EScreen::Closed)
    {
        if (auto* Controller = GetFirstLocalPlayerController(); Controller && FocusedController.Get() != Controller)
        {
            if (Screen == EScreen::Menu && !MenuFocus.IsValid() && FSlateApplication::IsInitialized())
                MenuFocus = FSlateApplication::Get().GetKeyboardFocusedWidget();
            Controller->SetShowMouseCursor(true);
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            if (const auto Focus = PanelFocus.Pin())
                Mode.SetWidgetToFocus(Focus);
            Controller->SetInputMode(Mode);
            FocusedController = Controller;
        }
    }
    if (Screen != EScreen::Room || !GetWorld())
        return true;

    const auto* Controller = GetFirstLocalPlayerController();
    if (!Controller || !Controller->PlayerState)
        return true;
    if (!bLoggedRole)
    {
        UE_LOG(LogRegimentLan, Log, TEXT("LAN trial role=%s"),
            GetWorld()->GetNetMode() == NM_ListenServer ? TEXT("Host") : TEXT("Guest"));
        bLoggedRole = true;
    }
    if (const auto* State = GetWorld()->GetGameState(); State && PlayerCount != State->PlayerArray.Num())
    {
        PlayerCount = State->PlayerArray.Num();
        UE_LOG(LogRegimentLan, Log, TEXT("LAN trial connected=%d"), PlayerCount);
    }
    return true;
}

FText URegimentLanGameInstance::GetStatus() const
{
    if (!Message.IsEmpty())
        return Message;
    switch (Screen)
    {
    case EScreen::Hosting: return LOCTEXT("Hosting", "Открываем комнату…");
    case EScreen::Joining: return LOCTEXT("Joining", "Подключаемся к ведущему…");
    case EScreen::Leaving: return LOCTEXT("Leaving", "Выходим из комнаты…");
    case EScreen::Room:
        if (PlayerCount < 1)
            return LOCTEXT("WaitingForRoom", "Загружаем состав комнаты…");
        return PlayerCount == RegimentLan::RoomCapacity
            ? LOCTEXT("BothPresent", "Ведущий и гость подключены.")
            : LOCTEXT("WaitingForGuest", "Ожидаем гостя…");
    default: return FText::GetEmpty();
    }
}

FText URegimentLanGameInstance::GetLocalAddresses() const
{
    if (Screen != EScreen::Room || !GetWorld() || GetWorld()->GetNetMode() != NM_ListenServer)
        return FText::GetEmpty();
    auto* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
    if (!Sockets)
        return FText::GetEmpty();

    TArray<TSharedPtr<FInternetAddr>> Addresses;
    Sockets->GetLocalAdapterAddresses(Addresses);
    TArray<FString> IPv4;
    for (const auto& Address : Addresses)
    {
        if (!Address)
            continue;
        const FString Ip = Address->ToString(false);
        const FTCHARToUTF8 Utf8(*Ip);
        if (!Ip.StartsWith(TEXT("127.")) && RegimentLan::ParseEndpoint(std::string_view(Utf8.Get(), Utf8.Length())))
            IPv4.AddUnique(Ip);
    }
    return IPv4.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("LocalIPv4", "IPv4: {0}"),
        FText::FromString(FString::Join(IPv4, TEXT(", "))));
}

void URegimentLanGameInstance::ShowPanel()
{
    auto* Viewport = GetGameViewportClient();
    if (!Viewport || Panel.IsValid() || !RegimentAuth::CanPlay())
        return;

    const auto Ready = [this] { return Screen == EScreen::Menu ? EVisibility::Visible : EVisibility::Collapsed; };
    const auto Address = SNew(SEditableTextBox).Visibility_Lambda(Ready)
        .Text(FText::FromString(LastAddress))
        .HintText(LOCTEXT("AddressHint", "Например, 192.168.1.20:7777"))
        .OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type Commit)
        {
            if (Commit == ETextCommit::OnEnter)
                Join(Text);
        });
    TSharedPtr<SButton> BackButton;
    Panel = SNew(SBorder)
        .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.025f, .022f, .018f, 1.f))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(440.f)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                [SNew(STextBlock).Text(LOCTEXT("Title", "Тестовая LAN-комната")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 26))]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
                [SNew(STextBlock).Text(LOCTEXT("NoBattle", "Здесь можно проверить подключение двух игроков. Сетевой бой пока недоступен.")).AutoWrapText(true)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                [
                    SNew(SButton).Text(LOCTEXT("Host", "Создать комнату")).Visibility_Lambda(Ready)
                    .OnClicked_Lambda([this] { Host(); return FReply::Handled(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [SNew(STextBlock).Visibility_Lambda(Ready).Text(LOCTEXT("Address", "IPv4-адрес ведущего"))]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [Address]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
                [
                    SNew(SButton).Text(LOCTEXT("Join", "Подключиться")).Visibility_Lambda(Ready)
                    .OnClicked_Lambda([this, Address] { Join(Address->GetText()); return FReply::Handled(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(STextBlock)
                    .Visibility_Lambda([this] { return Screen == EScreen::Room ? EVisibility::Visible : EVisibility::Collapsed; })
                    .Text_Lambda([this]
                    {
                        auto* World = GetWorld();
                        if (World && World->GetNetMode() == NM_ListenServer)
                        {
                            FString PortText;
                            if (auto* Driver = World->GetNetDriver())
                                Driver->LowLevelGetNetworkNumber().Split(TEXT(":"), nullptr, &PortText,
                                    ESearchCase::CaseSensitive, ESearchDir::FromEnd);
                            const int32 Port = PortText.IsNumeric() ? FCString::Atoi(*PortText) : World->URL.Port;
                            return FText::Format(LOCTEXT("HostRole", "Вы — ведущий, синие. Порт комнаты {0}."),
                                FText::AsNumber(Port, &FNumberFormattingOptions::DefaultNoGrouping()));
                        }
                        return LOCTEXT("GuestRole", "Вы — гость, красные.");
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(STextBlock).Text(LocalAddresses).AutoWrapText(true)
                    .Visibility(LocalAddresses.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
                [SNew(STextBlock).Text_UObject(this, &URegimentLanGameInstance::GetStatus).AutoWrapText(true)]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SAssignNew(BackButton, SButton)
                    .IsEnabled_Lambda([this] { return Screen != EScreen::Hosting && Screen != EScreen::Leaving; })
                    .Text_Lambda([this]
                    {
                        if (Screen == EScreen::Room)
                            return LOCTEXT("LeaveRoom", "Выйти из комнаты");
                        if (Screen == EScreen::Joining)
                            return LOCTEXT("CancelJoin", "Отменить подключение");
                        return LOCTEXT("Back", "Назад");
                    })
                    .OnClicked_Lambda([this] { Leave(); return FReply::Handled(); })
                ]
            ]
        ];
    Viewport->AddViewportWidgetContent(Panel.ToSharedRef(), 200);
    if (Screen == EScreen::Menu)
        PanelFocus = Address;
    else
        PanelFocus = BackButton;
}

void URegimentLanGameInstance::RemovePanel()
{
    if (Panel && GetGameViewportClient())
        GetGameViewportClient()->RemoveViewportWidgetContent(Panel.ToSharedRef());
    Panel.Reset();
    PanelFocus.Reset();
    FocusedController.Reset();
}

#undef LOCTEXT_NAMESPACE
