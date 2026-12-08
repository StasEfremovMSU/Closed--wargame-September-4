#include "RegimentOnlineSession.h"

#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "RegimentAuthWindows.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogRegimentAuth, Log, All);

namespace RegimentAuth
{
FOnlineSession& OnlineSession()
{
    static FOnlineSession Session;
    return Session;
}

bool RequiresAdmission()
{
#if WITH_EDITOR
    // Keep UnrealEditor and its offline automation working as authoring tools.
    // The test port also permits exercising the real gate with UnrealEditor -game.
    return TestPort() != 0;
#else
    return true;
#endif
}

bool CanPlay()
{
    return !RequiresAdmission() || OnlineSession().Admission().CanPlay();
}

void FOnlineSession::Tick()
{
    if (!bStarted)
    {
        bStarted = true;
        Token = ReadCredential(TestPort());
        if (!Token.IsEmpty())
            Retry();
        else
            LogPhase();
    }

    if (!Request.IsValid())
        return;
    if (FPlatformTime::Seconds() >= RequestDeadline)
        CompleteRequest({});
    else if (Request.IsReady())
        CompleteRequest(Request.Get());
}

void FOnlineSession::SignIn(const FString& Identifier, const FString& Password, bool bRemember)
{
    const FString Trimmed = Identifier.TrimStartAndEnd();
    if (Trimmed.IsEmpty() || Password.IsEmpty())
        return;
    const auto Attempt = State.BeginLogin(bRemember);
    if (!Attempt)
        return;

    FString Body;
    auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("identifier"), Trimmed);
    Data->SetStringField(TEXT("password"), Password);
    Data->SetBoolField(TEXT("remember"), bRemember);
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Body));
    StartRequest(EOperation::Login, Attempt, {}, MoveTemp(Body));
}

void FOnlineSession::Retry()
{
    if (Token.IsEmpty())
        return;
    if (const auto Attempt = State.BeginCheck())
        StartRequest(EOperation::Check, Attempt, Token);
}

void FOnlineSession::SignOut()
{
    if (const auto Attempt = State.BeginLogout())
    {
        bCredentialError = !ClearCredential(TestPort());
        FString Revoking = MoveTemp(Token);
        Token.Reset();
        StartRequest(EOperation::Logout, Attempt, MoveTemp(Revoking));
    }
}

void FOnlineSession::StartRequest(EOperation Operation, FAdmission::FAttempt Attempt, FString RequestToken, FString LoginJson)
{
    ActiveAttempt = Attempt;
    RequestDeadline = FPlatformTime::Seconds() + 10.0;
    const uint16 Port = TestPort();
    Request = Async(EAsyncExecution::ThreadPool,
        [Operation, Port, Deadline = RequestDeadline, Token = MoveTemp(RequestToken), Body = MoveTemp(LoginJson)]
        {
            return FPlatformTime::Seconds() < Deadline ? SendRequest(Operation, Port, Token, Body, Deadline) : FResponse{};
        });
    LogPhase();
}

void FOnlineSession::CompleteRequest(FResponse Response)
{
    Request.Reset();
    const bool bWasChecking = State.Phase() == EPhase::Checking;
    const EStore Change = State.Complete(ActiveAttempt, Response.Result);
    if (Response.Result == EResult::Accepted && !Response.Token.IsEmpty())
        Token = MoveTemp(Response.Token);
    if (Change == EStore::Remember)
        bCredentialError = !StoreCredential(TestPort(), Token);
    else if (Change == EStore::Forget)
    {
        bCredentialError = !ClearCredential(TestPort());
        if (bWasChecking)
            Token.Reset();
    }
    LogPhase();
}

void FOnlineSession::LogPhase() const
{
#if !UE_BUILD_SHIPPING
    const TCHAR* Phase = TEXT("SignIn");
    switch (State.Phase())
    {
        case EPhase::SignIn: break;
        case EPhase::Checking: Phase = TEXT("Checking"); break;
        case EPhase::SigningIn: Phase = TEXT("SigningIn"); break;
        case EPhase::RetryCheck: Phase = TEXT("RetryCheck"); break;
        case EPhase::SigningOut: Phase = TEXT("SigningOut"); break;
        case EPhase::Admitted: Phase = TEXT("Admitted"); break;
    }
    UE_LOG(LogRegimentAuth, Display, TEXT("Phase: %s"), Phase);
#endif
}
}
