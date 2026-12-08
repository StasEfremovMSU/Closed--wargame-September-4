#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentAuthState.h"
#include "RegimentAuthResponse.h"

using namespace RegimentAuth;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthStartupTest, "RegimentBattle.Auth.Startup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthStartupTest::RunTest(const FString&)
{
    FAdmission State;
    bool bUsedLaunchArguments = false;
    TestFalse(TEXT("New process always starts locked"), State.CanPlay());
    TestFalse(TEXT("A direct map cannot consume the requested launch preset yet"),
        ConsumeStartup(State.CanPlay(), bUsedLaunchArguments).has_value());
    const auto Check = State.BeginCheck();
    TestTrue(TEXT("A remembered token must be verified"), Check != 0);
    TestFalse(TEXT("Having a saved token never authorizes gameplay"), State.CanPlay());
    State.Complete(Check, EResult::Accepted);
    TestTrue(TEXT("An admitted launch executes its original arguments once"), ConsumeStartup(State.CanPlay(), bUsedLaunchArguments) == true);
    TestTrue(TEXT("Reopening the menu does not replay launch arguments"), ConsumeStartup(State.CanPlay(), bUsedLaunchArguments) == false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthRetryTest, "RegimentBattle.Auth.Retry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthRetryTest::RunTest(const FString&)
{
    FAdmission State;
    auto Check = State.BeginCheck();
    TestTrue(TEXT("Unavailable service preserves remembered credentials"),
        State.Complete(Check, EResult::Unavailable) == EStore::Preserve);
    TestTrue(TEXT("Retry remains available"), State.Phase() == EPhase::RetryCheck);
    TestFalse(TEXT("A network failure cannot authorize gameplay"), State.CanPlay());
    const auto Retry = State.BeginCheck();
    TestTrue(TEXT("Retry starts a new request"), Retry != 0 && Retry != Check);
    State.Complete(Check, EResult::Accepted);
    TestFalse(TEXT("A stale completion cannot authorize gameplay"), State.CanPlay());
    TestTrue(TEXT("An unauthorized session clears the remembered token"),
        State.Complete(Retry, EResult::Rejected) == EStore::Forget);
    TestTrue(TEXT("An invalid remembered session returns to sign-in"), State.Phase() == EPhase::SignIn);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthSignOutTest, "RegimentBattle.Auth.SignOut",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthSignOutTest::RunTest(const FString&)
{
    FAdmission State;
    const auto Login = State.BeginLogin(true);
    TestTrue(TEXT("Opt-in stores the token only after a positive response"),
        State.Complete(Login, EResult::Accepted) == EStore::Remember);
    TestTrue(TEXT("Successful login grants admission"), State.CanPlay());
    const auto Logout = State.BeginLogout();
    TestTrue(TEXT("Sign-out locks gameplay before the request completes"), Logout != 0 && !State.CanPlay());
    State.Complete(Logout, EResult::Unavailable);
    TestTrue(TEXT("Revocation failure remains visible"), State.Feedback() == EFeedback::LogoutUnconfirmed);
    const auto NewLogin = State.BeginLogin(false);
    TestTrue(TEXT("An unchecked Remember me keeps the new token off disk"),
        State.Complete(NewLogin, EResult::Accepted) == EStore::Forget);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthResponseTest, "RegimentBattle.Auth.Response",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthResponseTest::RunTest(const FString&)
{
    TestTrue(TEXT("Session admits only a boolean true"),
        ParseResponse(EOperation::Check, 200, TEXT("{\"authorized\":true}")).Result == EResult::Accepted);
    for (const TCHAR* Body : {TEXT("{}"), TEXT("{\"authorized\":false}"), TEXT("{\"authorized\":\"true\"}"),
        TEXT("{\"authorized\":1}"), TEXT("{\"Authorized\":true}"), TEXT("{\"authorized\":false,\"authorized\":true}"),
        TEXT("{\"authorized\":true}{}"), TEXT("invalid")})
    {
        TestTrue(TEXT("Malformed success does not admit or erase saved credentials"),
            ParseResponse(EOperation::Check, 200, Body).Result == EResult::Unavailable);
    }
    TestTrue(TEXT("Login requires token and RFC3339 expiry"),
        ParseResponse(EOperation::Login, 200, TEXT("{\"token\":\"test-only_token\",\"expiresAt\":\"2030-01-02T03:04:05.123Z\"}")).Result ==
        EResult::Accepted);
    TestTrue(TEXT("A token without expiry cannot admit gameplay"),
        ParseResponse(EOperation::Login, 200, TEXT("{\"token\":\"test-only_token\"}")).Result == EResult::Unavailable);
    TestTrue(TEXT("A numeric token is not accepted as a string"),
        ParseResponse(EOperation::Login, 200, TEXT("{\"token\":123,\"expiresAt\":\"2030-01-02T03:04:05Z\"}")).Result ==
        EResult::Unavailable);
    TestTrue(TEXT("A throttled service is distinct from authentication rejection"),
        ParseResponse(EOperation::Check, 429, FString()).Result == EResult::Throttled);
    TestTrue(TEXT("Logout is acknowledged by the correct status"),
        ParseResponse(EOperation::Logout, 204, FString()).Result == EResult::Accepted);
    return true;
}
#endif
