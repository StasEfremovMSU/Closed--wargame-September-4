#pragma once

#include "Engine/GameViewportClient.h"
#include "RegimentAuthViewport.generated.h"

class SRegimentSignIn;

UCLASS()
class URegimentAuthViewport : public UGameViewportClient
{
    GENERATED_BODY()

    void Tick(float DeltaSeconds) override;
    void DetachViewportClient() override;
    bool InputKey(const FInputKeyEventArgs& EventArgs) override;
    bool IgnoreInput() override;

private:
    void UpdateSignIn();
    void RemoveSignIn();
    void ShowCredentialNotice();
    void RemoveCredentialNotice();

    TSharedPtr<SRegimentSignIn> SignIn;
    TSharedPtr<SWidget> CredentialNotice;
    double CredentialNoticeExpires = 0.0;
    TWeakObjectPtr<APlayerController> LockedController;
};
