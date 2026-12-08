#include "RegimentAuthWindows.h"

#include "Containers/StringConv.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wincred.h>
#include <winhttp.h>

namespace RegimentAuth
{
namespace
{
FString TargetName(uint16 Port)
{
    return Port == 0 ? TEXT("WargamesRealms/AgeOfBattles")
        : FString::Printf(TEXT("WargamesRealms/AgeOfBattles/QA/%hu"), Port);
}

class FHttpHandle
{
public:
    explicit FHttpHandle(HINTERNET InHandle) : Handle(InHandle) {}
    ~FHttpHandle() { if (Handle) ::WinHttpCloseHandle(Handle); }
    FHttpHandle(const FHttpHandle&) = delete;
    FHttpHandle& operator=(const FHttpHandle&) = delete;
    explicit operator bool() const { return Handle != nullptr; }
    HINTERNET Get() const { return Handle; }

private:
    HINTERNET Handle;
};

const TCHAR* RequestPath(EOperation Operation)
{
    switch (Operation)
    {
        case EOperation::Login: return TEXT("/auth/age-of-battles/login");
        case EOperation::Check: return TEXT("/auth/age-of-battles/session");
        case EOperation::Logout: return TEXT("/auth/age-of-battles/logout");
    }
    return TEXT("");
}
}

uint16 TestPort()
{
#if !UE_BUILD_SHIPPING
    static const uint16 Port = []
    {
        int32 Value = 0;
        if (FParse::Value(FCommandLine::Get(), TEXT("RegimentAuthTestPort="), Value) && Value >= 1 && Value <= 65535)
            return uint16(Value);
        return uint16(0);
    }();
    return Port;
#else
    return 0;
#endif
}

FString ReadCredential(uint16 Port)
{
    PCREDENTIALW Credential = nullptr;
    if (!::CredReadW(*TargetName(Port), CRED_TYPE_GENERIC, 0, &Credential))
        return {};
    FString Token;
    if (Credential->CredentialBlobSize > 0 && Credential->CredentialBlobSize <= 512)
    {
        const FUTF8ToTCHAR Converted(reinterpret_cast<const UTF8CHAR*>(Credential->CredentialBlob),
            int32(Credential->CredentialBlobSize));
        const FString Candidate(Converted.Length(), Converted.Get());
        if (IsToken(Candidate))
            Token = Candidate;
    }
    ::CredFree(Credential);
    return Token;
}

bool StoreCredential(uint16 Port, const FString& Token)
{
    if (!IsToken(Token))
        return false;
    FString Target = TargetName(Port);
    FTCHARToUTF8 Utf8(*Token);
    CREDENTIALW Credential{};
    Credential.Type = CRED_TYPE_GENERIC;
    Credential.TargetName = Target.GetCharArray().GetData();
    Credential.CredentialBlobSize = DWORD(Utf8.Length());
    Credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<ANSICHAR*>(Utf8.Get()));
    Credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return ::CredWriteW(&Credential, 0) != FALSE;
}

bool ClearCredential(uint16 Port)
{
    return ::CredDeleteW(*TargetName(Port), CRED_TYPE_GENERIC, 0) != FALSE || ::GetLastError() == ERROR_NOT_FOUND;
}

FResponse SendRequest(EOperation Operation, uint16 Port, const FString& Token, const FString& LoginJson,
    double Deadline)
{
    // WinHTTP verifies TLS with the system certificate store. Redirects and ambient
    // credentials are disabled on these requests, and nothing logs their contents.
    const bool bHttps = Port == 0;
    FHttpHandle Session(::WinHttpOpen(L"AgeOfBattles", bHttps ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
        : WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!Session)
        return {};
    FHttpHandle Connection(::WinHttpConnect(Session.Get(), bHttps ? L"api.wargamesrealms.ru" : L"127.0.0.1",
        bHttps ? INTERNET_DEFAULT_HTTPS_PORT : Port, 0));
    if (!Connection)
        return {};
    FHttpHandle Request(::WinHttpOpenRequest(Connection.Get(), L"POST", RequestPath(Operation), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, bHttps ? WINHTTP_FLAG_SECURE : 0));
    if (!Request)
        return {};
    DWORD Disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!::WinHttpSetOption(Request.Get(), WINHTTP_OPTION_DISABLE_FEATURE, &Disabled, sizeof(Disabled)))
        return {};
    FString Headers = TEXT("Accept: application/json\r\nCache-Control: no-store\r\n");
    if (Operation == EOperation::Login)
        Headers += TEXT("Content-Type: application/json\r\n");
    else
    {
        if (!IsToken(Token))
            return {};
        Headers += TEXT("Authorization: Bearer ") + Token + TEXT("\r\n");
    }
    FTCHARToUTF8 Utf8(*LoginJson);
    const DWORD Bytes = DWORD(Utf8.Length());
    const auto SetRemainingTimeouts = [&]
    {
        const int32 Remaining = FMath::CeilToInt32((Deadline - FPlatformTime::Seconds()) * 1000.0);
        return Remaining > 0 && ::WinHttpSetTimeouts(Request.Get(), Remaining, Remaining, Remaining, Remaining);
    };
    if (!SetRemainingTimeouts() || !::WinHttpSendRequest(Request.Get(), *Headers, DWORD(Headers.Len()),
        Bytes == 0 ? WINHTTP_NO_REQUEST_DATA : const_cast<ANSICHAR*>(Utf8.Get()), Bytes, Bytes, 0) ||
        !SetRemainingTimeouts() || !::WinHttpReceiveResponse(Request.Get(), nullptr))
        return {};

    DWORD Status = 0;
    DWORD StatusSize = sizeof(Status);
    if (!::WinHttpQueryHeaders(Request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &Status, &StatusSize, WINHTTP_NO_HEADER_INDEX))
        return {};
    if (Status != 200 && Status != 204)
        return ParseResponse(Operation, int32(Status), {});

    TArray<UTF8CHAR> Data;
    UTF8CHAR Buffer[1024];
    DWORD Read = 0;
    do
    {
        if (!SetRemainingTimeouts() ||
            !::WinHttpReadData(Request.Get(), Buffer, sizeof(Buffer), &Read) ||
            Read > DWORD(4096 - Data.Num()))
            return {};
        Data.Append(Buffer, int32(Read));
    } while (Read != 0);

    if (Data.IsEmpty())
        return ParseResponse(Operation, int32(Status), {});
    if (Data.Contains(UTF8CHAR(0)))
        return {};
    const FUTF8ToTCHAR Converted(Data.GetData(), Data.Num());
    return ParseResponse(Operation, int32(Status), FString(Converted.Length(), Converted.Get()));
}
}

#include "Windows/HideWindowsPlatformTypes.h"
