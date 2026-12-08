#include "RegimentAuthViewport.h"

#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "RegimentOnlineSession.h"
#include "SRegimentSignIn.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RegimentAuthViewport"

void URegimentAuthViewport::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!RegimentAuth::RequiresAdmission())
        return;
    RegimentAuth::OnlineSession().Tick();
    if (RegimentAuth::CanPlay())
    {
        RemoveSignIn();
        if (CredentialNotice && FPlatformTime::Seconds() >= CredentialNoticeExpires)
            RemoveCredentialNotice();
    }
    else
    {
        RemoveCredentialNotice();
        UpdateSignIn();
    }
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
    ShowCredentialNotice();
}

void URegimentAuthViewport::ShowCredentialNotice()
{
    using RegimentAuth::ECredentialIssue;
    const auto Issue = RegimentAuth::OnlineSession().Admission().CredentialIssue();
    if (Issue == ECredentialIssue::None)
        return;
    const FText Message = Issue == ECredentialIssue::Save
        ? LOCTEXT("CredentialSave", "Windows не смогла запомнить вход. При следующем запуске может потребоваться пароль.")
        : LOCTEXT("CredentialRemove", "Не удалось удалить предыдущий сохранённый вход Windows.");
    CredentialNotice = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(12)
        .Visibility(EVisibility::HitTestInvisible)
        [
            SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
            .BorderBackgroundColor(FLinearColor(.045f, .05f, .055f, .97f)).Padding(FMargin(14, 8))
            [
                SNew(STextBlock).Text(Message).ColorAndOpacity(FLinearColor(.94f, .91f, .85f)).AutoWrapText(true)
            ]
        ];
    AddViewportWidgetContent(CredentialNotice.ToSharedRef(), 100);
    CredentialNoticeExpires = FPlatformTime::Seconds() + 10.0;
}

void URegimentAuthViewport::RemoveCredentialNotice()
{
    if (CredentialNotice)
    {
        RemoveViewportWidgetContent(CredentialNotice.ToSharedRef());
        CredentialNotice.Reset();
    }
}

void URegimentAuthViewport::DetachViewportClient()
{
    RemoveCredentialNotice();
    if (SignIn)
    {
        RemoveViewportWidgetContent(SignIn.ToSharedRef());
        SignIn.Reset();
    }
    LockedController.Reset();
    Super::DetachViewportClient();
}

#undef LOCTEXT_NAMESPACE
