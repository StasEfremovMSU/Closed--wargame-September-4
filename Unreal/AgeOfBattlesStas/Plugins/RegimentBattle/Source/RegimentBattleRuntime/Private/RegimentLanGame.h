#pragma once

#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "RegimentLanGame.generated.h"

class SWidget;
class UNetDriver;

UCLASS()
class ARegimentLanGameMode final : public AGameModeBase
{
    GENERATED_BODY()

public:
    ARegimentLanGameMode();
    void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId,
        FString& ErrorMessage) override;
    APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
        const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;

private:
    bool CheckCapacity(FString& ErrorMessage);
};

UCLASS()
class URegimentLanGameInstance final : public UGameInstance
{
    GENERATED_BODY()

public:
    void Init() override;
    void Shutdown() override;
    AGameModeBase* CreateGameModeForURL(FURL InURL, UWorld* InWorld) override;
#if WITH_EDITOR && UE_ALLOW_EXEC_COMMANDS
    bool Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Out) override;
#endif
    void OpenLanMenu();

private:
    enum class EScreen { Closed, Menu, Hosting, Joining, Room, Leaving };

    void OnMapLoaded(UWorld* World);
    void OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error);
    void OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error);
    bool UpdateRoom(float DeltaSeconds);
    void ShowPanel();
    void RemovePanel();
    void Host();
    void Join(const FText& Address);
    void Leave();
    void ReturnToMenu();
    FText GetStatus() const;
    FText GetLocalAddresses() const;

    FTSTicker::FDelegateHandle RoomTicker;
    TSharedPtr<SWidget> Panel;
    TWeakPtr<SWidget> PanelFocus;
    TWeakPtr<SWidget> MenuFocus;
    TWeakObjectPtr<APlayerController> FocusedController;
    EScreen Screen = EScreen::Closed;
    FText Message;
    FText LocalAddresses;
    FString LastAddress;
    int32 PlayerCount = INDEX_NONE;
    bool bLoggedRole = false;
    double JoinDeadline = 0.0;
};
