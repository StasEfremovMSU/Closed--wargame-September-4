#pragma once

#include <cstdint>
#include <optional>

namespace RegimentAuth
{
enum class EPhase { SignIn, Checking, SigningIn, RetryCheck, SigningOut, Admitted };
enum class EResult { Accepted, Rejected, Throttled, Unavailable };
enum class EStore { Preserve, Remember, Forget };
enum class EFeedback { None, LoginRejected, SessionRejected, Throttled, Unavailable, LogoutUnconfirmed };
enum class ECredentialIssue { None, Save, Remove };

class FAdmission
{
public:
    using FAttempt = std::uint64_t;

    EPhase Phase() const { return CurrentPhase; }
    EFeedback Feedback() const { return CurrentFeedback; }
    ECredentialIssue CredentialIssue() const;
    bool CanPlay() const { return CurrentPhase == EPhase::Admitted; }
    FAttempt BeginCheck();
    FAttempt BeginLogin(bool bRemember);
    FAttempt BeginLogout();
    EStore Complete(FAttempt Attempt, EResult Result);
    void RecordCredentialResult(EStore Operation, bool bSucceeded);

private:
    FAttempt Begin(EPhase Phase);

    EPhase CurrentPhase = EPhase::SignIn;
    EFeedback CurrentFeedback = EFeedback::None;
    FAttempt ActiveAttempt = 0;
    bool bRememberLogin = false;
    bool bCredentialSaveFailed = false;
    bool bCredentialRemovalFailed = false;
};

// No value means startup remains locked. A value selects whether to use the
// original launch arguments or return to the ordinary menu after a sign-out.
std::optional<bool> ConsumeStartup(bool bAdmitted, bool& bUsedLaunchArguments);
}
