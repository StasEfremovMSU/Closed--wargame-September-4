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

    TSharedPtr<SRegimentSignIn> SignIn;
    TWeakObjectPtr<APlayerController> LockedController;
};
