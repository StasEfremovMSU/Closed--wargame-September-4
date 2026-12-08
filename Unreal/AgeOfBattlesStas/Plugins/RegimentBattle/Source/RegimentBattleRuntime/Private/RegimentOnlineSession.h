#pragma once

#include "Async/Future.h"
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

    const FAdmission& Admission() const { return State; }
    bool HasCredentialError() const { return bCredentialError; }

private:
    void StartRequest(EOperation Operation, FAdmission::FAttempt Attempt, FString Token, FString LoginJson = {});
    void CompleteRequest(FResponse Response);
    void LogPhase() const;

    FAdmission State;
    TFuture<FResponse> Request;
    FAdmission::FAttempt ActiveAttempt = 0;
    double RequestDeadline = 0.0;
    FString Token;
    bool bStarted = false;
    bool bCredentialError = false;
};

FOnlineSession& OnlineSession();
bool RequiresAdmission();
bool CanPlay();
}
