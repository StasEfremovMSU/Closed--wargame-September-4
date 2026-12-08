#pragma once

#include "Async/Future.h"
#include "IO/IoHash.h"
#include "RegimentAuthResponse.h"

namespace RegimentAuth
{
class FOnlineSession
{
public:
    void Tick();
    void SignIn(const FString& Identifier, const FString& Password, bool bRemember);
    void Retry();
    void SignOut();
    void RetryCredentialRemoval();

    const FAdmission& Admission() const { return State; }
    bool CanRetryCredentialRemoval() const { return !State.CanPlay() && PendingRemoval.IsSet(); }

private:
    void StartRequest(EOperation Operation, FAdmission::FAttempt Attempt, FString Token, FString LoginJson = {});
    void CompleteRequest(FResponse Response);
    void ClearSavedCredential(FIoHash Expected);
    void LogPhase() const;

    FAdmission State;
    TFuture<FResponse> Request;
    FAdmission::FAttempt ActiveAttempt = 0;
    double RequestDeadline = 0.0;
    FString Token;
    TOptional<FIoHash> PendingRemoval;
    bool bStarted = false;
    bool bTokenWasStored = false;
};

FOnlineSession& OnlineSession();
bool RequiresAdmission();
bool CanPlay();
}
