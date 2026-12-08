#pragma once

#include <cstdint>
#include <optional>

namespace RegimentAuth
{
enum class EPhase { SignIn, Checking, SigningIn, RetryCheck, SigningOut, Admitted };
enum class EResult { Accepted, Rejected, Throttled, Unavailable };
enum class EStore { Preserve, Remember, Forget };
enum class EFeedback { None, LoginRejected, SessionRejected, Throttled, Unavailable, LogoutUnconfirmed };

class FAdmission
{
public:
    using FAttempt = std::uint64_t;

    EPhase Phase() const { return CurrentPhase; }
    EFeedback Feedback() const { return CurrentFeedback; }
    bool CanPlay() const { return CurrentPhase == EPhase::Admitted; }
    FAttempt BeginCheck();
    FAttempt BeginLogin(bool bRemember);
    FAttempt BeginLogout();
    EStore Complete(FAttempt Attempt, EResult Result);

private:
    FAttempt Begin(EPhase Phase);

    EPhase CurrentPhase = EPhase::SignIn;
    EFeedback CurrentFeedback = EFeedback::None;
    FAttempt ActiveAttempt = 0;
    bool bRememberLogin = false;
};

// No value means startup remains locked. A value selects whether to use the
// original launch arguments or return to the ordinary menu after a sign-out.
std::optional<bool> ConsumeStartup(bool bAdmitted, bool& bUsedLaunchArguments);
}
