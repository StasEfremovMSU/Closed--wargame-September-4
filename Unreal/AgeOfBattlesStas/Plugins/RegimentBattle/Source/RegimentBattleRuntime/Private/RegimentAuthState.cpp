#include "RegimentAuthState.h"

using namespace RegimentAuth;

FAdmission::FAttempt FAdmission::Begin(EPhase Phase)
{
    CurrentPhase = Phase;
    CurrentFeedback = EFeedback::None;
    return ++ActiveAttempt;
}

FAdmission::FAttempt FAdmission::BeginCheck()
{
    return CurrentPhase == EPhase::SignIn || CurrentPhase == EPhase::RetryCheck ? Begin(EPhase::Checking) : 0;
}

FAdmission::FAttempt FAdmission::BeginLogin(bool bRemember)
{
    if (CurrentPhase != EPhase::SignIn)
        return 0;
    bCredentialSaveFailed = false;
    bRememberLogin = bRemember;
    return Begin(EPhase::SigningIn);
}

FAdmission::FAttempt FAdmission::BeginLogout()
{
    return CanPlay() ? Begin(EPhase::SigningOut) : 0;
}

EStore FAdmission::Complete(FAttempt Attempt, EResult Result)
{
    if (Attempt == 0 || Attempt != ActiveAttempt)
        return EStore::Preserve;
    const EPhase CompletedPhase = CurrentPhase;
    if (CompletedPhase == EPhase::SigningOut)
    {
        CurrentPhase = EPhase::SignIn;
        CurrentFeedback = Result == EResult::Accepted ? EFeedback::None : EFeedback::LogoutUnconfirmed;
        return EStore::Preserve;
    }

    if (CompletedPhase != EPhase::Checking && CompletedPhase != EPhase::SigningIn)
        return EStore::Preserve;
    if (Result == EResult::Accepted)
    {
        CurrentPhase = EPhase::Admitted;
        if (CompletedPhase == EPhase::SigningIn)
            return bRememberLogin ? EStore::Remember : EStore::Preserve;
        return EStore::Preserve;
    }

    CurrentPhase = EPhase::SignIn;
    if (Result == EResult::Rejected)
    {
        if (CompletedPhase == EPhase::Checking)
        {
            CurrentFeedback = EFeedback::SessionRejected;
            return EStore::Forget;
        }
        CurrentFeedback = EFeedback::LoginRejected;
        return EStore::Preserve;
    }

    if (CompletedPhase == EPhase::Checking)
        CurrentPhase = EPhase::RetryCheck;
    CurrentFeedback = Result == EResult::Throttled ? EFeedback::Throttled : EFeedback::Unavailable;
    return EStore::Preserve;
}

void FAdmission::RecordCredentialResult(EStore Operation, bool bSucceeded)
{
    if (Operation == EStore::Remember)
    {
        bCredentialSaveFailed = !bSucceeded;
        if (bSucceeded)
            bCredentialRemovalFailed = false;
    }
    else if (Operation == EStore::Forget)
    {
        bCredentialRemovalFailed = !bSucceeded;
        bCredentialSaveFailed = false;
    }
}

ECredentialIssue FAdmission::CredentialIssue() const
{
    if (bCredentialSaveFailed)
        return ECredentialIssue::Save;
    return bCredentialRemovalFailed ? ECredentialIssue::Remove : ECredentialIssue::None;
}

std::optional<bool> RegimentAuth::ConsumeStartup(bool bAdmitted, bool& bUsedLaunchArguments)
{
    if (!bAdmitted)
        return std::nullopt;
    const bool bUseLaunchArguments = !bUsedLaunchArguments;
    bUsedLaunchArguments = true;
    return bUseLaunchArguments;
}
