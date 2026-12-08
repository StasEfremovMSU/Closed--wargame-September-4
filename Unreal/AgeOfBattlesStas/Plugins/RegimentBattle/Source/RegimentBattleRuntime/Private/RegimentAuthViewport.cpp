#include "RegimentAuthViewport.h"

#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "RegimentOnlineSession.h"
#include "SRegimentSignIn.h"
#include "Widgets/SViewport.h"

void URegimentAuthViewport::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!RegimentAuth::RequiresAdmission())
        return;
    RegimentAuth::OnlineSession().Tick();
    if (RegimentAuth::CanPlay())
        RemoveSignIn();
    else
        UpdateSignIn();
}

bool URegimentAuthViewport::InputKey(const FInputKeyEventArgs& EventArgs)
{
    // The base implementation gives the viewport console some keys even when input is ignored.
    return !RegimentAuth::CanPlay() || Super::InputKey(EventArgs);
}

bool URegimentAuthViewport::IgnoreInput()
{
    return !RegimentAuth::CanPlay() || Super::IgnoreInput();
}

void URegimentAuthViewport::UpdateSignIn()
{
    if (!SignIn)
    {
        if (!FSlateApplication::IsInitialized() || !GetGameViewportWidget())
            return;
        SignIn = SNew(SRegimentSignIn);
        AddViewportWidgetContent(SignIn.ToSharedRef(), MAX_int32);
    }

    auto* Instance = GetGameInstance();
    auto* Controller = Instance ? Instance->GetFirstLocalPlayerController() : nullptr;
    if (Controller && Controller != LockedController.Get())
    {
        FInputModeUIOnly Mode;
        Mode.SetWidgetToFocus(SignIn);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Controller->SetInputMode(Mode);
        Controller->bShowMouseCursor = true;
        LockedController = Controller;
    }
}

void URegimentAuthViewport::RemoveSignIn()
{
    if (!SignIn)
        return;
    RemoveViewportWidgetContent(SignIn.ToSharedRef());
    SignIn.Reset();
    if (auto* Controller = LockedController.Get())
    {
        Controller->SetInputMode(FInputModeGameOnly());
        Controller->bShowMouseCursor = false;
    }
    LockedController.Reset();
    SetIgnoreInput(false);
}

void URegimentAuthViewport::DetachViewportClient()
{
    if (SignIn)
    {
        RemoveViewportWidgetContent(SignIn.ToSharedRef());
        SignIn.Reset();
    }
    LockedController.Reset();
    Super::DetachViewportClient();
}
