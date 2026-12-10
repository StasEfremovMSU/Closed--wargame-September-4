#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentAuthState.h"
#include "RegimentAuthResponse.h"
#include "RegimentAuthWindows.h"

using namespace RegimentAuth;

namespace
{
const TCHAR* LongPlayerToken()
{
    // Synthetic HS256 JWT with a 255-byte username, signed with a disposable test key.
    return TEXT(
        "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJyb2xlcGxheS1zZXJ2ZXIiLCJhdWQiOiJyb2xlcGxheS1hcGkiLCJ"
        "zdWIiOiIxMjMiLCJ1c2VybmFtZSI6InFhX3V1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV"
        "1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV"
        "1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV"
        "1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dSIsInJvbGUiOiJwbGF5ZXIiLCJqdGk"
        "iOiIwMTIzNDU2Ny04OWFiLWNkZWYtMDEyMy00NTY3ODlhYmNkZWYiLCJ0b2tlbl9raW5kIjoiYWNjZXNzIiwiaWF0IjoxNzk2ODc"
        "1MjAwLCJleHAiOjQxMDI0NDQ4MDB9.NoBIUrEOxbUCNMsMUvbTIKqt9vX5-cJUHr4uGiwoEfA");
}
}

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
        State.Complete(NewLogin, EResult::Accepted) == EStore::Preserve);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthCredentialFeedbackTest, "RegimentBattle.Auth.CredentialFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthCredentialFeedbackTest::RunTest(const FString&)
{
    FAdmission State;
    const auto Login = State.BeginLogin(true);
    State.Complete(Login, EResult::Accepted);
    State.RecordCredentialResult(EStore::Remember, false);
    TestTrue(TEXT("A failed write leaves a visible warning for an admitted player"),
        State.CanPlay() && State.CredentialIssue() == ECredentialIssue::Save);

    const auto Logout = State.BeginLogout();
    State.RecordCredentialResult(EStore::Forget, false);
    State.Complete(Logout, EResult::Unavailable);
    TestTrue(TEXT("A failed local removal remains separate from remote revocation"),
        !State.CanPlay() && State.CredentialIssue() == ECredentialIssue::Remove &&
        State.Feedback() == EFeedback::LogoutUnconfirmed);
    State.RecordCredentialResult(EStore::Forget, true);
    TestTrue(TEXT("Retrying local removal never changes the remote revocation result"),
        State.CredentialIssue() == ECredentialIssue::None && State.Feedback() == EFeedback::LogoutUnconfirmed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthCredentialReplacementTest, "RegimentBattle.Auth.CredentialReplacement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthCredentialReplacementTest::RunTest(const FString&)
{
    const FString Target = TEXT("WargamesRealms/AgeOfBattles/Automation/") + FGuid::NewGuid().ToString();
    const FString OldToken = TEXT("temporary_old_test_token");
    const FString NewToken = LongPlayerToken();
    const bool bOldStored = StoreCredential(Target, OldToken);
    const bool bNewStored = StoreCredential(Target, NewToken);
    TestTrue(TEXT("WinCred test tokens are written to the disposable target"), bOldStored && bNewStored);
    TestTrue(TEXT("Clearing a stale remembered session succeeds without removing anything"),
        ClearCredential(Target, CredentialFingerprint(OldToken)));
    TestTrue(TEXT("The replacement persisted by the other process survives"), ReadCredential(Target) == NewToken);
    TestTrue(TEXT("A matching token can be removed"), ClearCredential(Target, CredentialFingerprint(NewToken)));
    TestTrue(TEXT("The disposable target has been cleared"), ReadCredential(Target).IsEmpty());
    // Both possible fixture values are safe to remove during cleanup.
    ClearCredential(Target, CredentialFingerprint(OldToken));
    ClearCredential(Target, CredentialFingerprint(NewToken));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthResponseTest, "RegimentBattle.Auth.Response",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthResponseTest::RunTest(const FString&)
{
    const FString Active = TEXT("{\"playerId\":123,\"username\":\"qa_player\",\"role\":\"player\",")
        TEXT("\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00.123456789Z\",")
        TEXT("\"metadata\":{\"tokenKind\":\"service_access\",\"tags\":[{\"expiresAt\":false}]}}");
    const FResponse Session = ParseResponse(EOperation::Check, 200, Active);
    TestTrue(TEXT("An active player session with unrelated metadata admits gameplay"),
        Session.Result == EResult::Accepted && Session.Token.IsEmpty());

    const FString Login = FString::Printf(
        TEXT("{\"token\":\"%s\",\"userId\":\"123\",\"tokenType\":\"Bearer\",\"tokenKind\":\"access\",")
        TEXT("\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00+00:00\",\"expiresIn\":3600}"),
        LongPlayerToken());
    TestTrue(TEXT("A real-shaped player JWT can exceed the old credential limit"), FCString::Strlen(LongPlayerToken()) > 512);
    const FResponse SignedIn = ParseResponse(EOperation::Login, 200, Login);
    TestTrue(TEXT("The public login response returns a long player JWT intact"),
        SignedIn.Result == EResult::Accepted && SignedIn.Token == LongPlayerToken());

    for (const TCHAR* Body : {TEXT("{}"), TEXT("{\"authorized\":true}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"active\"}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":null}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-02-31T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2000-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"revoked\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"service_access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2000-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"service_access\",\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenKind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}"),
        TEXT("{\"tokenkind\":\"access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}"),
        TEXT("invalid")})
    {
        TestTrue(TEXT("Invalid, expired or non-player session cannot admit gameplay"),
            ParseResponse(EOperation::Check, 200, Body).Result == EResult::Unavailable);
    }
    TestTrue(TEXT("Trailing input invalidates an otherwise valid session"),
        ParseResponse(EOperation::Check, 200, Active + TEXT("{}")).Result == EResult::Unavailable);

    const FString LoginFields = TEXT("\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}");
    for (const TCHAR* Prefix : {
        TEXT("{\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":123,\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"test-only_token\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"test-only_token\",\"tokenType\":\"Basic\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"test-only_token\",\"tokenType\":\"Bearer\",\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"\",\"token\":\"test-only_token\",\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"=\",\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"a=b\",\"tokenType\":\"Bearer\",\"tokenKind\":\"access\","),
        TEXT("{\"token\":\"=\",\"tokenType\":\"Bearer\",\"tokenKind\":\"service_access\",")})
    {
        const FResponse Invalid = ParseResponse(EOperation::Login, 200, Prefix + LoginFields);
        TestTrue(TEXT("Invalid login returns no token to persist"),
            Invalid.Result == EResult::Unavailable && Invalid.Token.IsEmpty());
    }
    const FString ActiveService =
        TEXT("{\"tokenKind\":\"service_access\",\"tokenStatus\":\"active\",\"expiresAt\":\"2100-01-01T00:00:00Z\"}");
    const FResponse ServiceCheck = ParseResponse(EOperation::Check, 200, ActiveService);
    TestTrue(TEXT("A well-formed response explicitly rejects a saved service session"),
        ServiceCheck.Result == EResult::Rejected && ServiceCheck.Token.IsEmpty());
    FAdmission SavedSession;
    TestTrue(TEXT("Rejection of a saved service session clears it and returns to sign-in"),
        SavedSession.Complete(SavedSession.BeginCheck(), ServiceCheck.Result) == EStore::Forget &&
        SavedSession.Phase() == EPhase::SignIn);

    const FResponse ServiceLogin = ParseResponse(EOperation::Login, 200,
        Login.Replace(TEXT("\"tokenKind\":\"access\""), TEXT("\"tokenKind\":\"service_access\"")));
    TestTrue(TEXT("A well-formed service login is rejected without a token to save"),
        ServiceLogin.Result == EResult::Rejected && ServiceLogin.Token.IsEmpty());
    TestTrue(TEXT("A correctly padded bearer token remains valid"), IsToken(TEXT("a==")));
    TestTrue(TEXT("An explicit rejection remains distinct from malformed success"),
        ParseResponse(EOperation::Check, 401, FString()).Result == EResult::Rejected);
    TestTrue(TEXT("A throttled service is distinct from authentication rejection"),
        ParseResponse(EOperation::Check, 429, FString()).Result == EResult::Throttled);
    TestTrue(TEXT("A server failure is unavailable"),
        ParseResponse(EOperation::Login, 503, FString()).Result == EResult::Unavailable);
    TestTrue(TEXT("Logout is acknowledged with an empty 204"),
        ParseResponse(EOperation::Logout, 204, FString()).Result == EResult::Accepted);
    TestTrue(TEXT("A nonempty 204 does not acknowledge logout"),
        ParseResponse(EOperation::Logout, 204, TEXT("{}")).Result == EResult::Unavailable);
    return true;
}
#endif
